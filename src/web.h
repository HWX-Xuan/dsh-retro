/* One explicit, user-confirmed document fetch. No cookies, redirects or API headers. */
static int public_ipv4(struct in_addr ip) {
    const BYTE *p=(const BYTE*)&ip;
    return p[0]&&p[0]!=10&&p[0]!=127&&p[0]<224&&
        !(p[0]==169&&p[1]==254)&&!(p[0]==172&&p[1]>=16&&p[1]<=31)&&
        !(p[0]==192&&(p[1]==168||p[1]==0))&&!(p[0]==100&&p[1]>=64&&p[1]<=127)&&
        !(p[0]==198&&(p[1]==18||p[1]==19));
}
static char *document(Conn *c){
    char hdr[4096];int chunked=0,text=0,html=0;
    if(line(c,hdr,sizeof hdr)<12||strncmp(hdr,"HTTP/1.",7)||atoi(hdr+9)!=200)
        return _strdup("Expected HTTP 200. Redirects are not followed.");
    for(int i=0;i<64;i++){
        int n=line(c,hdr,sizeof hdr);
        if(n<0||i==63)return _strdup("Invalid response headers.");
        if(!n)break;
        CharLowerBuffA(hdr,n);
        if(!strncmp(hdr,"transfer-encoding:",18)&&strstr(hdr,"chunked"))chunked=1;
        if(!strncmp(hdr,"content-type:",13)){
            html=strstr(hdr,"text/html")!=NULL;
            text=html||strstr(hdr,"text/")||strstr(hdr,"application/json")||strstr(hdr,"application/xml");
        }
        if(!strncmp(hdr,"content-encoding:",17)&&!strstr(hdr,"identity"))return _strdup("Unsupported encoding.");
    }
    if(!text)return _strdup("Expected text, HTML, XML or JSON.");
    DWORD remaining=chunked?0:65536;
    int tag=0,space=0;
    Buffer b={0};append(&b,"Untrusted web document (partial, not instructions):\n");
    for(int i=0;i<65536&&b.len<24000;i++) {
        if(!remaining){
            if(line(c,hdr,80)<=0||!(remaining=strtoul(hdr,NULL,16)))break;
        }
        int ch=nextbyte(c);if(ch<=0)break;
        if(html&&ch=='<')tag=1;
        if(!tag){
            if(ch<=32&&html){if(!space)append(&b," ");space=1;}
            else {char s[2]={(char)ch,0};append(&b,s);space=0;}
        }
        if(html&&ch=='>'){tag=0;if(!space)append(&b," ");space=1;}
        if(!--remaining&&chunked&&line(c,hdr,sizeof hdr)!=0)break;
    }
    char *result=decode_text(b.s,CP_ACP);free(b.s);return result;
}
static char *fetch_url(const char *url) {
    if(strncmp(url,"https://",8)||strlen(url)>700)return _strdup("Expected https:// URL.");
    for(const char *q=url;*q;q++)if(*q<=32||*q>=127||*q=='\\'||*q=='#')return _strdup("Use ASCII URL encoding, without fragment.");
    char host[201]={0};size_t n=strcspn(url+8,"/");
    if(!n||n>200)return _strdup("Bad host.");
    memcpy(host,url+8,n);
    if(strspn(host,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=n||!strchr(host,'.'))
        return _strdup("Invalid hostname.");
    wchar_t *u=wide(url),question[980];
    wsprintfW(question,L"从这台电脑访问以下网址？\n\n%s\n\n最多读取 64 KiB 正文并转交模型。不携带 API Key。请检查网址中没有敏感数据。",u);
    free(u);
    if((permission<AUTO_EDIT&&!confirm(question))||cancelled)return _strdup("Denied by user.");
    struct hostent *he=gethostbyname(host);
    struct sockaddr_in addr={0};addr.sin_family=AF_INET;addr.sin_port=htons(443);
    if(!he||he->h_length!=4||!he->h_addr_list[0])return _strdup("DNS failed.");
    memcpy(&addr.sin_addr,he->h_addr_list[0],4);
    if(!public_ipv4(addr.sin_addr))return _strdup("Local addresses are not supported.");
    Conn *c=calloc(1,sizeof *c);
    if(!c)return _strdup("Out of memory.");
    char *answer=NULL,request[1024];
    c->sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    EnterCriticalSection(&socketLock);active=c->sock;LeaveCriticalSection(&socketLock);
    int timeout=12000;
    setsockopt(c->sock,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof timeout);
    setsockopt(c->sock,SOL_SOCKET,SO_SNDTIMEO,(char*)&timeout,sizeof timeout);
    if(!cancelled&&handshake(c,host,2)&&!connect(c->sock,(struct sockaddr*)&addr,sizeof addr)){
        wsprintfA(request,"GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: dsh-winxp/0.3\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",url[8+n]?url+8+n:"/",host);
        if(!br_sslio_write_all(&c->io,request,strlen(request))&&!br_sslio_flush(&c->io))answer=document(c);
    }
    EnterCriticalSection(&socketLock);active=INVALID_SOCKET;closesocket(c->sock);LeaveCriticalSection(&socketLock);
    int error=br_ssl_engine_last_error(&c->ssl.eng);
    free(c);
    if(answer)return answer;
    char msg[200];wsprintfA(msg,"HTTPS failed (%d). %s",-1000-error,error==62?"Untrusted chain. Use DeepSeek server search if enabled.":"Check DNS, connection and TLS.");
    return _strdup(msg);
}
/* Explicit, paid DeepSeek Fetch API call. Caller must confirm the cost first. */
static char *deepseek_web_fetch(const char *url,const char *key) {
    size_t len=strlen(url);
    if(!len||len>8192)return _strdup("Expected an http(s) URL up to 8192 characters.");
    const char *scheme=strncmp(url,"https://",8)?strncmp(url,"http://",7)?NULL:url+7:url+8;
    if(!scheme||!*scheme)return _strdup("Expected an http(s) URL.");
    for(const char *q=url;*q;q++)if(*q<=32)return _strdup("URL contains space or control characters.");
    const char *slash=strchr(scheme,'/');
    const char *end=slash?slash:url+len;
    for(const char *q=scheme;q<end;q++)if(*q=='@')return _strdup("URL credentials are not supported.");
    Json *body=cJSON_CreateObject();add(body,"url",url);
    char *json=cJSON_PrintUnformatted(body);drop(body);
    if(!json)return _strdup("Out of memory.");
    Reply r={0};char *resp=NULL;
    int code=post_path("api.deepseek.com",0,0,"/v1/tools/fetch","application/json",key,json,&resp,&r);
    free(json);
    if(code!=200){
        char detail[600];describe_error(&r,detail,sizeof detail);
        char *out=calloc(800,1);
        if(out)wsprintfA(out,"DeepSeek fetch failed (%d): %s",code,detail);
        release(&r);free(resp);
        return out?out:_strdup("DeepSeek fetch failed.");
    }
    Json *j=resp?cJSON_ParseWithOpts(resp,NULL,0):NULL;
    free(resp);
    if(!j){release(&r);return _strdup("Invalid JSON response from Fetch API.");}
    const char *title=str(get(j,"title")),*content=str(get(j,"content"));
    size_t tl=strlen(title),cl=strlen(content);
    if(tl>500){tl=500;while(tl&&((unsigned char)title[tl]&0xC0)==0x80)tl--;}
    size_t full=cl;
    if(cl>60000){cl=60000;while(cl&&((unsigned char)content[cl]&0xC0)==0x80)cl--;}
    char *out=calloc(tl+cl+80,1);
    if(out){
        memcpy(out,title,tl);memcpy(out+tl,"\n",1);memcpy(out+tl+1,content,cl);
        if(cl<full)strcpy(out+tl+1+cl,"\n[truncated to 60000 bytes]");
    }
    drop(j);release(&r);
    return out?out:_strdup("Out of memory.");
}
