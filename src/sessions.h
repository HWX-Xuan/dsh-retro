#include <wincrypt.h>
/* Only persist question/answer pairs, under the current Windows user's DPAPI key. */
#define SAVED 8
typedef struct {wchar_t path[MAX_PATH],title[64];FILETIME stamp;} Recent;
static Recent recent[SAVED];
static wchar_t store_dir[MAX_PATH],current_file[MAX_PATH];
static int remember=1;
static Json *pairs_only(Json *history) {
    Json *pairs=cJSON_CreateArray(),*m;
    cJSON_ArrayForEach(m,history){
        if(!strcmp(str(get(m,"role")),"user")||(!strcmp(str(get(m,"role")),"assistant")&&!get(m,"tool_calls")))
            message(pairs,str(get(m,"role")),str(get(m,"content")));
    }
    return pairs;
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
static void recent_files(void){
    memset(recent,0,sizeof recent);
    DWORD n=GetEnvironmentVariableW(L"APPDATA",store_dir,190);
    if(!n||n>=190){store_dir[0]=0;remember=0;return;}
    lstrcatW(store_dir,L"\\dsh-winxp");
    CreateDirectoryW(store_dir,NULL);
    if(!safe_dir(store_dir)){store_dir[0]=0;remember=0;return;}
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
        wchar_t *title=wide(str(get(item(a,0),"content")));
        for(wchar_t *p=title;*p;p++)if(*p<32)*p=' ';
        lstrcpynW(recent[i].title,*title?title:L"无法读取",62);
        drop(a);free(title);
    }
}
static int persist_chat(void){
    if(!remember||!*store_dir||!task.history->child)return 0;
    Json *a=pairs_only(task.history);
    char *s=cJSON_PrintUnformatted(a);drop(a);
    if(!s)return 0;
    DATA_BLOB in={(DWORD)strlen(s)+1,(BYTE*)s},out={0};
    int ok=0;
    if(in.cbData<=1048576&&CryptProtectData(&in,L"dsh-winxp",NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&out)){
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
