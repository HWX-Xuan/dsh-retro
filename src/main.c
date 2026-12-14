#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commdlg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "cJSON.h"
typedef cJSON Json;
#define get cJSON_GetObjectItemCaseSensitive
#define item cJSON_GetArrayItem
#define add cJSON_AddStringToObject
#define put cJSON_AddItemToObject
#define push cJSON_AddItemToArray
#define drop cJSON_Delete
static const char *str(Json *j) { return cJSON_IsString(j)?j->valuestring:""; }
static wchar_t *wide(const char *s) {
    int n=MultiByteToWideChar(CP_UTF8,0,s,-1,NULL,0);
    wchar_t *w=calloc(n+1,sizeof *w);
    if(w&&n) MultiByteToWideChar(CP_UTF8,0,s,-1,w,n);
    return w;
}
static char *utf(const wchar_t *w) {
    int n=WideCharToMultiByte(CP_UTF8,0,w,-1,NULL,0,NULL,NULL);
    char *s=calloc(n+1,1);
    if(s&&n) WideCharToMultiByte(CP_UTF8,0,w,-1,s,n,NULL,NULL);
    return s;
}
static char *readfile(const wchar_t *path,DWORD limit,DWORD *size) {
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE) return NULL;
    DWORD hi=0,n=GetFileSize(h,&hi),got=0;
    char *s=NULL;
    if(!hi&&n<=limit&&(s=calloc(n+1,1))) {
        if(!ReadFile(h,s,n,&got,NULL)||got!=n) {free(s);s=NULL;}
        else if(size) *size=n;
    }
    CloseHandle(h);
    return s;
}
static int savefile(const wchar_t *path,const char *s,DWORD mode) {
    HANDLE h=CreateFileW(path,GENERIC_WRITE,0,NULL,mode,FILE_ATTRIBUTE_NORMAL,NULL);
    DWORD n=0;
    if(h==INVALID_HANDLE_VALUE) return 0;
    int ok=WriteFile(h,s,strlen(s),&n,NULL)&&n==strlen(s);
    CloseHandle(h);
    return ok;
}
static void display(const char *s);
static int confirm(const wchar_t *text);
#ifdef TEST
#define trace_update() ((void)0)
#else
static void trace_update(void);
#endif
typedef struct {char *s;size_t len,cap;} Buffer;
static int append(Buffer *b,const char *s) {
    size_t n=strlen(s);
    if(n+b->len>1048576) return 0;
    if(b->len+n+1>b->cap) {
        size_t cap=(n+b->len+64)*2;
        void *p=realloc(b->s,cap);
        if(!p) return 0;
        b->s=p;b->cap=cap;
    }
    memcpy(b->s+b->len,s,n+1);
    b->len+=n;
    return 1;
}
typedef struct {Buffer id,name,args;} Call;
typedef struct {Buffer line,text;Call calls[8];int count,failed;} Reply;
static void release(Reply *r) {
    for(int i=0;i<8;i++) {
        free(r->calls[i].id.s);free(r->calls[i].name.s);free(r->calls[i].args.s);
    }
    free(r->line.s);free(r->text.s);
}
static int event(Json *j,Reply *r) {
    if(!j) return -1;
    if(get(j,"error")) {
        display(str(get(get(j,"error"),"message")));
        r->failed=1;
        return -1;
    }
    if(get(j,"notice")) { display("\n  •  ");display(str(get(j,"notice")));display("\n");return 0; }
    Json *choice=item(get(j,"choices"),0),*delta=get(choice,"delta");
    if(!strcmp(str(get(choice,"finish_reason")),"length")) {
        display("\n[达到输出上限]");r->failed=1;
    }
    const char *s=str(get(delta,"content"));
    if(*s) {if(!append(&r->text,s)) return -1;display(s);}
    Json *tool;
    cJSON_ArrayForEach(tool,get(delta,"tool_calls")) {
        Json *ix=get(tool,"index"),*fn=get(tool,"function");
        if(!cJSON_IsNumber(ix)||ix->valueint<0||ix->valueint>=8) return -1;
        int i=ix->valueint;
        if(r->count<=i) r->count=i+1;
        Call *a=&r->calls[i];
        if(!append(&a->id,str(get(tool,"id")))||!append(&a->name,str(get(fn,"name")))||
           !append(&a->args,str(get(fn,"arguments")))) return -1;
    }
    return 0;
}
static int event_byte(Reply *r,int b) {
    Buffer *l=&r->line;
    if(b=='\r') return 0;
    if(!b) return -1;
    if(b!='\n') {char ch[]={(char)b,0};return append(l,ch)?0:-1;}
    if(!l->len) return 0;
    l->len=0;
    if(strncmp(l->s,"data:",5)) return 0;
    char *s=l->s+5;
    while(*s==' ') s++;
    if(!strcmp(s,"[DONE]")) return (r->text.len||r->count)&&!r->failed?1:-1;
    Json *j=cJSON_ParseWithOpts(s,NULL,1);
    int code=event(j,r);
    drop(j);
    return code;
}
#include "net.h"
#include "agent.h"
#include "skills.h"
#ifdef TEST
#include "../tests/runner.h"
#else
#include "window.h"
#endif
void start(void) {
    WSADATA wsa;
    InitializeCriticalSection(&socketLock);
    if(WSAStartup(MAKEWORD(2,2),&wsa)) ExitProcess(10);
    int rc=run();
    WSACleanup();
    DeleteCriticalSection(&socketLock);
    ExitProcess(rc);
}
