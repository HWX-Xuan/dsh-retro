/* Experimental stdio MCP client. Manifests live in mcp\*.json. */
#define MCP_MAX 8
#define MCP_TOOLS 48
typedef struct {
    char name[48];
    HANDLE process,thread,job,input,output;
    int next_id;
    char *in;
    size_t inlen,incap;
} McpServer;
static McpServer mcp_servers[MCP_MAX];
static int mcp_server_count;
static char mcp_names[MCP_TOOLS][96];
static int mcp_owner[MCP_TOOLS];
static char mcp_orig[MCP_TOOLS][72];
static char mcp_desc[MCP_TOOLS][512];
static Json *mcp_schema[MCP_TOOLS];
static int mcp_tool_count;
static char mcp_seen[MCP_MAX][48];
static int mcp_seen_count;

static void mcp_clean(char *dst,size_t cap,const char *src) {
    size_t j=0;
    for(const char *p=src;*p&&j+1<cap;p++){
        char c=*p;
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-')dst[j++]=c;
        else dst[j++]='_';
    }
    dst[j]=0;
}
static void mcp_append_in(McpServer *s,const char *data,size_t n) {
    if(s->inlen+n+1>s->incap){
        size_t cap=s->incap?s->incap:4096;
        while(cap<s->inlen+n+1)cap*=2;
        if(cap>1024*1024)cap=1024*1024;
        char *p=realloc(s->in,cap);if(!p)return;
        s->in=p;s->incap=cap;
    }
    if(s->inlen+n+1>s->incap)n=s->incap>s->inlen+1?s->incap-s->inlen-1:0;
    memcpy(s->in+s->inlen,data,n);s->inlen+=n;s->in[s->inlen]=0;
}
static int mcp_write(McpServer *s,const char *data,size_t n) {
    DWORD w=0;if(!s->input||!WriteFile(s->input,data,(DWORD)n,&w,NULL))return 0;
    return w==n;
}
static Json *mcp_request(McpServer *s,const char *method,Json *params,int timeout,char **error) {
    Json *req=cJSON_CreateObject();
    add(req,"jsonrpc","2.0");cJSON_AddNumberToObject(req,"id",++s->next_id);add(req,"method",method);
    if(params)put(req,"params",cJSON_Duplicate(params,1));
    char *line=cJSON_PrintUnformatted(req);drop(req);
    if(!line){if(error)*error=_strdup("Could not encode MCP request.");return NULL;}
    size_t len=strlen(line);char *send=malloc(len+2);if(!send){free(line);if(error)*error=_strdup("Out of memory.");return NULL;}
    memcpy(send,line,len);send[len]='\n';send[len+1]=0;free(line);
    int ok=mcp_write(s,send,len+1);free(send);
    if(!ok){if(error)*error=_strdup("MCP server input pipe closed.");return NULL;}
    DWORD start=GetTickCount();
    for(;;){
        char *nl=memchr(s->in,'\n',s->inlen);
        while(nl){
            size_t llen=nl-s->in;char *text=malloc(llen+1);memcpy(text,s->in,llen);text[llen]=0;
            memmove(s->in,nl+1,s->inlen-llen-1);s->inlen-=llen+1;s->in[s->inlen]=0;
            if(llen&&text[llen-1]=='\r')text[llen-1]=0;
            Json *msg=cJSON_ParseWithOpts(text,NULL,1);free(text);
            if(msg){
                Json *rid=get(msg,"id"),*err=get(msg,"error");
                if(rid&&cJSON_IsNumber(rid)&&rid->valueint==s->next_id){
                    if(err){char *j=cJSON_PrintUnformatted(err);if(error)*error=j?_strdup(j):_strdup("MCP error.");free(j);drop(msg);return NULL;}
                    if(error)*error=NULL;return msg;
                }
                drop(msg);
            }
            nl=memchr(s->in,'\n',s->inlen);
        }
        DWORD avail=0;
        if(PeekNamedPipe(s->output,NULL,0,NULL,&avail,NULL)) {
            if(avail){
                char block[2048];DWORD n=0;
                if(ReadFile(s->output,block,min(avail,sizeof block),&n,NULL)&&n)mcp_append_in(s,block,n);
                continue;
            }
        } else break;
        if(GetTickCount()-start>=(DWORD)timeout)break;
        Sleep(10);
    }
    if(error)*error=_strdup("MCP server did not answer in time.");
    return NULL;
}
static char *mcp_quote(const char *s) {
    Buffer b={0};append(&b,"\"");for(const char *p=s;*p;p++){if(*p=='"'||*p=='\\')append(&b,"\\");char c[2]={*p,0};append(&b,c);}append(&b,"\"");return b.s;
}
static int mcp_spawn(McpServer *s,const char *command,Json *args,const wchar_t *dir) {
    Buffer line={0};append(&line,command);Json *a;
    cJSON_ArrayForEach(a,args){if(cJSON_IsString(a)&&a->valuestring){append(&line," ");char *q=mcp_quote(a->valuestring);append(&line,q);free(q);}}
    wchar_t *cmd=wide(line.s?line.s:"");free(line.s);
    if(!cmd)return 0;
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,TRUE};
    HANDLE inR=NULL,inW=NULL,outR=NULL,outW=NULL,job=NULL,nul=INVALID_HANDLE_VALUE;
    PROCESS_INFORMATION pi={0};STARTUPINFOW si={sizeof si};
    if(!CreatePipe(&inR,&inW,&sa,0)||!SetHandleInformation(inW,HANDLE_FLAG_INHERIT,0))goto fail;
    if(!CreatePipe(&outR,&outW,&sa,0)||!SetHandleInformation(outR,HANDLE_FLAG_INHERIT,0))goto fail;
    nul=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,NULL);
    if(nul==INVALID_HANDLE_VALUE)goto fail;
    job=CreateJobObjectW(NULL,NULL);if(!job)goto fail;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits);
    si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    si.hStdInput=inR;si.hStdOutput=outW;si.hStdError=nul;
    if(!CreateProcessW(NULL,cmd,NULL,NULL,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,NULL,dir,&si,&pi))goto fail;
    if(!AssignProcessToJobObject(job,pi.hProcess)||ResumeThread(pi.hThread)==(DWORD)-1){TerminateProcess(pi.hProcess,1);goto fail;}
    CloseHandle(inR);CloseHandle(outW);CloseHandle(nul);
    s->process=pi.hProcess;s->thread=pi.hThread;s->job=job;s->input=inW;s->output=outR;
    free(cmd);return 1;
