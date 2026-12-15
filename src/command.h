/* The shell is an explicit permission tier. It is not a filesystem sandbox. */
#include <tlhelp32.h>
static char *system_info(int processes) {
    SYSTEM_INFO cpu;
    OSVERSIONINFOW os={sizeof os};
    MEMORYSTATUSEX mem={sizeof mem};
    SYSTEMTIME now;
    GetLocalTime(&now); GetSystemInfo(&cpu); GetVersionExW(&os);
    GlobalMemoryStatusEx(&mem);
    char head[512]; Buffer out={0};
    wsprintfA(head,"Windows NT %lu.%lu build %lu, %lu logical CPU(s), RAM %lu MiB (%lu MiB available), local time %04d-%02d-%02d %02d:%02d\n",
        os.dwMajorVersion,os.dwMinorVersion,os.dwBuildNumber,cpu.dwNumberOfProcessors,
        (DWORD)(mem.ullTotalPhys>>20),(DWORD)(mem.ullAvailPhys>>20),now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute);
    append(&out,head);
    if(processes) {
        HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        PROCESSENTRY32W p={sizeof p};
        if(snap!=INVALID_HANDLE_VALUE){
            if(Process32FirstW(snap,&p)) do {
                char *s=utf(p.szExeFile);
                wsprintfA(head,"PID %lu  ",p.th32ProcessID);
                append(&out,head); append(&out,s); append(&out,"\n");free(s);
            }while(out.len<16000&&Process32NextW(snap,&p));
            CloseHandle(snap);
        }
    }
    return out.s;
}
static char *decode_text(const char *bytes,UINT fallback) {
    wchar_t *w=wide(bytes);
    char *text=utf(w);free(w);
    if(strcmp(text,bytes)&&fallback!=CP_UTF8){
        int n=MultiByteToWideChar(fallback,0,bytes,-1,NULL,0);
        w=calloc(n+1,sizeof *w);
        MultiByteToWideChar(fallback,0,bytes,-1,w,n);
        free(text);text=utf(w);free(w);
    }
    return text;
}
static void drain(HANDLE pipe,char *bytes,DWORD *used) {
    DWORD avail=0,n;
    for(int i=0;i<64;i++) {
        char block[2048];
        if(!PeekNamedPipe(pipe,NULL,0,NULL,&avail,NULL)||!avail) return;
        if(!ReadFile(pipe,block,min(avail,sizeof block),&n,NULL)||!n) return;
        DWORD take=min(n,32768-*used);
        for(DWORD j=0;j<take;j++) bytes[(*used)++]=block[j]?block[j]:' ';
    }
}
/* A single asynchronous process tree per desktop session. Background thread
   only touches live handles, cancellation and its own bounded output. */
