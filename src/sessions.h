#include <wincrypt.h>
/* Only persist question/answer pairs, under the current Windows user's DPAPI key. */
#define SAVED 8
typedef struct {wchar_t path[MAX_PATH],title[64];FILETIME stamp;} Recent;
static Recent recent[SAVED];
static wchar_t store_dir[MAX_PATH],current_file[MAX_PATH];
static int remember=1;
static char *content_text(Json *m) {
    Json *c=get(m,"content");
    if(cJSON_IsString(c))return _strdup(c->valuestring?c->valuestring:"");
    Buffer b={0};
    if(cJSON_IsArray(c)) {
        Json *part;
        cJSON_ArrayForEach(part,c) {
            const char *type=str(get(part,"type"));
            if(!strcmp(type,"text")) {
                if(b.len&&!append(&b,"\n"))break;
                if(!append(&b,str(get(part,"text"))))break;
            } else if(!strcmp(type,"image_url")||!strcmp(type,"file")) {
                if(b.len&&!append(&b," "))break;
                if(!append(&b,"[图片]"))break;
            }
        }
    }
    return b.s?b.s:_strdup("");
}
static Json *pairs_only(Json *history) {
    Json *pairs=cJSON_CreateArray(),*m;
    cJSON_ArrayForEach(m,history){
        if(!strcmp(str(get(m,"role")),"user")||(!strcmp(str(get(m,"role")),"assistant")&&!get(m,"tool_calls"))) {
            char *text=content_text(m);
            message(pairs,str(get(m,"role")),text);
            free(text);
        }
    }
    return pairs;
}
static Json *saved_pairs(Json *history) {
    Json *pairs=cJSON_CreateArray(),*m;
    cJSON_ArrayForEach(m,history){
        const char *role=str(get(m,"role"));
        if(!strcmp(role,"user")||(!strcmp(role,"assistant")&&!get(m,"tool_calls"))) {
            char *text=content_text(m);
            Json *out=message(pairs,role,text);
            free(text);
            const char *reason=str(get(m,"reasoning_content"));
            if(!strcmp(role,"assistant")&&*reason)add(out,"reasoning_content",reason);
        }
    }
    return pairs;
}
static int compact_auto(void) {
    if(task.ctx_tokens<850000)return 0;
    Json *a=pairs_only(task.history);
    while(cJSON_GetArraySize(a)>12){cJSON_DeleteItemFromArray(a,0);cJSON_DeleteItemFromArray(a,0);}
    drop(task.history);task.history=a;
    task.ctx_tokens=0;current_file[0]=0;
    return 1;
}
static int valid_history(Json *a){
    if(!cJSON_IsArray(a))return 0;
    int i=0;Json *m;
    cJSON_ArrayForEach(m,a){
        if(strcmp(str(get(m,"role")),i%2?"assistant":"user")||!cJSON_IsString(get(m,"content")))return 0;
        i++;
    }
    return i&&!(i%2);
}
static int history_has_tools(Json *history) {
    Json *m;
    cJSON_ArrayForEach(m,history){
        if(!strcmp(str(get(m,"role")),"tool")||get(m,"tool_calls")||get(m,"server_tool_calls"))return 1;
    }
    return 0;
}
static int history_has_images(Json *history) {
    Json *m,*part;
    cJSON_ArrayForEach(m,history){
        Json *content=get(m,"content");
        if(!cJSON_IsArray(content))continue;
        cJSON_ArrayForEach(part,content)
            if(!strcmp(str(get(part,"type")),"image_url"))return 1;
    }
    return 0;
}
static Json *recall_file(const wchar_t *file){
    DWORD n;
    char *data=readfile(file,2097152,&n);
    if(!data)return NULL;
    DATA_BLOB in={n,(BYTE*)data},out={0};
    Json *j=NULL;
    if(CryptUnprotectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&out)){
        j=cJSON_ParseWithLength((char*)out.pbData,out.cbData);LocalFree(out.pbData);
    }
    free(data);
    if(!valid_history(j)){drop(j);return NULL;}
    return j;
}
static int save_secret(const char *key) {
    if(!*store_dir||!key||!*key||strlen(key)>512)return 0;
    DATA_BLOB in={(DWORD)strlen(key)+1,(BYTE*)key},out={0};
    if(!CryptProtectData(&in,L"dsh-retro-key",NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&out))return 0;
    wchar_t path[MAX_PATH],tmp[MAX_PATH];
    wsprintfW(path,L"%s\\apikey.bin",store_dir);wsprintfW(tmp,L"%s.tmp",path);
    HANDLE h=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL);
    int ok=0;
    if(h!=INVALID_HANDLE_VALUE){
        DWORD n=0;ok=WriteFile(h,out.pbData,out.cbData,&n,NULL)&&n==out.cbData;
        CloseHandle(h);
        if(ok)ok=MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if(!ok)DeleteFileW(tmp);
    }
    LocalFree(out.pbData);
    return ok;
}
static char *load_secret(void) {
    if(!*store_dir)return NULL;
    wchar_t path[MAX_PATH];wsprintfW(path,L"%s\\apikey.bin",store_dir);
    DWORD n=0;char *data=readfile(path,4096,&n);
    if(!data||!n){free(data);return NULL;}
    DATA_BLOB in={n,(BYTE*)data},out={0};char *key=NULL;
    if(CryptUnprotectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&out)){
        if(out.cbData&&((char*)out.pbData)[out.cbData-1]==0)key=_strdup((char*)out.pbData);
        LocalFree(out.pbData);
    }
    free(data);
    return key;
}
static void migrate_legacy_store(const wchar_t *old_dir) {
    if(GetFileAttributesW(old_dir)==INVALID_FILE_ATTRIBUTES)return;
    wchar_t mask[MAX_PATH];wsprintfW(mask,L"%s\\*.dsh",old_dir);
    WIN32_FIND_DATAW fd;HANDLE h=FindFirstFileW(mask,&fd);
    if(h!=INVALID_HANDLE_VALUE){
        do {
            if(!(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))){
                wchar_t src[MAX_PATH],dst[MAX_PATH];
                wsprintfW(src,L"%s\\%s",old_dir,fd.cFileName);
                wsprintfW(dst,L"%s\\%s",store_dir,fd.cFileName);
                if(GetFileAttributesW(dst)==INVALID_FILE_ATTRIBUTES)CopyFileW(src,dst,FALSE);
            }
        }while(FindNextFileW(h,&fd));
        FindClose(h);
    }
    wchar_t src[MAX_PATH],dst[MAX_PATH];
    wsprintfW(src,L"%s\\apikey.bin",old_dir);
    wsprintfW(dst,L"%s\\apikey.bin",store_dir);
    if(GetFileAttributesW(src)!=INVALID_FILE_ATTRIBUTES&&GetFileAttributesW(dst)==INVALID_FILE_ATTRIBUTES)CopyFileW(src,dst,FALSE);
}
static void recent_files(void){
    memset(recent,0,sizeof recent);
    DWORD n=GetEnvironmentVariableW(L"APPDATA",store_dir,190);
    if(!n||n>=190){store_dir[0]=0;remember=0;return;}
    lstrcatW(store_dir,L"\\dsh-retro");
    CreateDirectoryW(store_dir,NULL);
    if(!safe_dir(store_dir)){store_dir[0]=0;remember=0;return;}
    {
        wchar_t old_dir[MAX_PATH];DWORD m=GetEnvironmentVariableW(L"APPDATA",old_dir,190);
        if(m&&m<190){lstrcatW(old_dir,L"\\dsh-winxp");migrate_legacy_store(old_dir);}
    }
    wchar_t mask[MAX_PATH];wsprintfW(mask,L"%s\\*.dsh",store_dir);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(mask,&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    do {
        if(lstrlenW(fd.cFileName)>44||fd.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))continue;
        for(int i=0;i<SAVED;i++)if(CompareFileTime(&fd.ftLastWriteTime,&recent[i].stamp)>0) {
            memmove(recent+i+1,recent+i,(SAVED-1-i)*sizeof(Recent));
            recent[i].stamp=fd.ftLastWriteTime;
            wsprintfW(recent[i].path,L"%s\\%s",store_dir,fd.cFileName);break;
        }
    }while(FindNextFileW(h,&fd));
    FindClose(h);
    for(int i=0;i<SAVED&&*recent[i].path;i++) {
        Json *a=recall_file(recent[i].path);
        const char *saved_title=str(get(item(a,0),"title"));
        wchar_t *title=wide(*saved_title?saved_title:str(get(item(a,0),"content")));
        for(wchar_t *p=title;*p;p++)if(*p<32)*p=' ';
        lstrcpynW(recent[i].title,*title?title:L"无法读取",62);
        drop(a);free(title);
    }
}
static int persist_chat(void){
    if(!remember||!*store_dir||!task.history->child)return 0;
    Json *a=saved_pairs(task.history),*first=item(a,0);
    if(first){
        if(goal)add(first,"goal",goal);
        if(todo)add(first,"todo",todo);
        if(*task.title)add(first,"title",task.title);
        cJSON_AddNumberToObject(first,"ctx_tokens",task.ctx_tokens);
        cJSON_AddNumberToObject(first,"total_tokens",task.total_tokens);
        cJSON_AddNumberToObject(first,"prompt_total",task.prompt_total);
        cJSON_AddNumberToObject(first,"completion_total",task.completion_total);
        cJSON_AddNumberToObject(first,"cache_hit",task.cache_hit);
        cJSON_AddNumberToObject(first,"tokens",task.tokens);
        cJSON_AddNumberToObject(first,"rounds",task.rounds);
    }
    char *s=cJSON_PrintUnformatted(a);drop(a);
    if(!s)return 0;
    DATA_BLOB in={(DWORD)strlen(s)+1,(BYTE*)s},out={0};
    int ok=0;
    if(in.cbData<=1048576&&CryptProtectData(&in,L"dsh-retro",NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&out)){
        wchar_t tmp[MAX_PATH],file[MAX_PATH];
        if(*current_file)lstrcpyW(file,current_file);
        else {
            FILETIME ft;GetSystemTimeAsFileTime(&ft);
            wsprintfW(file,L"%s\\%08lx%08lx-%lu.dsh",store_dir,ft.dwHighDateTime,ft.dwLowDateTime,GetCurrentProcessId());
        }
        wsprintfW(tmp,L"%s.tmp",file);
        HANDLE h=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL);
        if(h!=INVALID_HANDLE_VALUE) {
            DWORD n=0;ok=WriteFile(h,out.pbData,out.cbData,&n,NULL)&&n==out.cbData;
            CloseHandle(h);
            if(ok)ok=MoveFileExW(tmp,file,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
            if(ok)lstrcpyW(current_file,file);else DeleteFileW(tmp);
        }
        LocalFree(out.pbData);
    }
    free(s);return ok;
}

static char *history_query(const char *q){
    if(!*q||strlen(q)>200)return _strdup("Provide a short nonempty query.");
    if(permission!=FULL_ACCESS&&!confirm(L"允许搜索最近 8 个本地会话，并将匹配的问答片段发给模型？"))return _strdup("Denied by user.");
    Buffer b={0};
    for(int i=0;i<SAVED&&recent[i].path[0]&&!cancelled;i++){
        Json *a=recall_file(recent[i].path),*m;
        cJSON_ArrayForEach(m,a){
            const char *hit=strstr(str(get(m,"content")),q);
            if(!hit||b.len>=12000)continue;
            char label[40];wsprintfA(label,"Session %d ",i+1);
            append(&b,label);append(&b,str(get(m,"role")));append(&b,"  ");
            int len=min(600,(int)strlen(hit));while(len&&(hit[len]&0xc0)==0x80)len--;
            char part[601]={0};memcpy(part,hit,len);append(&b,part);append(&b,"\n");
        }
        drop(a);
    }
    return b.s?b.s:_strdup("No recent matches.");
}
