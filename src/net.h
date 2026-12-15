/* One request at a time. Keep the old system TLS stack out of the connection. */
#include "bearssl.h"
#include "trust.h"
#include "anchors.h"
static CRITICAL_SECTION socketLock;
static SOCKET active=INVALID_SOCKET;
static volatile LONG cancelled;
static char api_host[242]="api.deepseek.com";
static int api_port=443;
static char api_prefix[64]="";
static char api_model[80]="deepseek-flash";
static char api_model_pro[80]="deepseek-v4-pro";
static void api_parse_url(const char *url) {
    if(!url||strncmp(url,"https://",8)||strlen(url)>=300)return;
    char copy[300];strcpy(copy,url);
    char *p=copy+8,*slash=strchr(p,'/'),*prefix="";
    if(slash){*slash=0;prefix=slash+1;}
    char *host=p,*colon=strchr(host,':');
    int port=443;
    if(colon){
        *colon=0;const char *ps=colon+1;
        if(!*ps)return;
        for(const char *q=ps;*q;q++)if(*q<'0'||*q>'9')return;
        int v=atoi(ps);if(v<1||v>65535)return;port=v;
    }
    size_t hn=strlen(host);
    if(!hn||hn>240||strspn(host,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=hn)return;
    strcpy(api_host,host);api_port=port;api_prefix[0]=0;
    if(*prefix){
        size_t len=strlen(prefix);
        while(len>1&&prefix[len-1]=='/')prefix[--len]=0;
        if(len==1&&prefix[0]=='/')prefix[0]=0;
        if(len<sizeof api_prefix-1&&!strpbrk(prefix," \t\r\n")){
            api_prefix[0]='/';strcpy(api_prefix+1,prefix);
        }
    }
}
static void api_configure(void) {
#ifndef TEST
    char url[300]={0};
    DWORD n=GetEnvironmentVariableA("DEEPSEEK_BASE_URL",url,sizeof url);
    if(n>0&&n<sizeof url)api_parse_url(url);
    char model[80]={0};
    n=GetEnvironmentVariableA("DSH_MODEL",model,sizeof model);
    if(n>0&&n<sizeof model&&!strpbrk(model,"\r\n"))strcpy(api_model,model);
    n=GetEnvironmentVariableA("DSH_MODEL_PRO",model,sizeof model);
    if(n>0&&n<sizeof model&&!strpbrk(model,"\r\n"))strcpy(api_model_pro,model);
#endif
}
static void stop_request(void) {
    InterlockedExchange(&cancelled,1);
    EnterCriticalSection(&socketLock);
    if(active!=INVALID_SOCKET) shutdown(active,SD_BOTH);
    LeaveCriticalSection(&socketLock);
}
typedef struct {
    SOCKET sock;
    br_ssl_client_context ssl;
    br_x509_minimal_context x509;
    br_sslio_context io;
    br_x509_decoder_context cert;
    br_x509_trust_anchor ca;
    unsigned char dn[2048],buf[BR_SSL_BUFSIZE_BIDI];
    unsigned char data[4096];
    int pos,n;
    /* Bounded HTTP body reader state. */
    int chunked,has_cl,no_body,eof;
    unsigned long remain,total,limit;
} Conn;
static void append_dn(void *arg,const void *data,size_t n) {
    Conn *c=arg;
    if(c->ca.dn.len+n>sizeof c->dn) { c->ca.dn.len=sizeof c->dn; return; }
    memcpy(c->dn+c->ca.dn.len,data,n);
    c->ca.dn.len+=n;
}
static int sockread(void *ctx,unsigned char *data,size_t n) {
    int r=recv(((Conn*)ctx)->sock,(char*)data,n,0);
    return r>0?r:-1;
}
static int sockwrite(void *ctx,const unsigned char *data,size_t n) {
    int r=send(((Conn*)ctx)->sock,(const char*)data,n,0);
    return r>0?r:-1;
}
#define ROOT_COUNT (sizeof web_roots/sizeof *web_roots)
static br_x509_trust_anchor extended[ROOT_COUNT+1];
static Conn *local_root;
static int decode_root(Conn *c,const char *data,DWORD size) {
    br_x509_decoder_init(&c->cert,append_dn,c);
    br_x509_decoder_push(&c->cert,data,size);
    br_x509_pkey *pk=br_x509_decoder_get_pkey(&c->cert);
    if(!pk||!br_x509_decoder_isCA(&c->cert)||!c->ca.dn.len||c->ca.dn.len>=sizeof c->dn)return 0;
    c->ca.dn.data=c->dn;c->ca.pkey=*pk;c->ca.flags=BR_X509_TA_CA;
    return 1;
}
/* Explicit opt-in, memory only. Do not trust files found in a workspace automatically. */
static int trust_file(const wchar_t *path){
    DWORD n;
    char *data=readfile(path,16384,&n);
    if(!data)return 0;
    Conn *c=calloc(1,sizeof *c);
    PCCERT_CONTEXT cert=CertCreateCertificateContext(X509_ASN_ENCODING,(BYTE*)data,n);
    int ok=cert&&c&&decode_root(c,data,n)&&CertVerifyTimeValidity(NULL,cert->pCertInfo)==0;
    if(ok){
        unsigned char hash[32];wchar_t digest[65],name[200]={0},msg[600];
        br_sha256_context sha;br_sha256_init(&sha);br_sha256_update(&sha,data,n);br_sha256_out(&sha,hash);
        for(int i=0;i<32;i++)wsprintfW(digest+2*i,L"%02X",(unsigned)hash[i]);
        CertGetNameStringW(cert,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,NULL,name,200);
        wsprintfW(msg,L"本次运行信任这个根证书？\n\n%s\nSHA-256\n%.32s\n%s\n\n仅在与宿主机核对指纹后接受。签发方可解密对话、密钥和网页流量。不会修改系统证书库。",name,digest,digest+32);
        ok=confirm(msg);
    }
    if(cert)CertFreeCertificateContext(cert);
    free(data);
    if(!ok){free(c);return 0;}
    memcpy(extended,web_roots,sizeof web_roots);extended[ROOT_COUNT]=c->ca;
    free(local_root);local_root=c;return 1;
}
static int handshake(Conn *c,const char *host,int bridge) {
    static const uint16_t suites[]={
        BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256};
    if(bridge==1) {
        DWORD size;
        char *data=readfile(L"bridge.der",8192,&size);
        int ok=data&&decode_root(c,data,size);free(data);
        if(!ok)return 0;
        br_ssl_client_init_full(&c->ssl,&c->x509,&c->ca,1);
    } else br_ssl_client_init_full(&c->ssl,&c->x509,local_root?extended:web_roots,ROOT_COUNT+!!local_root);
    if(diagnosing)observe(&c->x509);
    br_ssl_engine_set_versions(&c->ssl.eng,BR_TLS12,BR_TLS12);
    br_ssl_engine_set_suites(&c->ssl.eng,suites,sizeof suites/sizeof suites[0]);
    br_ssl_engine_set_buffer(&c->ssl.eng,c->buf,sizeof c->buf,1);
    if(!br_ssl_client_reset(&c->ssl,host,0)) return 0;
    br_sslio_init(&c->io,&c->ssl.eng,sockread,c,sockwrite,c);
    return 1;
}
static int nextbyte(Conn *c) {
    if(cancelled) return -1;
    if(c->pos>=c->n) {
        c->pos=0;
        c->n=br_sslio_read(&c->io,c->data,sizeof c->data);
        if(c->n<=0) return -1;
    }
    return c->data[c->pos++];
}
static int line(Conn *c,char *dst,int cap) {
    int ch,i=0;
    while((ch=nextbyte(c))>=0) {
        if(ch=='\n') { dst[i]=0; return i; }
        if(i>=cap-1||!ch) return -1;
        if(ch!='\r') dst[i++]=(char)ch;
    }
    return -1;
}
static int ci_has(const char *s,const char *needle) {
    size_t n=strlen(needle);
    if(!n||!s) return 0;
    for(;*s;s++) if(!_strnicmp(s,needle,n)) return 1;
    return 0;
}
static int out_lit(char *out,int cap,int o,const char *s) {
    if(o>=cap-1) return 0;
    int n=(int)strlen(s);
    if(n>cap-1-o) n=cap-1-o;
    if(n>0) memcpy(out+o,s,n);
    return n;
}
static void trim_utf8(char *s) {
    int n=(int)strlen(s);
    if(!n) return;
    int i=n-1;
    while(i>=0&&((unsigned char)s[i]&0xC0)==0x80) i--;
    if(i<0) { s[0]=0; return; }
    int L=((unsigned char)s[i]&0x80)==0?1:((unsigned char)s[i]&0xE0)==0xC0?2:
          ((unsigned char)s[i]&0xF0)==0xE0?3:4;
    if(i+L>n) s[i]=0;
}
/* Clean control characters and redact credentials before anything reaches the UI. */
static void sanitize_text(const char *in,char *out,int cap,const char *secret) {
    if(!out||cap<=0) return;
    out[0]=0;
    if(!in) return;
    char tmp[900];
    int t=0;
    for(const unsigned char *p=(const unsigned char*)in;*p&&t<600;p++) {
        unsigned char ch=*p;
        if(ch<32||ch==127) {
            if((ch=='\t'||ch=='\r'||ch=='\n'||ch==' ')&&t&&tmp[t-1]!=' ') tmp[t++]=' ';
            continue;
        }
        tmp[t++]=(char)ch;
    }
    while(t&&tmp[t-1]==' ') t--;
    tmp[t]=0;
    int o=0,sc=secret?(int)strlen(secret):0;
    for(int i=0;i<t&&o<cap-1;) {
        if(sc>=4&&i+sc<=t&&!memcmp(tmp+i,secret,sc)) {
            o+=out_lit(out,cap,o,"[redacted]");i+=sc;continue;
        }
        int kw=0;
        if(!_strnicmp(tmp+i,"proxy-authorization",19)) kw=19;
        else if(!_strnicmp(tmp+i,"authorization",13)) kw=13;
        if(kw&&i+kw<t&&(tmp[i+kw]==':'||tmp[i+kw]=='=')) {
            for(int k=0;k<kw&&o<cap-1;k++) out[o++]=tmp[i+k];
            out[o++]=tmp[i+kw];i+=kw+1;
            while(i<t&&tmp[i]==' ') i++;
            while(i<t&&tmp[i]!=' '&&tmp[i]!=','&&tmp[i]!=';') i++;
            o+=out_lit(out,cap,o," [redacted]");
            continue;
        }
        if(!_strnicmp(tmp+i,"bearer",6)&&i+6<t&&(tmp[i+6]==' '||tmp[i+6]==':'||tmp[i+6]=='=')) {
            o+=out_lit(out,cap,o,"Bearer");
            int j=i+6;
            while(j<t&&(tmp[j]==' '||tmp[j]==':'||tmp[j]=='=')) j++;
            while(j<t&&tmp[j]!=' '&&tmp[j]!=','&&tmp[j]!=';') j++;
            o+=out_lit(out,cap,o," [redacted]");
            i=j;continue;
        }
        static const char *keys[]={"x-api-key","api_key","apikey","api-key","password","passwd","proxy_password","secret","token",NULL};
        int matched=0;
        for(int k=0;keys[k];k++) {
            int kl=(int)strlen(keys[k]);
            if(!_strnicmp(tmp+i,keys[k],kl)&&i+kl<t&&(tmp[i+kl]==':'||tmp[i+kl]=='=')) {
                for(int m=0;m<kl&&o<cap-1;m++) out[o++]=tmp[i+m];
                out[o++]=tmp[i+kl];i+=kl+1;
                while(i<t&&tmp[i]==' ') i++;
                while(i<t&&tmp[i]!=' '&&tmp[i]!=','&&tmp[i]!=';') i++;
                o+=out_lit(out,cap,o,"[redacted]");
                matched=1;break;
            }
        }
        if(matched) continue;
        if(!_strnicmp(tmp+i,"sk-",3)) {
            int j=i+3;
            while(j<t&&(tmp[j]=='-'||tmp[j]=='_'||(tmp[j]>='0'&&tmp[j]<='9')||
                        (tmp[j]>='a'&&tmp[j]<='z')||(tmp[j]>='A'&&tmp[j]<='Z'))) j++;
            if(j-i>=8) {o+=out_lit(out,cap,o,"[redacted]");i=j;continue;}
        }
        if(tmp[i]==':'&&i+2<t&&tmp[i+1]=='/'&&tmp[i+2]=='/') {
            int j=i+3;
            while(j<t&&tmp[j]!='@'&&tmp[j]!='/'&&tmp[j]!='?'&&tmp[j]!='#') j++;
            if(j<t&&tmp[j]=='@') {
                for(int k=0;k<3&&o<cap-1;k++) out[o++]=tmp[i+k];
                o+=out_lit(out,cap,o,"[redacted]@");
                i=j+1;continue;
            }
        }
        out[o++]=tmp[i++];
    }
    out[o]=0;
    trim_utf8(out);
}
static void json_text(Json *obj,const char *key,char *dst,int cap,const char *secret) {
    Json *v=get(obj,key);
    if(cJSON_IsString(v)) sanitize_text(v->valuestring,dst,cap,secret);
    else if(cJSON_IsNumber(v)) {
        char t[32];wsprintfA(t,"%d",v->valueint);
        sanitize_text(t,dst,cap,secret);
    }
}
static void parse_error_json(Reply *r,Json *j,const char *secret) {
    if(!r||!j) return;
    Json *e=get(j,"error");
    Json *src=cJSON_IsObject(e)?e:(cJSON_IsObject(j)?j:NULL);
    if(cJSON_IsString(e)&&!r->err_msg[0]) sanitize_text(e->valuestring,r->err_msg,sizeof r->err_msg,secret);
    if(src) {
        if(!r->err_msg[0]) json_text(src,"message",r->err_msg,sizeof r->err_msg,secret);
        if(!r->err_type[0]) json_text(src,"type",r->err_type,sizeof r->err_type,secret);
        if(!r->err_code[0]) json_text(src,"code",r->err_code,sizeof r->err_code,secret);
        if(!r->err_param[0]) json_text(src,"param",r->err_param,sizeof r->err_param,secret);
    }
    if(src&&src!=j&&src!=e) {
        if(!r->err_msg[0]) json_text(j,"message",r->err_msg,sizeof r->err_msg,secret);
    }
    if(!r->req_id[0]) {
        Json *s=src?src:j;
        json_text(s,"request_id",r->req_id,sizeof r->req_id,secret);
        if(!r->req_id[0]) json_text(s,"requestId",r->req_id,sizeof r->req_id,secret);
        if(!r->req_id[0]&&s!=j) {
            json_text(j,"request_id",r->req_id,sizeof r->req_id,secret);
            if(!r->req_id[0]) json_text(j,"requestId",r->req_id,sizeof r->req_id,secret);
        }
    }
}
static void header_request_id(Reply *r,const char *hdr) {
    if(!r||r->req_id[0]) return;
    const char *colon=strchr(hdr,':');
    if(!colon) return;
    int n=(int)(colon-hdr);
    static const char *names[]={"x-request-id","request-id","x-ds-request-id","x-trace-id","x-ds-trace-id","x-correlation-id",NULL};
    for(int i=0;names[i];i++) if(n==(int)strlen(names[i])&&!_strnicmp(hdr,names[i],n)) {
        const char *v=colon+1;
        while(*v==' '||*v=='\t') v++;
        sanitize_text(v,r->req_id,sizeof r->req_id,NULL);
        return;
    }
}
static void describe_error(const Reply *r,char *out,int cap) {
    if(!out||cap<=0) return;
    out[0]=0;
    if(!r) return;
    int o=0;
    if(r->err_type[0]) {o+=out_lit(out,cap,o,"type=");o+=out_lit(out,cap,o,r->err_type);o+=out_lit(out,cap,o," ");}
    if(r->err_code[0]) {o+=out_lit(out,cap,o,"code=");o+=out_lit(out,cap,o,r->err_code);o+=out_lit(out,cap,o," ");}
    if(r->err_param[0]) {o+=out_lit(out,cap,o,"param=");o+=out_lit(out,cap,o,r->err_param);o+=out_lit(out,cap,o," ");}
    if(r->err_msg[0]) {o+=out_lit(out,cap,o,"message=");o+=out_lit(out,cap,o,r->err_msg);o+=out_lit(out,cap,o," ");}
    if(r->req_id[0]) {o+=out_lit(out,cap,o,"request_id=");o+=out_lit(out,cap,o,r->req_id);}
    out[o]=0;
    while(o>0&&out[o-1]==' ') out[--o]=0;
}
static void set_error_text(Reply *r,const char *body,int len,const char *secret) {
    if(!r) return;
    char tmp[8193];
    if(len>8192) len=8192;
    memcpy(tmp,body,len);tmp[len]=0;
    const char *p=tmp;
    while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n') p++;
    int looks_json=*p=='{';
    if(looks_json) {
        Json *j=cJSON_ParseWithOpts(p,NULL,0);
        if(j) {parse_error_json(r,j,secret);drop(j);}
    }
    if(r->err_msg[0]||r->err_type[0]||r->err_code[0]||r->err_param[0]) return;
    if(looks_json) {
        strcpy(r->err_type,"invalid-json");
        sanitize_text(p,r->err_msg,sizeof r->err_msg,secret);
        return;
    }
    if(ci_has(tmp,"<html")||ci_has(tmp,"<!doctype")||ci_has(tmp,"<body")) {
        strcpy(r->err_type,"html-error");
        sanitize_text("server returned an HTML error page (content hidden)",r->err_msg,sizeof r->err_msg,secret);
        return;
    }
    if(!len||!*p) {strcpy(r->err_type,"empty");return;}
    strcpy(r->err_type,"text-error");
    sanitize_text(p,r->err_msg,sizeof r->err_msg,secret);
}
/* Read status line and headers. Leaves body framing state in Conn. */
static int http_head(Conn *c,int *code,Reply *r) {
    char hdr[4096];
    c->chunked=c->has_cl=c->no_body=c->eof=0;
    c->remain=c->total=0;
    if(line(c,hdr,sizeof hdr)<12||strncmp(hdr,"HTTP/1.",7)) return 0;
    *code=atoi(hdr+9);
    if(*code<100||*code>599) return 0;
    int i;
    for(i=0;i<100;i++) {
        int len=line(c,hdr,sizeof hdr);
        if(len<0) return 0;
        if(!len) break;
        if(r) header_request_id(r,hdr);
        if(!_strnicmp(hdr,"Transfer-Encoding:",18)) {
            if(ci_has(hdr+18,"chunked")) c->chunked=1;
        } else if(!_strnicmp(hdr,"Content-Length:",15)) {
            const char *p=hdr+15;
            while(*p==' '||*p=='\t') p++;
            if(!*p) return 0;
            unsigned long v=0;
            while(*p>='0'&&*p<='9') {
                if(v>0x7fffffffUL/10) return 0;
                v=v*10+(unsigned long)(*p-'0');p++;
            }
            while(*p==' '||*p=='\t') p++;
            if(*p) return 0;
            c->remain=v;c->has_cl=1;
        }
    }
    if(i==100) return 0;
    if(c->chunked) c->has_cl=0;
    c->no_body=((*code>=100&&*code<200)||*code==204||*code==304);
    return 1;
}
/* Return next body byte, -1 on clean EOF, -2 on protocol/transport error, -3 on limit. */
static int http_next(Conn *c) {
    if(c->eof) return -1;
    if(c->no_body) {c->eof=1;return -1;}
    if(c->chunked) {
        if(!c->remain) {
            char hdr[160];
            int n=line(c,hdr,sizeof hdr);
            if(n<=0) return -2;
            char *end;
            unsigned long v=strtoul(hdr,&end,16);
            if(end==hdr||(*end&&*end!=';')) return -2;
            if(!v) {
                for(int i=0;i<64;i++) {
                    int t=line(c,hdr,sizeof hdr);
                    if(t<0) return -2;
                    if(!t) break;
                }
                c->eof=1;return -1;
            }
            if(v>0x7fffffffUL) return -2;
            c->remain=v;
        }
        if(c->total>=c->limit) return -3;
        int b=nextbyte(c);
        if(b<0) return -2;
        c->total++;
        if(!--c->remain) {
            char crlf[8];
            if(line(c,crlf,sizeof crlf)!=0) return -2;
        }
        return b;
    }
    if(c->has_cl) {
        if(!c->remain) {c->eof=1;return -1;}
        if(c->total>=c->limit) return -3;
        int b=nextbyte(c);
        if(b<0) return -2;
        c->total++;c->remain--;
        return b;
    }
    if(c->total>=c->limit) return -3;
    int b=nextbyte(c);
    if(b<0) {c->eof=1;return -1;}
    c->total++;
    return b;
}
static int read_error_body(Conn *c,Reply *reply,const char *key) {
    char body[8193];
    int n=0;
    c->limit=8192;
    for(;;) {
        int b=http_next(c);
        if(b<0) break;
        if(n>=8192) break;
        body[n++]=(char)(b?b:' ');
    }
    body[n]=0;
    set_error_text(reply,body,n,key);
    return 0;
}
static int http_read(Conn *c,Reply *reply,const char *key) {
    int code=0;
    if(!http_head(c,&code,reply)) return 0;
    if(code!=200) {read_error_body(c,reply,key);return code;}
    c->limit=4194304;
    for(;;) {
        int b=http_next(c);
        if(b<0) return 0;
        int res=event_byte(reply,b);
        if(res) return res==1?200:0;
    }
}
static int http_read_json(Conn *c,Reply *reply,const char *key,char **body) {
    int code=0;
    *body=NULL;
    if(!http_head(c,&code,reply)) return 0;
    if(code!=200) {read_error_body(c,reply,key);return code;}
    c->limit=1048576;
    char *buf=malloc(1048577);
    if(!buf) return 0;
    int n=0;
    for(;;) {
        int b=http_next(c);
        if(b<0) {
            if(b==-1) break;
            free(buf);return 0;
        }
        if(n>=1048576) {free(buf);return 0;}
        buf[n++]=(char)(b?b:' ');
    }
    buf[n]=0;*body=buf;return 200;
}
static int send_to(const char *host,int bridge,int port,const char *path,const char *accept,
                   const char *key,const char *json,Reply *reply,char **json_body,
                   struct in_addr ip,int *submitted) {
    Conn *c=calloc(1,sizeof *c);
    int status=0;
    char header[1536];
    struct sockaddr_in addr={0};
    int timeout=9000;
    if(!c) return 0;
    c->sock=INVALID_SOCKET;
    if(!handshake(c,host,bridge)) {status=-2;goto done;}
    addr.sin_addr=ip;
    addr.sin_family=AF_INET;
    addr.sin_port=htons(bridge?3081:(port?port:443));
    c->sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(c->sock==INVALID_SOCKET) goto done;
    EnterCriticalSection(&socketLock);
    active=c->sock;
    LeaveCriticalSection(&socketLock);
    setsockopt(c->sock,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof timeout);
    setsockopt(c->sock,SOL_SOCKET,SO_SNDTIMEO,(char*)&timeout,sizeof timeout);
    if(cancelled||connect(c->sock,(struct sockaddr*)&addr,sizeof addr)) {status=-4;goto done;}
    // Complete certificate validation before submitting a potentially billable request.
    if(br_sslio_flush(&c->io)||cancelled) {
        status=-1000-br_ssl_engine_last_error(&c->ssl.eng);
        goto done;
    }
    if(diagnosing){status=200;goto done;}
    *submitted=1;
    timeout=120000;
    setsockopt(c->sock,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof timeout);
    setsockopt(c->sock,SOL_SOCKET,SO_SNDTIMEO,(char*)&timeout,sizeof timeout);
    wsprintfA(header,"POST %s HTTP/1.1\r\nHost: %s%s\r\nAuthorization: Bearer %s\r\nContent-Type: application/json\r\nAccept: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",path,host,bridge?":3081":"",key,accept,(unsigned)strlen(json));
    if(!br_sslio_write_all(&c->io,header,strlen(header))&&!br_sslio_write_all(&c->io,json,strlen(json))&&!br_sslio_flush(&c->io)) {
        reply_secret=key;
        status=json_body?http_read_json(c,reply,key,json_body):http_read(c,reply,key);
        reply_secret=NULL;
    }
    if(!status&&br_ssl_engine_last_error(&c->ssl.eng)) status=-1000-br_ssl_engine_last_error(&c->ssl.eng);
done:
    EnterCriticalSection(&socketLock);
    active=INVALID_SOCKET;
    if(c->sock!=INVALID_SOCKET) closesocket(c->sock);
    LeaveCriticalSection(&socketLock);
    SecureZeroMemory(header,sizeof header);
    SecureZeroMemory(c,sizeof *c);free(c);
    return cancelled?-1:status;
}
static int post_path(const char *host,int bridge,int port,const char *path,const char *accept,
                     const char *key,const char *json,char **json_body,Reply *reply) {
#ifdef TEST
    if(!bridge&&!strcmp(key,"offline-test")) {host="localhost";bridge=1;}
#endif
    if(bridge)port=0;
    if(port<0||port>65535)return 0;
    if(!*host||strlen(host)>240||strspn(host,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=strlen(host)
       ||strlen(key)>512||strpbrk(key,"\r\n")) return 0;
    struct hostent *he=gethostbyname(host);
    if(!he||he->h_length!=4) return -3;
    struct in_addr ips[4];
    int count=0,status=-3,submitted=0;
    while(count<4&&he->h_addr_list[count]){
        memcpy(&ips[count],he->h_addr_list[count],4);
        count++;
    }
    for(int i=0;i<count&&!cancelled;i++) {
        status=send_to(host,bridge,port,path,accept,key,json,reply,json_body,ips[i],&submitted);
        if(diagnosing){
            char result[100];wsprintfA(result,"  %s  TLS %d\n",inet_ntoa(ips[i]),status);display(result);
        }
        if(submitted||bridge||status==-2) break;
    }
    return cancelled?-1:status;
}
static int post(const char *host,int bridge,const char *key,const char *json,Reply *reply) {
    if(bridge)return post_path(host,1,0,"/chat/completions","text/event-stream",key,json,NULL,reply);
    char path[128];wsprintfA(path,"%s/chat/completions",api_prefix);
    return post_path(api_host,0,api_port,path,"text/event-stream",key,json,NULL,reply);
}
