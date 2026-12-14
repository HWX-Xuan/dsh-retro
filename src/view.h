#include <richedit.h>
#include "sessions.h"
enum { MODE=101, KEY, HOST, NEWCHAT, SAVE, LOAD, LOG, PROMPT, SEND, STOP, STATE, LABEL,
    MODELBTN, ACCESS, FOLDER, SKILLS, MORE, CHAT, TRACE, CONTEXT_TAB, INFO, OTHER, ADDTEXT, RECENT, LAST=RECENT+SAVED };
#define OUTPUT (WM_APP+1)
#define FINISH (WM_APP+2)
#define ASK (WM_APP+3)
#define PROGRESS (WM_APP+4)
static wchar_t *live_trace;
static HWND win,ui[LAST];
static HFONT normal,title,small,bold;
static HBRUSH paper,rail,card,blue;
static int busy,frame,bridgeMode,page,rich;
static const COLORREF ink=RGB(237,238,242),accent=RGB(139,182,255),bg=RGB(21,21,24),
    side=RGB(29,29,32),panel=RGB(43,44,49),hint=RGB(168,171,180);
static int selection(void){return (int)SendMessageW(ui[MODE],CB_GETCURSEL,0,0);}
static void trace_update(void) {
    wchar_t *text=wide(timeline.s?timeline.s:"");
    SendMessageW(win,PROGRESS,steps,(LPARAM)text);
}
static int sidebar(int w){return w<735?150:w<950?183:219;}
static void label(HDC dc,int x,int y,HFONT font,COLORREF color,const wchar_t *text) {
    SelectObject(dc,font);SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    TextOutW(dc,x,y,text,lstrlenW(text));
}
static void pill(HDC dc,int l,int t,int r,int b,int radius,HBRUSH brush){
    SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,brush);
    RoundRect(dc,l,t,r+1,b+1,radius,radius);
}
static void canvas(HDC dc,RECT r) {
    int w=r.right,h=r.bottom,s=sidebar(w),x=s+22;
    FillRect(dc,&r,paper);r.right=s;FillRect(dc,&r,rail);
    static const int wave[]={0,1,2,2,1,0,-1,-2,-2,-1};
    int y=30+wave[frame%10];
    SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,blue);
    POINT fin[]={{39,y},{43,y-11},{47,y-6},{53,y-8},{49,y+2},{39,y+6}};
    Polygon(dc,fin,6);Ellipse(dc,14,y-10,44,y+11);
    SelectObject(dc,rail);Ellipse(dc,20,y-3,24,y+1);Ellipse(dc,16,y+4,31,y+6);
    label(dc,60,17,bold,ink,L"dsh-winxp");
    label(dc,16,210,small,hint,L"最近会话");
    label(dc,16,h-35,small,accent,bridgeMode?L"ACP   /   主机":L"本机   /   Win32");
    label(dc,x,17,bold,ink,bridgeMode?L"Harness 主机":selection()<2?L"DeepSeek 对话":L"本地智能体");
    if(w>=760)label(dc,x+135,21,small,hint,bridgeMode?L"ACP":selection()<2?L"CHAT":L"AGENT");
    RECT rule={s,90,w,91};FillRect(dc,&rule,card);
    int start=bridgeMode?x+171:x+72;
    pill(dc,start,99,w-22,130,12,card);
    if(bridgeMode)pill(dc,x,99,x+155,130,12,card);
    pill(dc,x-2,h-174,w-20,h-40,28,card);
    if(page==0&&!GetWindowTextLengthW(ui[LOG])&&h>490) {
        const wchar_t *g=bridgeMode?L"连接 Harness 主机":L"探索未至之境";
        SIZE z;SelectObject(dc,title);GetTextExtentPoint32W(dc,g,lstrlenW(g),&z);
        int center=(s+w)/2,mid=(h-40)/2;
        label(dc,center-z.cx/2,mid-23,title,ink,g);
        const wchar_t *note=bridgeMode?L"配对后使用主机工作区":L"输入任务，或用 /help 查看本机指令";
        SelectObject(dc,normal);GetTextExtentPoint32W(dc,note,lstrlenW(note),&z);
        label(dc,center-z.cx/2,mid+22,normal,hint,note);
    }
}
static void paint_button(DRAWITEMSTRUCT *d) {
    int id=d->CtlID;RECT r=d->rcItem;HDC dc=d->hDC;
    int sidebarButton=id==NEWCHAT||id==FOLDER||id==SKILLS||id==MORE||id>=RECENT;
    int composer=id==ACCESS||id==MODELBTN||id==ADDTEXT||id==SEND||id==STOP;
    int tab=id>=CHAT&&id<=CONTEXT_TAB;
    int selected=tab&&id-CHAT==page;
    int active=id>=RECENT&&*current_file&&!lstrcmpW(current_file,recent[id-RECENT].path);
    FillRect(dc,&r,sidebarButton?rail:composer?card:paper);
    if(id==NEWCHAT||active||id==SEND||id==STOP||(d->itemState&ODS_SELECTED))
        pill(dc,0,0,r.right-1,r.bottom-1,id==SEND||id==STOP?36:12,id==SEND?blue:card);
    wchar_t text[160];GetWindowTextW(d->hwndItem,text,160);
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,(id==NEWCHAT||id==SEND)?bold:(id>=RECENT||id==MODELBTN||id==ACCESS)?small:normal);
    SetTextColor(dc,id==SEND?bg:(d->itemState&ODS_DISABLED)?hint:selected||id==STOP?accent:tab?hint:ink);
    if(selected){RECT u={10,r.bottom-3,r.right-10,r.bottom};FillRect(dc,&u,blue);}
    int left=sidebarButton&&id!=NEWCHAT;
    if(left)r.left+=9;
    DrawTextW(dc,text,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|(left?DT_LEFT:DT_CENTER));
    if(d->itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);}
}
static void place(int id,int x,int y,int w,int h){MoveWindow(ui[id],x,y,w,h,TRUE);}
static void visible(int id,int show){ShowWindow(ui[id],show?SW_SHOWNA:SW_HIDE);}
static void layout(int w,int h) {
    int s=sidebar(w),x=s+22;
    place(NEWCHAT,12,62,s-24,38);place(FOLDER,10,108,s-20,32);
    place(SKILLS,10,141,s-20,32);place(MORE,10,174,s-20,32);
    for(int i=0;i<SAVED;i++){
        place(RECENT+i,10,235+i*34,s-20,32);
        visible(RECENT+i,*recent[i].path&&235+i*34<h-75&&!bridgeMode);
    }
    place(SAVE,w-150,13,60,30);place(LOAD,w-84,13,60,30);
    for(int i=0;i<3;i++)place(CHAT+i,x+i*74,51,70,39);
    place(LABEL,x,106,68,22);visible(LABEL,!bridgeMode);
    place(HOST,x+8,105,137,22);visible(HOST,bridgeMode);
    int start=bridgeMode?x+171:x+72;
    place(KEY,start+8,105,w-start-39,22);
    place(LOG,x,142,w-x-22,h-329);
    place(OTHER,x,142,w-x-22,h-329);
    visible(LOG,!page&&GetWindowTextLengthW(ui[LOG]));visible(OTHER,page!=0);
    place(PROMPT,x+10,h-161,w-x-42,71);
    place(ADDTEXT,x+7,h-82,36,34);
    place(ACCESS,x+45,h-82,126,34);
    place(MODELBTN,w-236,h-82,156,34);
    place(SEND,w-69,h-84,36,36);place(STOP,w-69,h-84,36,36);
    visible(SEND,!busy);visible(STOP,busy);
    place(STATE,x+2,h-30,w-x-18,24);
}
static void state(const wchar_t *s){SetWindowTextW(ui[STATE],s);}
static void refresh(void) {
    RECT r;GetClientRect(win,&r);
    const wchar_t *modes[]={L"Flash · 对话   ∨",L"Pro · 对话   ∨",L"Flash · 智能体   ∨",L"Pro · 智能体   ∨",L"Harness · 主机   ∨"};
    SetWindowTextW(ui[MODELBTN],modes[max(0,selection())]);
    SetWindowTextW(ui[ACCESS],bridgeMode?L"主机策略":selection()<2?L"不使用工具":permission==READ_ONLY?L"只读   ∨":permission==EDIT_FILES?L"工作区修改   ∨":L"允许命令   ∨");
    const wchar_t *name=wcsrchr(root,'\\');
    wchar_t caption[256];wsprintfW(caption,L"□  %.190s",bridgeMode?L"主机工作区":name?name+1:L"默认工作区");
    SetWindowTextW(ui[FOLDER],caption);
    for(int i=0;i<SAVED;i++)SetWindowTextW(ui[RECENT+i],recent[i].title);
    layout(r.right,r.bottom);InvalidateRect(win,NULL,TRUE);
}
static HWND control(int id,LPCWSTR cls,LPCWSTR text,DWORD style) {
    HWND h=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,win,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(h,WM_SETFONT,(WPARAM)(id==STATE?small:normal),0);
    if(!lstrcmpW(cls,L"EDIT")) SendMessageW(h,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELONG(4,4));
    return ui[id]=h;
}
static void button(int id,const wchar_t *name){control(id,L"BUTTON",name,WS_TABSTOP|BS_OWNERDRAW);}
static HFONT font(int size,int weight) {
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,DEFAULT_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei");
}
static void setup(void) {
    normal=font(16,FW_NORMAL);title=font(28,FW_BOLD);small=font(14,FW_NORMAL);bold=font(17,FW_BOLD);
    paper=CreateSolidBrush(bg);rail=CreateSolidBrush(side);card=CreateSolidBrush(panel);blue=CreateSolidBrush(accent);
    HWND mode=control(MODE,L"COMBOBOX",L"",CBS_DROPDOWNLIST);
    const wchar_t *modes[]={L"Flash   /   对话",L"Pro   /   对话",L"Flash   /   本地智能体",L"Pro   /   本地智能体",L"Harness   /   主机连接"};
    for(int i=0;i<5;i++) SendMessageW(mode,CB_ADDSTRING,0,(LPARAM)modes[i]);
    SendMessageW(mode,CB_SETCURSEL,2,0);visible(MODE,0);
    button(NEWCHAT,L"＋  新会话");button(SAVE,L"导出");button(LOAD,L"打开");
    button(FOLDER,L"工作区");button(SKILLS,L"◇  技能");button(MORE,L"···  更多");
    button(CHAT,L"对话");button(TRACE,L"轨迹");button(CONTEXT_TAB,L"上下文");
    button(ACCESS,L"权限");button(MODELBTN,L"模型");button(ADDTEXT,L"＋");
    for(int i=0;i<SAVED;i++)button(RECENT+i,L"");
    control(LABEL,L"STATIC",L"API Key",0);
    control(HOST,L"EDIT",L"localhost",ES_AUTOHSCROLL|WS_TABSTOP);
    control(KEY,L"EDIT",L"",ES_PASSWORD|ES_AUTOHSCROLL|WS_TABSTOP);
    SendMessageW(ui[KEY],EM_SETLIMITTEXT,512,0);
    SendMessageW(ui[HOST],EM_SETLIMITTEXT,240,0);
    DWORD style=ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL|WS_TABSTOP;
    wchar_t dll[MAX_PATH];GetSystemDirectoryW(dll,MAX_PATH);lstrcatW(dll,L"\\riched20.dll");
    if(LoadLibraryW(dll)&&control(LOG,L"RichEdit20W",L"",style)){
        rich=1;SendMessageW(ui[LOG],EM_SETBKGNDCOLOR,0,bg);
        CHARFORMATW cf={sizeof cf};cf.dwMask=CFM_COLOR;cf.crTextColor=ink;
        SendMessageW(ui[LOG],EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&cf);
    } else control(LOG,L"EDIT",L"",style);
    control(OTHER,L"EDIT",L"",style);
    SendMessageW(ui[OTHER],EM_SETLIMITTEXT,1500000,0);
    SendMessageW(ui[LOG],EM_SETLIMITTEXT,1500000,0);
    control(PROMPT,L"EDIT",L"",WS_TABSTOP|ES_MULTILINE|ES_WANTRETURN|ES_AUTOVSCROLL);
    SendMessageW(ui[PROMPT],EM_SETLIMITTEXT,65535,0);
    button(SEND,L"↑");button(STOP,L"■");
    control(STATE,L"STATIC",L"",SS_LEFTNOWORDWRAP);
    recent_files();
}
static void append_text(const wchar_t *s) {
    int n=lstrlenW(s);if(!n)return;
    wchar_t *text=calloc(n*2+1,sizeof *text);
    if(!text)return;
    int j=0;for(int i=0;i<n;i++) {
        if(s[i]=='\n'&&(!i||s[i-1]!='\r'))text[j++]='\r';
        text[j++]=s[i];
    }
    HWND h=ui[LOG];
    if(GetWindowTextLengthW(h)+j>1400000)SetWindowTextW(h,L"[较早的显示内容已折叠]\r\n");
    if(!page)visible(LOG,1);
    SendMessageW(h,EM_SETSEL,(WPARAM)-1,-1);
    if(rich){
        int heading=!wcscmp(s,L"\n你\n")||!wcscmp(s,L"\n\nHarness\n")||!wcscmp(s,L"\n\nDeepSeek\n");
        CHARFORMATW cf={sizeof cf};cf.dwMask=CFM_COLOR|CFM_BOLD;cf.dwEffects=heading?CFE_BOLD:0;
        cf.crTextColor=heading?accent:ink;SendMessageW(h,EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&cf);
    }
    SendMessageW(h,EM_REPLACESEL,0,(LPARAM)text);
    SendMessageW(h,EM_SCROLLCARET,0,0);free(text);
}
static void display(const char *s) {
    wchar_t *w=wide(s);if(w)SendMessageW(win,OUTPUT,0,(LPARAM)w);free(w);
}
static int confirm(const wchar_t *s){return SendMessageW(win,ASK,0,(LPARAM)s)==IDYES;}
