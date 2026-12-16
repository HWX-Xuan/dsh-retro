#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commdlg.h>
#include <stdlib.h>
#include <stdio.h>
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
static void display_reasoning(const char *s);
static void end_reasoning(void);
static int confirm(const wchar_t *text);
#if defined(TEST) || defined(CLI)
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
typedef struct {
    Buffer line,text,reason;
    Json *server,*citations;
    int tokens,prompt_tokens,completion_tokens,cache_hit;
    Call calls[8];
    int count,failed,reason_shown;
    char err_type[40],err_code[48],err_param[48],err_msg[240],req_id[80];
} Reply;
static void release(Reply *r) {
    for(int i=0;i<8;i++) {
        free(r->calls[i].id.s);free(r->calls[i].name.s);free(r->calls[i].args.s);
    }
    drop(r->server);drop(r->citations);free(r->reason.s);free(r->line.s);free(r->text.s);
}
static void sanitize_text(const char *in,char *out,int cap,const char *secret);
static void parse_error_json(Reply *r,Json *j,const char *secret);
static void describe_error(const Reply *r,char *out,int cap);
static const char *reply_secret;
static int event(Json *j,Reply *r) {
    if(!j) return -1;
    if(get(j,"error")) {
        parse_error_json(r,j,reply_secret);
        if(r->err_msg[0]) display(r->err_msg);
        else if(r->err_code[0]) display(r->err_code);
        else if(r->err_type[0]) display(r->err_type);
        else display("Model returned an error.");
        r->failed=1;
        return -1;
    }
    if(get(j,"notice")) { display("\n  •  ");display(str(get(j,"notice")));display("\n");return 0; }
    Json *choice=item(get(j,"choices"),0),*delta=get(choice,"delta");
    if(!strcmp(str(get(choice,"finish_reason")),"length")) {
        display("\n\n[回复达到长度上限，已停止。可发送“继续”让我接着写。]");
    }
    Json *usage=get(j,"usage"),*total=get(usage,"total_tokens");
    if(cJSON_IsNumber(total))r->tokens=total->valueint;
    Json *pt=get(usage,"prompt_tokens"),*ct=get(usage,"completion_tokens");
    if(cJSON_IsNumber(pt))r->prompt_tokens=pt->valueint;
    if(cJSON_IsNumber(ct))r->completion_tokens=ct->valueint;
    Json *hit=get(usage,"prompt_cache_hit_tokens");
    if(!hit)hit=get(get(usage,"prompt_tokens_details"),"cached_tokens");
    if(cJSON_IsNumber(hit))r->cache_hit=hit->valueint;
    Json *ev=get(choice,"server_tool_event");
    const char *type=str(get(ev,"type"));
    if(!strcmp(type,"step_reasoning_done")){
#ifndef TEST
        end_reasoning();
#endif
        r->reason.len=0;if(r->reason.s)*r->reason.s=0;r->reason_shown=0;
    }
    if(!strcmp(type,"call_started")){
        display("\n  •  联网  ");display(str(get(get(get(ev,"call"),"action"),"type")));display("\n");
    }
    if(cJSON_IsArray(get(delta,"server_tool_calls"))){
        drop(r->server);r->server=cJSON_Duplicate(get(delta,"server_tool_calls"),1);
    }
    if(cJSON_IsArray(get(delta,"annotations"))){
        drop(r->citations);r->citations=cJSON_Duplicate(get(delta,"annotations"),1);
    }
    {
        const char *reason=str(get(delta,"reasoning_content"));
#ifndef TEST
        if(*reason){if(!r->reason_shown){display("\n思考\n");r->reason_shown=1;}display_reasoning(reason);}
#endif
        if(!append(&r->reason,reason))return -1;
    }
    const char *s=str(get(delta,"content"));
    if(*s) {
#ifndef TEST
        if(r->reason_shown){end_reasoning();r->reason_shown=0;}
#endif
        if(!append(&r->text,s)) return -1;display(s);
    }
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
#include "skills.h"
#include "image.h"
#include "agent.h"
#ifdef TEST
#include "../tests/runner.h"
#elif defined(CLI)
#include "cli.h"
#else
#include "window.h"
#endif
void start(void) {
    WSADATA wsa;
    InitializeCriticalSection(&socketLock);
    api_configure();
    if(WSAStartup(MAKEWORD(2,2),&wsa)) ExitProcess(10);
    int rc=run();
    terminal_shutdown();
    mcp_shutdown();
    close_job();
    WSACleanup();
    DeleteCriticalSection(&socketLock);
    ExitProcess(rc);
}
