#include "view.h"
#ifdef CAPTURE
#include "../tests/render.h"
#endif
#include <wincrypt.h>
static int selection(void){return (int)SendMessageW(ui[MODE],CB_GETCURSEL,0,0);}
static void secret(void) {
    wchar_t key[514]={0};
    if(!bridgeMode&&GetEnvironmentVariableW(L"DEEPSEEK_API_KEY",key,514)>512) key[0]=0;
    SetWindowTextW(ui[KEY],key);
    SecureZeroMemory(key,sizeof key);
}
static void newchat(void) {
    drop(task.history);task.history=cJSON_CreateArray();
    task.session[0]=0;
    SetWindowTextW(ui[LOG],L"");
    SetWindowTextW(ui[PROMPT],L"");
    if(bridgeMode) {
        append_text(L"\n  Harness 主机模式\n\n  输入主机名和配对令牌，将 bridge.der 放在程序旁。\n  工具和插件由主机运行，使用主机的工作区。\n");
        state(L"仅连接可信主机。切换模式会重置会话。");
    } else {
        append_text(L"\n  你好，想一起做点什么？\n\n  输入 DeepSeek API Key 后就可以开始对话。\n  选择文件助手，可按次授权访问 workspace 下的文本文件。\n");
        state(L"Ctrl + Enter 发送    ·    /skills 查看技能    ·    密钥不会写入会话文件");
    }
    SetFocus(ui[PROMPT]);
}
static int may_reset(void) {
    if(!task.history->child&&!task.session[0]&&!GetWindowTextLengthW(ui[PROMPT])) return 1;
    return MessageBoxW(win,L"要离开当前会话吗？未保存的本地内容会丢失。",L"dsh-winxp",MB_YESNO|MB_DEFBUTTON2)==IDYES;
}
static void history_file(int save) {
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW of={0};
    of.lStructSize=sizeof of;of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=MAX_PATH;
    of.lpstrFilter=L"DSH XP (*.json)\0*.json\0";of.lpstrDefExt=L"json";
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(save) {
        if(!GetSaveFileNameW(&of)) return;
        Json *pairs=cJSON_CreateArray(),*m;
        cJSON_ArrayForEach(m,task.history) {
            if(strcmp(str(get(m,"role")),"tool")&&!get(m,"tool_calls"))
                message(pairs,str(get(m,"role")),str(get(m,"content")));
        }
        char *s=cJSON_PrintUnformatted(pairs);
        state(s&&savefile(path,s,CREATE_ALWAYS)?L"已保存问答文本，未保存工具记录和密钥。":L"保存失败。");
        drop(pairs);free(s);
    } else {
        if(!may_reset()||!GetOpenFileNameW(&of)) return;
        char *s=readfile(path,1048576,NULL);
        Json *a=s?cJSON_ParseWithOpts(s,NULL,1):NULL,*m;
        free(s);
        int ok=cJSON_IsArray(a),i=0;
        cJSON_ArrayForEach(m,a) {
            if(strcmp(str(get(m,"role")),i%2?"assistant":"user")||!cJSON_IsString(get(m,"content"))) ok=0;
            i++;
        }
        if(ok&&i%2==0) {
            newchat();SetWindowTextW(ui[LOG],L"");
            cJSON_ArrayForEach(m,a) {
                const char *role=str(get(m,"role")),*text=str(get(m,"content"));
                message(task.history,role,text);
                display(!strcmp(role,"user")?"\n你\n":"\nDeepSeek\n");display(text);display("\n");
            }
            state(L"已恢复对话。发送下一条消息时，历史问答会随请求提交。");
        } else state(L"会话格式无效或超过 1 MiB。");
        drop(a);
    }
}
static void toggle(int on) {
    busy=on;
    for(int i=MODE;i<=SEND;i++) if(i!=LOG&&i!=LABEL)
        EnableWindow(ui[i],!on&&(!bridgeMode||(i!=SAVE&&i!=LOAD)));
    EnableWindow(ui[STOP],on);
    if(!on) SetFocus(ui[PROMPT]);
}
static DWORD WINAPI worker(void *unused) {
    (void)unused;
    int status=turn(&task);
    SecureZeroMemory(task.key,sizeof task.key);
    free(task.prompt);task.prompt=NULL;
    PostMessageW(win,FINISH,status,0);
    return 0;
}
static int random_id(char *s) {
    HCRYPTPROV prov;
    BYTE bytes[16];
    if(!CryptAcquireContextW(&prov,NULL,NULL,PROV_RSA_FULL,CRYPT_VERIFYCONTEXT|CRYPT_SILENT)) return 0;
    int ok=CryptGenRandom(prov,sizeof bytes,bytes);
    CryptReleaseContext(prov,0);
    if(ok) for(int i=0;i<16;i++) wsprintfA(s+2*i,"%02x",(unsigned)bytes[i]);
    return ok;
}
static void submit(void) {
    if(busy) return;
    if(!GetWindowTextLengthW(ui[KEY])) {
        wchar_t text[10];
        GetWindowTextW(ui[PROMPT],text,10);
        if(!bridgeMode&&!lstrcmpW(text,L"/skills")) {skills_list();return;}
        state(bridgeMode?L"请输入配对令牌。":L"请输入 API Key。");SetFocus(ui[KEY]);return;
    }
    int n=GetWindowTextLengthW(ui[PROMPT]);
    if(!n) return;
    if(bridgeMode&&!task.session[0]&&!random_id(task.session)) {state(L"系统随机数不可用。");return;}
    wchar_t *prompt=calloc(n+1,sizeof *prompt);
    GetWindowTextW(ui[PROMPT],prompt,n+1);
    task.prompt=utf(prompt);free(prompt);
    if(!bridgeMode&&!expand_skill(&task.prompt)) {
        free(task.prompt);task.prompt=NULL;return;
    }
    task.bridge=bridgeMode;task.tools=selection()>=2&&!bridgeMode;task.pro=selection()%2;
    GetWindowTextA(ui[KEY],task.key,sizeof task.key);
    GetWindowTextA(ui[HOST],task.host,sizeof task.host);
    cancelled=0;
    display("\n你\n");display(task.prompt);display(bridgeMode?"\n\nHarness\n":"\n\nDeepSeek\n");
    toggle(1);state(L"等待回复…    Esc 停止");
    HANDLE thread=CreateThread(NULL,0,worker,NULL,0,NULL);
    if(thread) CloseHandle(thread);
    else {free(task.prompt);SecureZeroMemory(task.key,sizeof task.key);toggle(0);state(L"无法创建工作线程。");}
}
static void finish(int code) {
    toggle(0);
    if(code==200) {
        SetWindowTextW(ui[PROMPT],L"");append_text(L"\n");
        state(L"已完成    ·    Ctrl + Enter 发送下一条消息");return;
    }
    const wchar_t *reason=code==-1?L"已停止":code==-2?L"未找到有效的 bridge.der":
        code==-3?L"主机名解析失败":code==-4?L"连接失败，请检查网络和主机":
        code==-5?L"会话过长，请新建对话":code==-6?L"工具调用异常或已达到轮次上限":
        code==-1054?L"证书日期无效，请检查系统时间":code==-1056?L"证书主机名不匹配":
        code==-1062?L"证书链不受信任":code==-1031?L"连接中断或等待超时":
        code<=-1000?L"TLS 握手或传输失败":code==401?L"密钥或令牌无效":code==402?L"余额不足":
        code==429?L"请求过于频繁":code==409?L"主机忙，请稍后再试":L"请求失败或回复不完整";
    wchar_t msg[200];wsprintfW(msg,L"\n[%s  /  %d]\n",reason,code);append_text(msg);
    state(L"已保留输入内容。重试前请确认工具是否已执行。");
}
static LRESULT CALLBACK wndproc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
#ifdef CAPTURE
    case WM_APP+12:render_client(h,(int)wp);return 0;