fail:
    free(cmd);
    if(pi.hProcess)CloseHandle(pi.hProcess);if(pi.hThread)CloseHandle(pi.hThread);
    if(inR)CloseHandle(inR);if(inW)CloseHandle(inW);if(outR)CloseHandle(outR);if(outW)CloseHandle(outW);
    if(job)CloseHandle(job);if(nul!=INVALID_HANDLE_VALUE)CloseHandle(nul);
    return 0;
}
static void mcp_define_tool(Json *tools,const char *name,const char *desc,Json *schema) {
    Json *call=cJSON_CreateObject();push(tools,call);add(call,"type","function");
    Json *fn=cJSON_AddObjectToObject(call,"function");add(fn,"name",name);add(fn,"description",desc);
    Json *params=schema&&cJSON_IsObject(schema)?cJSON_Duplicate(schema,1):cJSON_CreateObject();
    if(!cJSON_IsObject(params)){drop(params);params=cJSON_CreateObject();}
    put(fn,"parameters",params);
}
static int mcp_tool_name_exists(const char *name) {
    for(int i=0;i<mcp_tool_count;i++)if(!strcmp(mcp_names[i],name))return 1;
    return 0;
}
static void mcp_discard(McpServer *s) {
    if(s->job)TerminateJobObject(s->job,1);
    if(s->input)CloseHandle(s->input);if(s->output)CloseHandle(s->output);
    if(s->process)CloseHandle(s->process);if(s->thread)CloseHandle(s->thread);if(s->job)CloseHandle(s->job);
    free(s->in);memset(s,0,sizeof *s);
}
static int mcp_load_server(const char *file,const wchar_t *dir) {
    char path[600];wsprintfA(path,"mcp\\%s",file);
    wchar_t *wp=wide(path);char *raw=wp?readfile(wp,64*1024,NULL):NULL;free(wp);
    if(!raw)return 0;
    Json *m=cJSON_Parse(raw);free(raw);if(!m)return 0;
    const char *name=str(get(m,"name")),*command=str(get(m,"command"));
    char clean[48];mcp_clean(clean,sizeof clean,name);
    if(!*clean||!*command){drop(m);return 0;}
    for(int i=0;i<mcp_server_count;i++)if(!strcmp(mcp_servers[i].name,clean)){drop(m);return 0;}
    for(int i=0;i<mcp_seen_count;i++)if(!strcmp(mcp_seen[i],clean)){drop(m);return 0;}
    if(mcp_server_count>=MCP_MAX||mcp_tool_count>=MCP_TOOLS){drop(m);return 0;}
    if(mcp_seen_count>=MCP_MAX){drop(m);return 0;}
    McpServer *s=&mcp_servers[mcp_server_count];memset(s,0,sizeof *s);lstrcpynA(s->name,clean,sizeof s->name);
    lstrcpynA(mcp_seen[mcp_seen_count++],clean,sizeof mcp_seen[0]);
    Json *args=get(m,"args");if(!cJSON_IsArray(args))args=NULL;
    if(!mcp_spawn(s,command,args,dir)){drop(m);return 0;}
    Json *params=cJSON_CreateObject();add(params,"protocolVersion","2024-11-05");
    put(params,"capabilities",cJSON_CreateObject());
    Json *ci=cJSON_CreateObject();add(ci,"name","dsh-retro");add(ci,"version","0.4");put(params,"clientInfo",ci);
    char *err=NULL;Json *resp=mcp_request(s,"initialize",params,8000,&err);
    drop(params);
    if(!resp){if(err)free(err);mcp_discard(s);drop(m);return 0;}
    if(!get(resp,"result")){drop(resp);mcp_discard(s);drop(m);return 0;}
    drop(resp);
    char note[200]="{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n";
    mcp_write(s,note,strlen(note));
    char cursor[256]="";int pages=0,before=mcp_tool_count;
    while(pages++<10){
        Json *lp=cJSON_CreateObject();
        if(*cursor){add(lp,"cursor",cursor);}
        resp=mcp_request(s,"tools/list",lp,8000,&err);drop(lp);
        if(!resp){if(err)free(err);break;}
        Json *result=get(resp,"result"),*tools=get(result,"tools"),*tool;
        cJSON_ArrayForEach(tool,tools){
            if(mcp_tool_count>=MCP_TOOLS)break;
            const char *tn=str(get(tool,"name"));char orig[72];mcp_clean(orig,sizeof orig,tn);
            if(!*orig)continue;
            char full[96];wsprintfA(full,"mcp_%.28s_%.28s",s->name,orig);
            if(mcp_tool_name_exists(full))continue;
            lstrcpynA(mcp_names[mcp_tool_count],full,sizeof mcp_names[0]);
            lstrcpynA(mcp_orig[mcp_tool_count],orig,sizeof mcp_orig[0]);
            lstrcpynA(mcp_desc[mcp_tool_count],str(get(tool,"description")),sizeof mcp_desc[0]);
            mcp_schema[mcp_tool_count]=cJSON_Duplicate(get(tool,"inputSchema"),1);
            mcp_owner[mcp_tool_count]=mcp_server_count;
            mcp_tool_count++;
        }
        const char *next=str(get(result,"nextCursor"));
        if(*next){lstrcpynA(cursor,next,sizeof cursor);drop(resp);continue;}
        drop(resp);break;
    }
    if(mcp_tool_count==before){mcp_discard(s);drop(m);return 0;}
    mcp_server_count++;
    drop(m);
    return 1;
}
static void mcp_load(const wchar_t *dir) {
    WIN32_FIND_DATAW fd;HANDLE h=FindFirstFileW(L"mcp\\*.json",&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    do {
        char *file=utf(fd.cFileName);if(!file)continue;
        char path[300];lstrcpynA(path,file,sizeof path);free(file);
        mcp_load_server(path,dir);
    } while(FindNextFileW(h,&fd));
    FindClose(h);
}
static char *mcp_call(const char *op,Json *args) {
    if(permission<WITH_SHELL)return NULL;
    int idx=-1;
    for(int i=0;i<mcp_tool_count;i++)if(!strcmp(mcp_names[i],op)){idx=i;break;}
    if(idx<0)return NULL;
    McpServer *s=&mcp_servers[mcp_owner[idx]];
    char *args_json=args?cJSON_PrintUnformatted(args):_strdup("{}");
    Buffer pb={0};append(&pb,"允许调用 MCP 工具 ");append(&pb,s->name);append(&pb," / ");append(&pb,mcp_orig[idx]);
    append(&pb,"？\n\n参数：\n");if(args_json){if(strlen(args_json)>1600)args_json[1600]=0;append(&pb,args_json);}else append(&pb,"{}");
    append(&pb,"\n\n服务器为本地配置的外部程序。");free(args_json);
    wchar_t *q=wide(pb.s);free(pb.s);
    if(!q||cancelled||(permission!=FULL_ACCESS&&!confirm(q))||cancelled){free(q);return _strdup("Denied by user.");}
    free(q);
    Json *params=cJSON_CreateObject();add(params,"name",mcp_orig[idx]);
    put(params,"arguments",args&&cJSON_IsObject(args)?cJSON_Duplicate(args,1):cJSON_CreateObject());
    char *err=NULL;Json *resp=mcp_request(s,"tools/call",params,30000,&err);drop(params);
    if(!resp)return err?err:_strdup("MCP call failed.");
    Json *result=get(resp,"result");
    Buffer out={0};
    if(get(result,"isError"))append(&out,"MCP tool error:\n");
    Json *item;cJSON_ArrayForEach(item,get(result,"content")){
        const char *type=str(get(item,"type"));
        if(!strcmp(type,"text"))append(&out,str(get(item,"text")));
        else if(!strcmp(type,"image"))append(&out,"[image content omitted]\n");
        else {char *j=cJSON_PrintUnformatted(item);if(j){append(&out,j);append(&out,"\n");free(j);}}
        if(out.len>60000)break;
    }
    drop(resp);
    return out.s?out.s:_strdup("(no text content)");
}
static void mcp_shutdown(void) {
    for(int i=0;i<mcp_server_count;i++){
        McpServer *s=&mcp_servers[i];
        if(s->job)TerminateJobObject(s->job,1);
        if(s->input)CloseHandle(s->input);if(s->output)CloseHandle(s->output);
        if(s->process)CloseHandle(s->process);if(s->thread)CloseHandle(s->thread);if(s->job)CloseHandle(s->job);
        free(s->in);
    }
    for(int i=0;i<mcp_tool_count;i++){drop(mcp_schema[i]);mcp_schema[i]=NULL;}
    mcp_tool_count=0;mcp_seen_count=0;
    mcp_server_count=0;
}
