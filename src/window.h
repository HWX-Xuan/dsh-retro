#include "view.h"
#ifdef CAPTURE
#include "../tests/render.h"
#endif
#include <wincrypt.h>
static void secret(void) {
    static wchar_t initial[514];
    static int loaded;
    if(!loaded){
        if(GetEnvironmentVariableW(L"DEEPSEEK_API_KEY",initial,514)>512)initial[0]=0;
        SetEnvironmentVariableW(L"DEEPSEEK_API_KEY",NULL);
        loaded=1;
    }
    SetWindowTextW(ui[KEY],bridgeMode?L"":initial);
}
static void newchat(void) {
    drop(task.history);task.history=cJSON_CreateArray();
    task.session[0]=0;
    SetWindowTextW(ui[LOG],L"");
    SetWindowTextW(ui[PROMPT],L"");
    page=0;steps=0;current_file[0]=0;
    free(timeline.s);timeline=(Buffer){0};
    free(live_trace);live_trace=NULL;
    if(bridgeMode){
        append_text(L"\n  Harness 主机模式\n\n  输入主机名和配对令牌，将 bridge.der 放在程序旁。\n  工具和插件由主机运行。\n");
        state(L"请连接受信任的主机。");
    }else state(remember?L"Ctrl + Enter 发送    ·    问答将加密保存在本机，可在“更多”关闭":L"Ctrl + Enter 发送    ·    /help 查看帮助");
    refresh();
    SetFocus(ui[PROMPT]);
}
static int may_reset(void) {
    if(!task.history->child&&!task.session[0]&&!GetWindowTextLengthW(ui[PROMPT])) return 1;
    return MessageBoxW(win,L"要离开当前会话吗？未保存的本地内容会丢失。",L"dsh-winxp",MB_YESNO|MB_DEFBUTTON2)==IDYES;
}
#include "actions.h"
static void history_file(int save) {
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW of={0};
    of.lStructSize=sizeof of;of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=MAX_PATH;
    of.lpstrFilter=save?L"JSON (*.json)\0*.json\0":L"DSH XP (*.json, *.dsh)\0*.json;*.dsh\0";of.lpstrDefExt=L"json";
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(save) {
        if(!GetSaveFileNameW(&of)) return;
        Json *pairs=pairs_only(task.history);
        char *s=cJSON_PrintUnformatted(pairs);
        state(s&&savefile(path,s,CREATE_ALWAYS)?L"已保存问答文本，未保存工具记录和密钥。":L"保存失败。");
        drop(pairs);free(s);
    } else {
        if(!may_reset()||!GetOpenFileNameW(&of)) return;
        const wchar_t *ext=wcsrchr(path,'.');
        if(ext&&!lstrcmpiW(ext,L".dsh")){
            Json *saved=recall_file(path);
            if(saved)restore(saved);else state(L"无法解密。请使用保存会话的 Windows 账户。");
            drop(saved);return;
        }
        char *s=readfile(path,1048576,NULL);
        Json *a=s?cJSON_ParseWithOpts(s,NULL,1):NULL;
        free(s);
        if(valid_history(a)) restore(a);
        else state(L"会话无效或超过 1 MiB。");
        drop(a);
    }
}
static void toggle(int on) {
    busy=on;
    for(int i=MODE;i<LAST;i++)if(ui[i]&&i!=LOG&&i!=OTHER&&i!=STATE&&i!=LABEL&&i!=CHAT&&i!=TRACE)
        EnableWindow(ui[i],!on&&(!bridgeMode||(i!=SAVE&&i!=LOAD&&i!=FOLDER&&i!=SKILLS)));
    visible(SEND,!on);visible(STOP,on);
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
    if(!bridgeMode&&offline_command())return;
    show_page(0);
    if(!GetWindowTextLengthW(ui[KEY])) {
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
    free(live_trace);live_trace=NULL;
    toggle(1);state(L"等待回复…    Esc 停止");
    HANDLE thread=CreateThread(NULL,0,worker,NULL,0,NULL);
    if(thread) CloseHandle(thread);
    else {free(task.prompt);SecureZeroMemory(task.key,sizeof task.key);toggle(0);state(L"无法创建工作线程。");}
}
static void finish(int code) {
    toggle(0);
    if(code==200) {
        SetWindowTextW(ui[PROMPT],L"");append_text(L"\n");
        if(!bridgeMode&&remember){
            if(persist_chat()){recent_files();state(L"已完成    ·    问答已加密保存");}
            else state(L"已完成，保存失败，请手动导出。");
        }else state(L"已完成    ·    Ctrl + Enter 发送下一条消息");
        refresh();return;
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
        RECT r={0,0,57,55};frame=(frame+1)%10;InvalidateRect(h,&r,FALSE);return 0;
    }
    case WM_PRINTCLIENT:{RECT r;GetClientRect(h,&r);canvas((HDC)wp,r);return 0;}
    case WM_PAINT:{
        PAINTSTRUCT ps;RECT r;HDC dc=BeginPaint(h,&ps);GetClientRect(h,&r);
        int w=ps.rcPaint.right,hgt=ps.rcPaint.bottom;
        if(w&&hgt){
            HDC mem=CreateCompatibleDC(dc);HBITMAP bmp=CreateCompatibleBitmap(dc,w,hgt),old=SelectObject(mem,bmp);
            canvas(mem,r);BitBlt(dc,0,0,w,hgt,mem,0,0,SRCCOPY);
            SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);
        }
        EndPaint(h,&ps);return 0;
    }
    case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
        HWND ctl=(HWND)lp;int plain=ctl==ui[STATE]||ctl==ui[LABEL]||ctl==ui[LOG]||ctl==ui[OTHER];
        HDC dc=(HDC)wp;SetTextColor(dc,ctl==ui[STATE]||ctl==ui[LABEL]?hint:ink);SetBkColor(dc,plain?bg:panel);
        return (LRESULT)(plain?paper:card);
    }
    case WM_DRAWITEM:paint_button((DRAWITEMSTRUCT*)lp);return TRUE;
    case WM_COMMAND:{
        static int prev=2;
        int id=LOWORD(wp);
        if(id==STOP&&busy) {stop_request();state(L"正在停止…");return 0;}
        if(busy&&id!=CHAT&&id!=TRACE) return 0;
        if(action(id))return 0;
        if(id==MODE&&HIWORD(wp)==CBN_SELCHANGE){
            int mode=selection();
            if((mode==4)!=bridgeMode) {
                if(!may_reset()){SendMessageW(ui[MODE],CB_SETCURSEL,prev,0);return 0;}
                bridgeMode=mode==4;secret();refresh();newchat();toggle(0);
            } else state(mode>=2?L"每轮首次读取时确认范围，写入和命令逐次确认。":L"对话模式不会调用本地工具。");
            prev=mode;refresh();
        }
        if(id==NEWCHAT&&may_reset()) newchat();
        if((id==SAVE||id==LOAD)&&!bridgeMode) history_file(id==SAVE);
        if(id==SEND) submit();
        return 0;
    }
    case PROGRESS:{
        free(live_trace);live_trace=(wchar_t*)lp;
        if(page==1)show_page(1);
        wchar_t info[90];wsprintfW(info,L"已调用 %d 次工具    ·    在轨迹页查看进度    ·    Esc 停止",(int)wp);
        state(info);return 0;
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
    CoInitialize(NULL);
    WNDCLASSW wc={0};
    wc.style=CS_HREDRAW|CS_VREDRAW;wc.lpfnWndProc=wndproc;wc.hInstance=GetModuleHandleW(NULL);
    wc.hCursor=LoadCursorW(NULL,IDC_ARROW);wc.hIcon=LoadIconW(NULL,IDI_APPLICATION);wc.lpszClassName=L"DshWinXP";
    if(!RegisterClassW(&wc)) return 3;
    int width=GetSystemMetrics(SM_CXSCREEN),height=GetSystemMetrics(SM_CYSCREEN);
    HWND h=CreateWindowW(wc.lpszClassName,L"dsh-winxp  /  0.2.0-preview",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,min(1080,width-8),min(750,height-44),NULL,NULL,wc.hInstance,NULL);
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
    DeleteObject(paper);DeleteObject(blue);DeleteObject(rail);DeleteObject(bold);DeleteObject(card);CoUninitialize();
    return 0;
}