#endif
    case WM_CREATE: win=h;setup();secret();newchat();SetTimer(h,1,140,NULL);return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){620,500};return 0;
    case WM_SIZE: if(ui[STATE]&&wp!=SIZE_MINIMIZED) layout(LOWORD(lp),HIWORD(lp));return 0;
    case WM_TIMER:{
        RECT r={0,0,78,68};frame=(frame+1)%14;InvalidateRect(h,&r,FALSE);return 0;
    }
    case WM_PRINTCLIENT:{
        RECT r;GetClientRect(h,&r);FillRect((HDC)wp,&r,paper);
        topbar((HDC)wp,r.right);return 0;
    }
    case WM_PAINT:{
        PAINTSTRUCT ps;RECT r;HDC dc=BeginPaint(h,&ps);GetClientRect(h,&r);
        if(ps.rcPaint.bottom>68){RECT b=r;b.top=68;FillRect(dc,&b,paper);}
        if(ps.rcPaint.top<68) topbar(dc,r.right);
        EndPaint(h,&ps);return 0;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC:{
        int plain=(HWND)lp==ui[STATE]||(HWND)lp==ui[LABEL];
        HDC dc=(HDC)wp;SetTextColor(dc,ink);SetBkColor(dc,plain?bg:RGB(255,255,255));
        return (LRESULT)(plain?paper:white);
    }
    case WM_DRAWITEM:{
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT*)lp;
        if(d->CtlID!=SEND) break;
        FillRect(d->hDC,&d->rcItem,busy?paper:blue);
        SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,busy?ink:RGB(255,255,255));
        DrawTextW(d->hDC,busy?L"处理中":L"发送",-1,&d->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        if(d->itemState&ODS_FOCUS) DrawFocusRect(d->hDC,&d->rcItem);
        return TRUE;
    }
    case WM_COMMAND:{
        static int prev;
        int id=LOWORD(wp);
        if(id==STOP&&busy) {stop_request();state(L"正在停止…");return 0;}
        if(busy) return 0;
        if(id==MODE&&HIWORD(wp)==CBN_SELCHANGE){
            int mode=selection();
            if((mode==4)!=bridgeMode) {
                if(!may_reset()){SendMessageW(ui[MODE],CB_SETCURSEL,prev,0);return 0;}
                bridgeMode=mode==4;secret();refresh();newchat();toggle(0);
            } else state(mode>=2?L"文件助手将在每次操作前询问。":L"对话模式不会调用本地工具。");
            prev=mode;
        }
        if(id==NEWCHAT&&may_reset()) newchat();
        if((id==SAVE||id==LOAD)&&!bridgeMode) history_file(id==SAVE);
        if(id==SEND) submit();
        return 0;
    }
    case OUTPUT:append_text((const wchar_t*)lp);return 0;
    case ASK:return MessageBoxW(h,(const wchar_t*)lp,L"dsh-winxp  /  确认操作",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
    case FINISH:finish((int)wp);return 0;
    case WM_CLOSE:if(busy){stop_request();state(L"正在停止，请稍后关闭。");return 0;}DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
static int run(void) {
    wchar_t path[MAX_PATH]={0};
    if(GetModuleFileNameW(NULL,path,MAX_PATH)>=MAX_PATH) return 2;
    wchar_t *slash=wcsrchr(path,L'\\');
    if(!slash) return 2;
    *slash=0;
    if(!SetCurrentDirectoryW(path)) return 2;
    WNDCLASSW wc={0};
    wc.style=CS_HREDRAW|CS_VREDRAW;wc.lpfnWndProc=wndproc;wc.hInstance=GetModuleHandleW(NULL);
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.hIcon=LoadIconW(NULL,IDI_APPLICATION);wc.lpszClassName=L"DshWinXP";
    if(!RegisterClassW(&wc)) return 3;
    int width=GetSystemMetrics(SM_CXSCREEN),height=GetSystemMetrics(SM_CYSCREEN);
    HWND h=CreateWindowW(wc.lpszClassName,L"dsh-winxp  /  0.1.0-preview",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,min(830,width-12),min(720,height-46),NULL,NULL,wc.hInstance,NULL);
    if(!h) return 4;
    STARTUPINFOW si={0};
    si.cb=sizeof si;
    GetStartupInfoW(&si);
    refresh();ShowWindow(h,(si.dwFlags&STARTF_USESHOWWINDOW)?si.wShowWindow:SW_SHOW);
    UpdateWindow(h);SetFocus(ui[PROMPT]);
    MSG m;
    while(GetMessageW(&m,NULL,0,0)>0) {
        if(m.message==WM_KEYDOWN&&m.wParam==VK_RETURN&&(GetKeyState(VK_CONTROL)&0x8000)) {submit();continue;}
        if(m.message==WM_KEYDOWN&&m.wParam==VK_ESCAPE&&busy) {stop_request();continue;}
        if(m.message==WM_KEYDOWN&&m.wParam==VK_TAB&&IsDialogMessageW(h,&m)) continue;
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    drop(task.history);
    DeleteObject(normal);DeleteObject(title);DeleteObject(small);
    DeleteObject(paper);DeleteObject(blue);DeleteObject(white);
    return 0;
}
