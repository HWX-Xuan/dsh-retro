/* One persistent cmd.exe session with explicit send/read/stop controls. */
typedef struct {
    int active,exited;
    DWORD pid,code;
    HANDLE process,thread,job,input,output;
    unsigned char raw[65537];
    DWORD rawlen;
} Terminal;
static Terminal terminal;
static void terminal_close_handles(void) {
    if(terminal.input) CloseHandle(terminal.input);
    if(terminal.output) CloseHandle(terminal.output);
    if(terminal.process) CloseHandle(terminal.process);
    if(terminal.thread) CloseHandle(terminal.thread);
    if(terminal.job) CloseHandle(terminal.job);
    memset(&terminal,0,sizeof terminal);
}
static void terminal_shutdown(void) {
    if(terminal.job) TerminateJobObject(terminal.job,1);
    terminal_close_handles();
}
static void terminal_drain(void) {
    if(!terminal.active) return;
    for(int i=0;i<64;i++) {
        DWORD avail=0;
        if(!PeekNamedPipe(terminal.output,NULL,0,NULL,&avail,NULL)||!avail) break;
        unsigned char block[2048];DWORD n=0;
        if(!ReadFile(terminal.output,block,min(avail,sizeof block),&n,NULL)||!n) break;
        if(terminal.rawlen+n>65535) {
            DWORD drop=terminal.rawlen+n-65535;
            if(drop>=terminal.rawlen) terminal.rawlen=0;
            else {memmove(terminal.raw,terminal.raw+drop,terminal.rawlen-drop);terminal.rawlen-=drop;}
        }
        memcpy(terminal.raw+terminal.rawlen,block,n);terminal.rawlen+=n;
    }
    terminal.raw[terminal.rawlen]=0;
    if(WaitForSingleObject(terminal.process,0)==WAIT_OBJECT_0) {
        terminal.exited=1;GetExitCodeProcess(terminal.process,&terminal.code);
    }
}
static char *terminal_start(const wchar_t *dir) {
    if(terminal.active) {
        terminal_drain();
        if(!terminal.exited) return _strdup("A terminal is already running. Use terminal_read or terminal_stop.");
        terminal_close_handles();
    }
    if(cancelled||(permission!=FULL_ACCESS&&!confirm(L"启动一个持久的 cmd.exe 终端？\n\n后续输入的命令会以当前用户权限运行；每条输入仍会确认（完全访问模式除外）。")))
        return _strdup("Denied by user.");
    SECURITY_ATTRIBUTES sa={sizeof sa,NULL,TRUE};
    HANDLE inR=NULL,inW=NULL,outR=NULL,outW=NULL,job=NULL;
    PROCESS_INFORMATION pi={0};
    STARTUPINFOW si={sizeof si};
    wchar_t shell[MAX_PATH],args[64];
    if(!CreatePipe(&inR,&inW,&sa,0)||!SetHandleInformation(inW,HANDLE_FLAG_INHERIT,0)) goto fail;
    if(!CreatePipe(&outR,&outW,&sa,0)||!SetHandleInformation(outR,HANDLE_FLAG_INHERIT,0)) goto fail;
    job=CreateJobObjectW(NULL,NULL);
    if(!job) goto fail;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits);
    if(GetSystemDirectoryW(shell,MAX_PATH)>=MAX_PATH-10) goto fail;
    lstrcatW(shell,L"\\cmd.exe");lstrcpyW(args,L"cmd.exe /Q /K");
    si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    si.hStdInput=inR;si.hStdOutput=outW;si.hStdError=outW;
    if(!CreateProcessW(shell,args,NULL,NULL,TRUE,CREATE_SUSPENDED|CREATE_NO_WINDOW,NULL,dir,&si,&pi)) goto fail;
    if(!AssignProcessToJobObject(job,pi.hProcess)||ResumeThread(pi.hThread)==(DWORD)-1) {
        TerminateProcess(pi.hProcess,1);CloseHandle(pi.hProcess);CloseHandle(pi.hThread);
        pi.hProcess=pi.hThread=NULL;goto fail;
    }
    CloseHandle(inR);CloseHandle(outW);
    memset(&terminal,0,sizeof terminal);
    terminal.active=1;terminal.process=pi.hProcess;terminal.thread=pi.hThread;terminal.job=job;
    terminal.input=inW;terminal.output=outR;terminal.pid=pi.dwProcessId;
    return _strdup("Terminal started.");
fail:
    if(pi.hProcess) CloseHandle(pi.hProcess);
    if(pi.hThread) CloseHandle(pi.hThread);
    if(inR) CloseHandle(inR);
    if(inW) CloseHandle(inW);
    if(outR) CloseHandle(outR);
    if(outW) CloseHandle(outW);
    if(job) CloseHandle(job);
    return _strdup("Could not start a terminal on this OS.");
}
static char *terminal_send(const char *text) {
    if(!terminal.active) return _strdup("No terminal; use terminal_start first.");
    terminal_drain();
    if(terminal.exited) return _strdup("Terminal has exited; start a new one.");
    if(!text||!*text) return _strdup("Provide one line of terminal input.");
    size_t len=strlen(text);
    if(len>2000) return _strdup("Input too long (max 2000 bytes).");
    if(strpbrk(text,"\r\n")) return _strdup("Send one line without CR/LF.");
    wchar_t *q=wide(text),prompt[2400];
    if(!q) return _strdup("Invalid UTF-8 input.");
    wsprintfW(prompt,L"允许向持久终端发送以下输入？\n\n%s\n\n终端以当前用户权限运行，可访问工作区之外的文件及网络。",q);
    free(q);
    if(cancelled||(permission!=FULL_ACCESS&&!confirm(prompt))||cancelled) return _strdup("Denied by user.");
    char line[2100];memcpy(line,text,len);line[len]='\r';line[len+1]='\n';
    DWORD n=0;
    if(!WriteFile(terminal.input,line,(DWORD)len+2,&n,NULL)||n!=(DWORD)len+2) return _strdup("Terminal input pipe closed.");
    return _strdup("Sent.");
}
static char *terminal_read(void) {
    if(!terminal.active) return _strdup("No terminal; use terminal_start first.");
    terminal_drain();Sleep(120);terminal_drain();
    Buffer out={0};
    if(terminal.exited) {char head[80];wsprintfA(head,"Terminal exited with code %lu.\n",terminal.code);append(&out,head);}
    else append(&out,"Terminal running.\n");
    if(terminal.rawlen) {
        terminal.raw[terminal.rawlen]=0;
        char *text=decode_text((char*)terminal.raw,CP_OEMCP);
        append(&out,text);free(text);terminal.rawlen=0;
    } else append(&out,"(no new output)\n");
    return out.s;
}
static char *terminal_stop(void) {
    if(!terminal.active) return _strdup("No terminal.");
    terminal_drain();
    if(terminal.job) TerminateJobObject(terminal.job,1);
    if(terminal.process) WaitForSingleObject(terminal.process,1500);
    terminal_drain();
    Buffer out={0};append(&out,"Terminal stopped.\n");
    if(terminal.rawlen) {
        terminal.raw[terminal.rawlen]=0;
        char *text=decode_text((char*)terminal.raw,CP_OEMCP);
        append(&out,text);free(text);
    }
    terminal_close_handles();
    return out.s;
}
