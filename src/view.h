enum { MODE=101, KEY, HOST, NEWCHAT, SAVE, LOAD, LOG, PROMPT, SEND, STOP, STATE, LABEL, LAST };
#define OUTPUT (WM_APP+1)
#define FINISH (WM_APP+2)
#define ASK (WM_APP+3)
static HWND win,ui[LAST];
static HFONT normal,title,small;
static HBRUSH paper,white,blue;
static int busy,frame,bridgeMode;
static const COLORREF ink=RGB(21,46,76),accent=RGB(27,91,207),bg=RGB(236,242,250);
static void label(HDC dc,int x,int y,HFONT font,COLORREF color,const wchar_t *text) {
    SelectObject(dc,font);SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    TextOutW(dc,x,y,text,lstrlenW(text));
}
static void topbar(HDC dc,int width) {
    RECT rect={0,0,width,68};
    HDC mem=CreateCompatibleDC(dc);
    HBITMAP bmp=CreateCompatibleBitmap(dc,width,68),old=SelectObject(mem,bmp);
    FillRect(mem,&rect,white);
    static const int wave[]={0,1,2,3,3,2,1,0,-1,-2,-3,-3,-2,-1};
    int dy=wave[frame%14],y=33+dy;
    SelectObject(mem,GetStockObject(NULL_PEN));
    SelectObject(mem,blue);
    POINT tail[]={{51,y-3},{59,y-15},{62,y-8},{70,y-10},{66,y},{53,y+5}};
    Polygon(mem,tail,6);Ellipse(mem,17,y-13,58,y+15);
    SelectObject(mem,white);
    Ellipse(mem,24,y-4,29,y+1);
    Ellipse(mem,19,y+5,40,y+8);
    SelectObject(mem,blue);
    for(int i=0;i<3;i++){
        int b=(frame+4*i)%14;
        int x=32+wave[(b+i)%14]*2;
        if(b<12) Ellipse(mem,x,y-13-b,x+4,y-9-b);
    }
    label(mem,84,11,title,ink,L"dsh-winxp");
    label(mem,86,41,small,accent,L"DeepSeek Harness  /  社区版");
    label(mem,width-176,25,normal,accent,busy?L"正在处理请求…":bridgeMode?L"Harness  ·  ACP":L"DeepSeek  ·  API");
    BitBlt(dc,0,0,width,68,mem,0,0,SRCCOPY);
    SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);
}
static void place(int id,int x,int y,int w,int h){MoveWindow(ui[id],x,y,w,h,TRUE);}
static void layout(int w,int h) {
    place(MODE,18,86,202,200);
    place(NEWCHAT,w-294,83,92,30);place(SAVE,w-195,83,84,30);place(LOAD,w-104,83,86,30);
    place(LABEL,18,131,94,24);
    place(HOST,112,125,192,30);
    place(KEY,bridgeMode?316:112,125,w-(bridgeMode?334:130),30);
    ShowWindow(ui[HOST],bridgeMode?SW_SHOW:SW_HIDE);
    place(LOG,18,170,w-36,h-330);
    place(PROMPT,18,h-146,w-158,96);
    place(SEND,w-126,h-146,108,50);
    place(STOP,w-126,h-89,108,39);
    place(STATE,19,h-35,w-38,28);
}
static void state(const wchar_t *s){SetWindowTextW(ui[STATE],s);}
static void refresh(void) {
    RECT r;GetClientRect(win,&r);layout(r.right,r.bottom);
    SetWindowTextW(ui[LABEL],bridgeMode?L"主机 / 令牌":L"API Key");
    InvalidateRect(win,NULL,TRUE);
}
static HWND control(int id,LPCWSTR cls,LPCWSTR text,DWORD style) {
    HWND h=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,win,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(h,WM_SETFONT,(WPARAM)(id==STATE?small:normal),0);
    if(!lstrcmpW(cls,L"EDIT")) SendMessageW(h,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELONG(9,9));
    return ui[id]=h;
}
static HFONT font(int size,int weight) {
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,DEFAULT_QUALITY,DEFAULT_PITCH,L"Tahoma");
}
static void setup(void) {
    normal=font(16,FW_NORMAL);title=font(24,FW_BOLD);small=font(14,FW_NORMAL);
    paper=CreateSolidBrush(bg);white=CreateSolidBrush(RGB(255,255,255));blue=CreateSolidBrush(accent);
    HWND mode=control(MODE,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL);
    const wchar_t *modes[]={L"Flash  /  对话",L"Pro  /  对话",L"Flash  /  文件助手",L"Pro  /  文件助手",L"Harness  /  主机连接"};
    for(int i=0;i<5;i++) SendMessageW(mode,CB_ADDSTRING,0,(LPARAM)modes[i]);
    SendMessageW(mode,CB_SETCURSEL,0,0);
    control(NEWCHAT,L"BUTTON",L"新对话",WS_TABSTOP);
    control(SAVE,L"BUTTON",L"保存",WS_TABSTOP);
    control(LOAD,L"BUTTON",L"打开",WS_TABSTOP);
    control(LABEL,L"STATIC",L"API Key",0);
    control(HOST,L"EDIT",L"localhost",WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP);
    control(KEY,L"EDIT",L"",WS_BORDER|ES_PASSWORD|ES_AUTOHSCROLL|WS_TABSTOP);
    SendMessageW(ui[KEY],EM_SETLIMITTEXT,512,0);
    SendMessageW(ui[HOST],EM_SETLIMITTEXT,240,0);
    control(LOG,L"EDIT",L"",ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL|WS_TABSTOP);
    SendMessageW(ui[LOG],EM_SETLIMITTEXT,1500000,0);
    control(PROMPT,L"EDIT",L"",WS_TABSTOP|ES_MULTILINE|ES_WANTRETURN|WS_VSCROLL|ES_AUTOVSCROLL);
    SendMessageW(ui[PROMPT],EM_SETLIMITTEXT,65535,0);
    control(SEND,L"BUTTON",L"发送",WS_TABSTOP|BS_OWNERDRAW);
    control(STOP,L"BUTTON",L"停止",WS_TABSTOP);
    EnableWindow(ui[STOP],FALSE);
    control(STATE,L"STATIC",L"",SS_LEFTNOWORDWRAP);
}
static void append_text(const wchar_t *s) {
    int n=lstrlenW(s);
    wchar_t *text=calloc(n*2+1,sizeof *text);
    if(!text) return;
    int j=0;
    for(int i=0;i<n;i++) {
        if(s[i]=='\n'&&(!i||s[i-1]!='\r')) text[j++]='\r';
        text[j++]=s[i];
    }
    HWND h=ui[LOG];
    if(GetWindowTextLengthW(h)+j>1400000) SetWindowTextW(h,L"[较早的显示内容已折叠]\r\n");
    SendMessageW(h,EM_SETSEL,(WPARAM)-1,-1);
    SendMessageW(h,EM_SETSEL,GetWindowTextLengthW(h),GetWindowTextLengthW(h));
    SendMessageW(h,EM_REPLACESEL,0,(LPARAM)text);
    SendMessageW(h,EM_SCROLLCARET,0,0);
    free(text);
}
static void display(const char *s) {
    wchar_t *w=wide(s);
    if(w) SendMessageW(win,OUTPUT,0,(LPARAM)w);
    free(w);
}
static int confirm(const wchar_t *s){return SendMessageW(win,ASK,0,(LPARAM)s)==IDYES;}
