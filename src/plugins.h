/* Local external tools: plugins\<name>.json plus a local command. No JS runtime. */
static int plugin_name_ok(const char *s) {
    size_t n=strlen(s);
    if(n<1||n>64||s[0]=='-'||s[n-1]=='-')return 0;
    for(size_t i=0;i<n;i++) {
        char c=s[i];
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return 0;
    }
    if(!strcmp(s,"search")||!strcmp(s,"open_page")||!strcmp(s,"find_in_page")||
       !strcmp(s,"deepseek_web_search")||!strcmp(s,"deepseek_read_url"))return 0;
    return 1;
}
static int plugin_tool_exists(Json *tools,const char *name) {
    Json *t;
    cJSON_ArrayForEach(t,tools)if(!strcmp(str(get(get(t,"function"),"name")),name))return 1;
    return 0;
}
static wchar_t *plugin_env_name(const char *key) {
    char name[80];wsprintfA(name,"DSH_ARG_%s",key);
    return wide(name);
}
static void plugin_load(Json *tools) {
    if(permission<WITH_SHELL)return;
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(L"plugins\\*.json",&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    int count=0;
    do {
        if(count>=32)break;
        if(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
           FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN))continue;
        wchar_t path[MAX_PATH];wsprintfW(path,L"plugins\\%s",fd.cFileName);
        DWORD size=0;char *raw=readfile(path,65536,&size);
        if(!raw)continue;
        Json *j=cJSON_ParseWithOpts(raw,NULL,1);free(raw);
        if(!j)continue;
        const char *name=str(get(j,"name")),*desc=str(get(j,"description"));
        const char *fields=str(get(j,"fields")),*command=str(get(j,"command"));
        if(!plugin_name_ok(name)||!*desc||!*fields||!*command||strlen(desc)>500||
           strlen(fields)>300||strlen(command)>400||strpbrk(command,"\r\n\"")||
           plugin_tool_exists(tools,name)){drop(j);continue;}
        define_tool(tools,name,desc,fields);count++;
        drop(j);
    }while(FindNextFileW(h,&fd));
    FindClose(h);
}
static void plugin_env_clear(Json *args) {
    Json *a;
    cJSON_ArrayForEach(a,args) {
        const char *key=a->string;
        if(!key||!*key||strlen(key)>40)continue;
        int ok=1;
        for(const char *p=key;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_')){ok=0;break;}
        if(!ok)continue;
        wchar_t *name=plugin_env_name(key);
        if(name){SetEnvironmentVariableW(name,NULL);free(name);}
    }
    SetEnvironmentVariableW(L"DSH_PLUGIN_ARGS",NULL);
    SetEnvironmentVariableW(L"DSH_PLUGIN_NAME",NULL);
}
static char *plugin_call(const char *op,Json *args) {
    if(permission<WITH_SHELL)return NULL;
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(L"plugins\\*.json",&fd);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    char *result=NULL;
    do {
        if(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
           FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN))continue;
        wchar_t path[MAX_PATH];wsprintfW(path,L"plugins\\%s",fd.cFileName);
        DWORD size=0;char *raw=readfile(path,65536,&size);
        if(!raw)continue;
        Json *j=cJSON_ParseWithOpts(raw,NULL,1);free(raw);
        if(!j)continue;
        if(strcmp(str(get(j,"name")),op)){drop(j);continue;}
        const char *command=str(get(j,"command"));
        wchar_t *wc=wide(command);
        wchar_t full[600]={0};
        DWORD n=wc?GetFullPathNameW(wc,600,full,NULL):0;
        free(wc);
        if(!n||n>=600){drop(j);continue;}
        char *cmd=utf(full);
        if(!cmd||strlen(cmd)>520){free(cmd);drop(j);continue;}
        Json *a;
        char *argjson=cJSON_PrintUnformatted(args);
        if(argjson) {
            wchar_t *w=wide(argjson);
            if(w)SetEnvironmentVariableW(L"DSH_PLUGIN_ARGS",w);
            free(w);
        }
        wchar_t *wn=wide(op);
        if(wn)SetEnvironmentVariableW(L"DSH_PLUGIN_NAME",wn);
        free(wn);
        cJSON_ArrayForEach(a,args) {
            const char *key=a->string;
            if(!key||!*key||strlen(key)>40)continue;
            int ok=1;
            for(const char *p=key;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_')){ok=0;break;}
            if(!ok)continue;
            char *value=NULL;
            if(cJSON_IsString(a))value=a->valuestring;
            else value=cJSON_PrintUnformatted(a);
            if(value) {
                wchar_t *name=plugin_env_name(key);
                wchar_t *w=wide(value);
                if(w&&name)SetEnvironmentVariableW(name,w);
                free(name);
                free(w);
            }
            if(!cJSON_IsString(a))free(value);
        }
        free(argjson);
        result=launch_command(root,cmd,0);
        plugin_env_clear(args);
        free(cmd);drop(j);
        break;
    }while(FindNextFileW(h,&fd));
    FindClose(h);
    return result;
}
