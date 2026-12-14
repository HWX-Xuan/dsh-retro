/* One request at a time. Keep the old system TLS stack out of the connection. */
#include "bearssl.h"
#include "root.h"
#include "anchors.h"
static CRITICAL_SECTION socketLock;
static SOCKET active=INVALID_SOCKET;
static volatile LONG cancelled;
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
static int handshake(Conn *c,const char *host,int bridge) {
    static const uint16_t suites[]={
        BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
        BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256};
    br_x509_decoder_init(&c->cert,append_dn,c);
    if(bridge==1) {
        DWORD size;
        char *data=readfile(L"bridge.der",8192,&size);
        if(!data) return 0;
        br_x509_decoder_push(&c->cert,data,size);
        free(data);
    } else br_x509_decoder_push(&c->cert,digicert,sizeof digicert);
    br_x509_pkey *pk=br_x509_decoder_get_pkey(&c->cert);
    if(!pk||!br_x509_decoder_isCA(&c->cert)||c->ca.dn.len>=sizeof c->dn) return 0;
    c->ca.dn.data=c->dn;
    c->ca.pkey=*pk;
    c->ca.flags=BR_X509_TA_CA;
    if(bridge==2)br_ssl_client_init_full(&c->ssl,&c->x509,web_roots,sizeof web_roots/sizeof *web_roots);
    else br_ssl_client_init_full(&c->ssl,&c->x509,&c->ca,1);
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
static int http_read(Conn *c,Reply *reply) {
    char hdr[4096];
    int chunked=0,code,i;
    unsigned long remain=0,total=0;
    if(line(c,hdr,sizeof hdr)<12||strncmp(hdr,"HTTP/1.",7)) return 0;
    code=atoi(hdr+9);
    if(code!=200) return code;
    for(i=0;i<100;i++) {
        int len=line(c,hdr,sizeof hdr);
        if(len<0) return 0;
        if(!len) break;
        if(!_strnicmp(hdr,"Transfer-Encoding:",18)&&strstr(hdr+18,"chunked")) chunked=1;
        if(!_strnicmp(hdr,"Content-Length:",15)) remain=strtoul(hdr+15,NULL,10);
    }
    if(i==100) return 0;
    if(!chunked&&!remain) remain=0xffffffffUL;
    for(;;) {
        if(!remain) {
            if(!chunked||line(c,hdr,sizeof hdr)<=0) return 0;
            char *end;
            remain=strtoul(hdr,&end,16);
            if(end==hdr||(*end&&*end!=';')||!remain) return 0;
        }
        if(++total>4194304) return 0;
        int b=nextbyte(c);
        if(b<0) return 0;
        int res=event_byte(reply,b);
        if(res) return res==1?200:0;
        if(!--remain&&chunked&&line(c,hdr,sizeof hdr)!=0) return 0;
    }
}
static int send_to(const char *host,int bridge,const char *key,const char *json,Reply *reply,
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
    addr.sin_port=htons(bridge?3081:443);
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
    *submitted=1;
    timeout=120000;
    setsockopt(c->sock,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof timeout);
    setsockopt(c->sock,SOL_SOCKET,SO_SNDTIMEO,(char*)&timeout,sizeof timeout);
    wsprintfA(header,"POST /chat/completions HTTP/1.1\r\nHost: %s%s\r\nAuthorization: Bearer %s\r\nContent-Type: application/json\r\nAccept: text/event-stream\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",host,bridge?":3081":"",key,(unsigned)strlen(json));
    if(!br_sslio_write_all(&c->io,header,strlen(header))&&!br_sslio_write_all(&c->io,json,strlen(json))&&!br_sslio_flush(&c->io))
        status=http_read(c,reply);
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
static int post(const char *host,int bridge,const char *key,const char *json,Reply *reply) {
#ifdef TEST
    if(!bridge&&!strcmp(key,"offline-test")) {host="localhost";bridge=1;}
#endif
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
        status=send_to(host,bridge,key,json,reply,ips[i],&submitted);
        if(submitted||bridge||status==-2) break;
    }
    return cancelled?-1:status;
}