typedef struct {
    HANDLE process,job,pipe,thread;
    volatile LONG stop;
    CRITICAL_SECTION lock;
    char bytes[32769];
    DWORD used,code;
    int timed_out;
} Background;
static Background *background;
static DWORD WINAPI monitor_job(void *ptr){
    Background *b=ptr;DWORD start=GetTickCount();
    for(;;){
        EnterCriticalSection(&b->lock);drain(b->pipe,b->bytes,&b->used);LeaveCriticalSection(&b->lock);
        if(WaitForSingleObject(b->process,25)==WAIT_OBJECT_0)break;
        if(b->stop||(b->timed_out=(GetTickCount()-start>=600000)))break;
    }
    TerminateJobObject(b->job,1);WaitForSingleObject(b->process,1500);
    EnterCriticalSection(&b->lock);drain(b->pipe,b->bytes,&b->used);LeaveCriticalSection(&b->lock);
    GetExitCodeProcess(b->process,&b->code);
    return 0;
}
static void close_job(void){
    Background *b=background;if(!b)return;
    InterlockedExchange(&b->stop,1);WaitForSingleObject(b->thread,INFINITE);
    CloseHandle(b->thread);CloseHandle(b->job);CloseHandle(b->process);CloseHandle(b->pipe);
    DeleteCriticalSection(&b->lock);free(b);background=NULL;
}
static char *job_report(int stop){
    Background *b=background;if(!b)return _strdup("No job.");
    if(stop){InterlockedExchange(&b->stop,1);WaitForSingleObject(b->thread,INFINITE);}
    char status[100]="running\n";
    if(WaitForSingleObject(b->thread,0)==WAIT_OBJECT_0)
        wsprintfA(status,"exit=%lu%s\n",b->code,b->timed_out?" timeout":"");
    EnterCriticalSection(&b->lock);
    char *s=decode_text(b->bytes,CP_OEMCP);
    LeaveCriticalSection(&b->lock);
    Buffer out={0};append(&out,status);append(&out,s);free(s);return out.s;
}
static char *launch_command(const wchar_t *dir,const char *line,int async) {
    if(async&&background){
        if(WaitForSingleObject(background->thread,0)!=WAIT_OBJECT_0)return _strdup("A background job is already running.");
        close_job();
    }
    if(!*line||strlen(line)>550||strpbrk(line,"\r\n")) return _strdup("Provide one command, up to 550 bytes.");
    wchar_t *cmd=wide(line),shell[MAX_PATH],args[900],question[1600];
    for(wchar_t *q=cmd;*q;q++) {
        if(*q<32||(*q>=0x202a&&*q<=0x202e)||(*q>=0x2066&&*q<=0x2069)){
            free(cmd);return _strdup("Unsupported control characters.");
        }
    }
    wsprintfW(question,L"允许在本机运行以下命令？\n\n目录  %s\n\n%s\n\n命令使用当前用户权限，可访问工作区之外的文件及网络。输出会返回模型。%s",dir,cmd,async?L"后台运行，最多 10 分钟。":L"最多运行 120 秒。");
    if(cancelled||(permission!=FULL_ACCESS&&!confirm(question))||cancelled) {free(cmd);return _strdup("Denied by user.");}
    if(GetSystemDirectoryW(shell,MAX_PATH)>=MAX_PATH-10){free(cmd);return _strdup("System directory unavailable.");}
    lstrcatW(shell,L"\\cmd.exe");
    wsprintfW(args,L"cmd.exe /d /s /c \"%s\"",cmd);free(cmd);
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,TRUE};
    HANDLE rd=NULL,wr=NULL,job=NULL,input=INVALID_HANDLE_VALUE;
    PROCESS_INFORMATION pi={0};
    STARTUPINFOW si={sizeof si};
    char *answer=NULL;
    if(!CreatePipe(&rd,&wr,&sa,0)||!SetHandleInformation(rd,HANDLE_FLAG_INHERIT,0)) goto end;
    input=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,NULL);
    job=CreateJobObjectW(NULL,NULL);
    if(!job||input==INVALID_HANDLE_VALUE) goto end;
    si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=input;si.hStdError=si.hStdOutput=wr;
    if(!CreateProcessW(shell,args,NULL,NULL,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,NULL,dir,&si,&pi)) goto end;
    CloseHandle(wr);wr=NULL;
    if(!AssignProcessToJobObject(job,pi.hProcess)||ResumeThread(pi.hThread)==(DWORD)-1) {
        TerminateProcess(pi.hProcess,1);goto end;
    }
    if(async){
        Background *b=calloc(1,sizeof *b);
        if(b){
            InitializeCriticalSection(&b->lock);
            b->job=job;b->pipe=rd;b->process=pi.hProcess;
            b->thread=CreateThread(NULL,0,monitor_job,b,0,NULL);
            if(b->thread){
                background=b;job=rd=pi.hProcess=NULL;
                answer=_strdup("Started. Use job_output or job_stop.");goto end;
            }
            DeleteCriticalSection(&b->lock);free(b);
        }
        TerminateJobObject(job,1);goto end;
    }
    DWORD start=GetTickCount(),used=0,code=0;
    char *bytes=calloc(32769,1);
    int timedOut=0;
    for(;;){
        drain(rd,bytes,&used);
        if(WaitForSingleObject(pi.hProcess,15)==WAIT_OBJECT_0) break;
        if(cancelled||(timedOut=(GetTickCount()-start>=120000))) break;
    }
    TerminateJobObject(job,1);
    WaitForSingleObject(pi.hProcess,1500);
    drain(rd,bytes,&used);
    GetExitCodeProcess(pi.hProcess,&code);
    char *text=decode_text(bytes,CP_OEMCP),status[100];
    wsprintfA(status,"exit=%lu%s%s\n",code,cancelled?" cancelled":timedOut?" timeout":"",used==32768?" truncated":"");
    Buffer b={0};append(&b,status);append(&b,text);answer=b.s;
    free(bytes);free(text);
end:
    if(pi.hProcess) CloseHandle(pi.hProcess);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(job) CloseHandle(job);
    if(rd) CloseHandle(rd);
    if(wr) CloseHandle(wr);
    if(input!=INVALID_HANDLE_VALUE) CloseHandle(input);
    return answer?answer:_strdup("Could not start a managed command on this OS.");
}
