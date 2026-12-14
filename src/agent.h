/* Direct mode exchanges OpenAI-compatible messages. ACP owns its own history. */
typedef struct {
    char key[514],host[242],session[48];
    int bridge,pro,tools;
    char *prompt;
    Json *history;
} Task;
static Task task;
static const char schema[]=
"[{\"type\":\"function\",\"function\":{\"name\":\"list_files\",\"description\":\"List visible text files in the local workspace\",\"parameters\":{\"type\":\"object\",\"properties\":{}}}},"
"{\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"description\":\"Read a UTF-8 txt, md or csv file, max 32 KiB\",\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]}}},"
"{\"type\":\"function\",\"function\":{\"name\":\"create_file\",\"description\":\"Create a new txt, md or csv file in the workspace. No overwrite.\",\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"text\":{\"type\":\"string\"}},\"required\":[\"name\",\"text\"]}}}]";
static int allowed(const wchar_t *s) {
    int n=lstrlenW(s);
    if(n<4||n>100||s[0]=='.'||s[0]==' ') return 0;
    const wchar_t *ext=wcsrchr(s,L'.');
    if(!ext||(lstrcmpiW(ext,L".md")&&lstrcmpiW(ext,L".txt")&&lstrcmpiW(ext,L".csv"))) return 0;
    if(ext[-1]==' '||ext[-1]=='.') return 0;
    for(const wchar_t *p=s;p<ext;p++)
        if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||
            (*p>=0x4e00&&*p<=0x9fff)||*p==' '||*p=='_'||*p=='-')) return 0;
    wchar_t stem[101]={0};
    memcpy(stem,s,(ext-s)*sizeof *s);
    if(!lstrcmpiW(stem,L"CON")||!lstrcmpiW(stem,L"NUL")||!lstrcmpiW(stem,L"AUX")||!lstrcmpiW(stem,L"PRN")) return 0;
    if(ext-s==4) {
        stem[3]=0;
        if(!lstrcmpiW(stem,L"COM")||!lstrcmpiW(stem,L"LPT")) return 0;
    }
    return 1;
}
static char *tool(const char *op,Json *args) {
    const char *name=str(get(args,"name")),*content=str(get(args,"text"));
    int list=!strcmp(op,"list_files"),read=!strcmp(op,"read_file"),create=!strcmp(op,"create_file");
    wchar_t path[160]=L"workspace\\",*file=wide(name);
    if(!file||(!list&&(!(read||create)||!allowed(file)))||
        (create&&(!cJSON_IsString(get(args,"text"))||strlen(content)>32768))) {
        free(file);return _strdup("Unsupported tool, path or size.");
    }
    if(!list) lstrcatW(path,file);
    free(file);
    wchar_t question[512];
    wsprintfW(question,L"%s\n\n%s\n\n%s",list?L"允许列出工作区？":read?L"允许读取文件？":L"允许新建文件？",path,
        create?L"不会覆盖已有文件。文件内容由模型生成。":L"结果将发送给 DeepSeek。");
    if(cancelled||!confirm(question)||cancelled) return _strdup("Denied by user.");
    CreateDirectoryW(L"workspace",NULL);
    DWORD flags=GetFileAttributesW(L"workspace");
    if(flags==INVALID_FILE_ATTRIBUTES||!(flags&FILE_ATTRIBUTE_DIRECTORY)||(flags&FILE_ATTRIBUTE_REPARSE_POINT))
        return _strdup("Workspace unavailable.");
    if(list) {
        WIN32_FIND_DATAW fd;
        HANDLE h=FindFirstFileW(L"workspace\\*",&fd);
        Buffer b={0};
        append(&b,"Files:\n");
        if(h!=INVALID_HANDLE_VALUE) {
            do {
                if(!(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN))
                   &&allowed(fd.cFileName)) {
                    char *s=utf(fd.cFileName);append(&b,s);append(&b,"\n");free(s);
                }
            } while(b.len<8192&&FindNextFileW(h,&fd));
            FindClose(h);
        }
        return b.s;
    }
    if(create) return _strdup(savefile(path,content,CREATE_NEW)?"Created.":"Cannot create. Existing files are never replaced.");
    flags=GetFileAttributesW(path);
    if(flags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN)) return _strdup("Unavailable.");
    DWORD n;
    char *s=readfile(path,32768,&n);
    if(s&&strlen(s)==n) {
        wchar_t *w=wide(s);
        char *u=utf(w);
        free(w);
        int ok=!strcmp(u,s);free(u);
        if(ok) return s;
    }
    free(s);return _strdup("Expected UTF-8 text up to 32 KiB.");
}
static Json *message(Json *history,const char *role,const char *text) {
    Json *m=cJSON_CreateObject();
    add(m,"role",role);add(m,"content",text);push(history,m);
    return m;
}
static int process_tools(Reply *r,Json *m,Json *history) {
    Json *calls=cJSON_AddArrayToObject(m,"tool_calls");
    for(int i=0;i<r->count;i++) {
        Call *a=&r->calls[i];
        if(!a->id.len||!a->name.len||!a->args.len) return 0;
        Json *call=cJSON_CreateObject();
        push(calls,call);add(call,"id",a->id.s);add(call,"type","function");
        Json *f=cJSON_AddObjectToObject(call,"function");
        add(f,"name",a->name.s);add(f,"arguments",a->args.s);
    }
    for(int i=0;i<r->count;i++) {
        Call *a=&r->calls[i];
        Json *args=cJSON_ParseWithOpts(a->args.s,NULL,1);
        display("\n  •  ");display(a->name.s);display("  ");display(str(get(args,"name")));display("\n");
        char *result=cJSON_IsObject(args)?tool(a->name.s,args):_strdup("Bad arguments.");
        drop(args);
        Json *out=message(history,"tool",result);
        add(out,"tool_call_id",a->id.s);
        free(result);
        if(cancelled) return 0;
    }
    return 1;
}
static int turn(Task *t) {
    Json *history=t->bridge?cJSON_CreateArray():cJSON_Duplicate(t->history,1);
    message(history,"user",t->prompt);
    int status=0;
    for(int round=0;round<6&&!cancelled;round++) {
        Json *body=cJSON_CreateObject();
        cJSON_AddBoolToObject(body,"stream",1);
        if(t->bridge) add(body,"session",t->session);
        else {
            add(body,"model",t->pro?"deepseek-v4-pro":"deepseek-flash");
            add(cJSON_AddObjectToObject(body,"thinking"),"type","disabled");
            if(t->tools) put(body,"tools",cJSON_Parse(schema));
        }
        cJSON_AddItemReferenceToObject(body,"messages",history);
        char *json=cJSON_PrintUnformatted(body);
        drop(body);
        if(!json||strlen(json)>1048576) {free(json);status=-5;break;}
        Reply r={0};
        status=post(t->bridge?t->host:"api.deepseek.com",t->bridge,t->key,json,&r);
        free(json);
        if(status!=200) {release(&r);break;}
        Json *m=message(history,"assistant",r.text.s?r.text.s:"");
        if(!r.count) {
            release(&r);
            if(!t->bridge) {drop(t->history);t->history=history;history=NULL;}
            break;
        }
        if(t->bridge||!t->tools||round==5||!process_tools(&r,m,history)) {
            release(&r);status=-6;break;
        }
        release(&r);status=-6;
    }
    drop(history);
    return cancelled?-1:status;
}
