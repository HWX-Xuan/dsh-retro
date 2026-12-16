#include <richedit.h>
#include "sessions.h"
enum { MODE=101, KEY, HOST, NEWCHAT, SAVE, LOAD, LOG, PROMPT, SEND, STOP, STATE, LABEL,
    MODELBTN, ACCESS, FOLDER, SKILLS, MORE, CHAT, TRACE, CONTEXT_TAB, INFO, OTHER, ADDTEXT, EFFORT, ONLINE, PRESET, THINK, RECENT, LAST=RECENT+SAVED };
#define OUTPUT (WM_APP+1)
#define FINISH (WM_APP+2)
#define ASK (WM_APP+3)
#define PROGRESS (WM_APP+4)
#define TITLE (WM_APP+5)
#ifndef CFM_LINK
#define CFM_LINK 0x00000020
#endif
#ifndef CFE_LINK
#define CFE_LINK 0x0020
#endif
#ifndef CFM_STRIKEOUT
#define CFM_STRIKEOUT 0x00000008
#endif
#ifndef CFE_STRIKEOUT
#define CFE_STRIKEOUT 0x0008
#endif
#ifndef ENM_LINK
#define ENM_LINK 0x04000000
#endif
#ifndef EM_GETSCROLLPOS
#define EM_GETSCROLLPOS (WM_USER+221)
#define EM_SETSCROLLPOS (WM_USER+222)
#endif
static wchar_t *live_trace;
static HWND win,ui[LAST];
static int quiet_output;
static HFONT normal,title,small,bold;
static HBRUSH paper,rail,card,blue;
static int busy,frame,bridgeMode,page,rich,thinking_depth;
#define MAX_THINK 128
static unsigned char think_expanded[MAX_THINK];
static size_t think_header_pos[MAX_THINK],think_header_end[MAX_THINK];
static int think_header_count,think_next_id;
#define THINK_LIVE_LIMIT 2000
static int think_live_hidden;
static size_t think_live_len;
static int think_live_id;
static unsigned char think_auto[MAX_THINK];
static int think_any_open(void){for(int i=0;i<MAX_THINK;i++)if(think_expanded[i])return 1;return 0;}
static int think_all_open(void){if(!think_header_count)return 0;for(int i=0;i<think_header_count&&i<MAX_THINK;i++)if(!think_expanded[i])return 0;return 1;}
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
 label(dc,60,17,bold,ink,L"dsh-retro");
    label(dc,16,210,small,hint,L"最近会话");
    label(dc,16,h-35,small,accent,bridgeMode?L"ACP   /   主机":L"本机   /   Win32");
    label(dc,x,17,bold,ink,bridgeMode?L"Harness 主机":selection()<2?L"DeepSeek 对话":L"本地智能体");
    if(w>=800)label(dc,x+125,21,small,hint,bridgeMode?L"ACP":selection()<2?L"CHAT":L"AGENT");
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
    int composer=id==ACCESS||id==MODELBTN||id==ADDTEXT||id==SEND||id==STOP||id==THINK;
    int tab=id>=CHAT&&id<=CONTEXT_TAB;
    int selected=tab&&id-CHAT==page;
    int active=id>=RECENT&&*current_file&&!lstrcmpW(current_file,recent[id-RECENT].path);
    FillRect(dc,&r,sidebarButton?rail:composer?card:paper);
    if(id==NEWCHAT||active||id==SEND||id==STOP||(d->itemState&ODS_SELECTED))
        pill(dc,0,0,r.right-1,r.bottom-1,id==SEND||id==STOP?36:12,id==SEND?blue:card);
    wchar_t text[160];GetWindowTextW(d->hwndItem,text,160);
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,(id==NEWCHAT||id==SEND)?bold:(id>=RECENT||id==MODELBTN||id==ACCESS||id==ONLINE||id==PRESET||id==EFFORT)?small:normal);
    SetTextColor(dc,id==SEND?bg:(d->itemState&ODS_DISABLED)?hint:selected||id==STOP||(id==ONLINE&&task.online)||(id==ACCESS&&permission==FULL_ACCESS)||(id==THINK&&think_any_open())?accent:tab?hint:ink);
    if(selected){RECT u={10,r.bottom-3,r.right-10,r.bottom};FillRect(dc,&u,blue);}
    int left=sidebarButton&&id!=NEWCHAT;
    if(left)r.left+=9;
    DrawTextW(dc,text,-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|(left?DT_LEFT:DT_CENTER));
    if(d->itemState&ODS_FOCUS){InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);}
}
static void place(int id,int x,int y,int w,int h){
    RECT r;GetWindowRect(ui[id],&r);MapWindowPoints(NULL,win,(POINT*)&r,2);
    if(r.left!=x||r.top!=y||r.right-r.left!=w||r.bottom-r.top!=h)MoveWindow(ui[id],x,y,w,h,TRUE);
}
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
    place(EFFORT,w-134,51,112,39);visible(EFFORT,!bridgeMode);
    place(ONLINE,w-215,51,80,39);visible(ONLINE,!bridgeMode);
    place(PRESET,w-260,13,110,30);visible(PRESET,!bridgeMode&&selection()>=2);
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
    place(THINK,x+176,h-82,74,34);visible(THINK,!bridgeMode);
    place(MODELBTN,w-236,h-82,156,34);
    place(SEND,w-69,h-84,36,36);place(STOP,busy?w-111:w-69,h-84,36,36);
    visible(SEND,1);visible(STOP,busy);
    place(STATE,x+2,h-30,w-x-18,24);
}
static void compact_tokens(wchar_t *out,int v){
    if(v>=1000000)wsprintfW(out,L"%d.%dM",v/1000000,(v%1000000)/100000);
    else if(v>=1000)wsprintfW(out,L"%d.%dK",v/1000,(v%1000)/100);
    else wsprintfW(out,L"%d",v);
}
static void state(const wchar_t *s){
    wchar_t ctx[32],tot[32],line[1024];
    compact_tokens(ctx,task.ctx_tokens);compact_tokens(tot,task.total_tokens);
    wsprintfW(line,L"上下文 %s / 1M（%d%%）  ·  会话 %s tok",ctx,task.ctx_tokens/10000,tot);
    int used=lstrlenW(line);
    if(s&&*s&&used<900){
        lstrcpyW(line+used,L"  ·  ");
        used=lstrlenW(line);
        lstrcpynW(line+used,s,1024-used);
    }
    SetWindowTextW(ui[STATE],line);
}
static void refresh(void) {
    RECT r;GetClientRect(win,&r);
    const wchar_t *modes[]={L"Flash · 对话   ∨",L"Pro · 对话   ∨",L"Flash · 智能体   ∨",L"Pro · 智能体   ∨",L"Harness · 主机   ∨"};
    SetWindowTextW(ui[MODELBTN],modes[max(0,selection())]);
    SetWindowTextW(ui[ACCESS],bridgeMode?L"主机策略":selection()<2?L"不使用工具":permission==READ_ONLY?L"只读   ∨":permission==EDIT_FILES?L"工作区修改   ∨":permission==WITH_SHELL?L"逐次批准   ∨":permission==AUTO_EDIT?L"自动批准   ∨":L"完全访问   ∨");
    const wchar_t *levels[]={L"推理  关  ∨",L"推理 Low  ∨",L"推理 High  ∨",L"推理 Max  ∨"};
    const wchar_t *profiles[]={L"标准模式  ∨",L"批处理  ∨",L"极简模式  ∨",L"创造模式  ∨"};
    SetWindowTextW(ui[PRESET],profiles[preset]);
    SetWindowTextW(ui[EFFORT],levels[task.effort]);
    SetWindowTextW(ui[ONLINE],task.online?L"联网 开":L"联网 关");
    SetWindowTextW(ui[THINK],L"思考 折叠");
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
    button(EFFORT,L"推理");button(ONLINE,L"联网");button(PRESET,L"模式");
    button(ACCESS,L"权限");button(MODELBTN,L"模型");button(ADDTEXT,L"＋");button(THINK,L"思考 折叠");
    for(int i=0;i<SAVED;i++)button(RECENT+i,L"");
    control(LABEL,L"STATIC",L"API Key",0);
    control(HOST,L"EDIT",L"localhost",ES_AUTOHSCROLL|WS_TABSTOP);
    control(KEY,L"EDIT",L"",ES_PASSWORD|ES_AUTOHSCROLL|WS_TABSTOP);
    SendMessageW(ui[KEY],EM_SETLIMITTEXT,512,0);
    SendMessageW(ui[HOST],EM_SETLIMITTEXT,240,0);
    DWORD style=ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL|WS_TABSTOP;
    wchar_t dll[MAX_PATH];GetSystemDirectoryW(dll,MAX_PATH);lstrcatW(dll,L"\\msftedit.dll");
    HWND logctl=NULL;
    if(LoadLibraryW(dll))logctl=control(LOG,L"RICHEDIT50W",L"",style);
    if(!logctl){
        GetSystemDirectoryW(dll,MAX_PATH);lstrcatW(dll,L"\\riched20.dll");
        if(LoadLibraryW(dll))logctl=control(LOG,L"RichEdit20W",L"",style);
    }
    if(logctl){
        rich=1;SendMessageW(ui[LOG],EM_SETBKGNDCOLOR,0,bg);
        CHARFORMATW cf={sizeof cf};cf.dwMask=CFM_COLOR;cf.crTextColor=ink;
        SendMessageW(ui[LOG],EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&cf);
        SendMessageW(ui[LOG],EM_SETEVENTMASK,0,ENM_LINK);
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
static wchar_t *rich_source;
static size_t rich_size,rich_cap;
static void source_reset(void){
    free(rich_source);rich_source=NULL;rich_size=rich_cap=0;thinking_depth=0;
    memset(think_expanded,0,sizeof think_expanded);
    memset(think_auto,0,sizeof think_auto);
    think_header_count=0;think_next_id=0;
    think_live_hidden=0;think_live_len=0;
}
static void source_append(const wchar_t *s,size_t n){
    if(rich_size+n+1>rich_cap){
        size_t cap=rich_cap?rich_cap*2:8192;
        while(cap<rich_size+n+1)cap*=2;
        wchar_t *p=realloc(rich_source,cap*sizeof *p);if(!p)return;
        rich_source=p;rich_cap=cap;
    }
    memcpy(rich_source+rich_size,s,n*sizeof *s);rich_size+=n;rich_source[rich_size]=0;
}
static void ui_insert_text(const wchar_t *s,const wchar_t *text,int j) {
    HWND h=ui[LOG];
    if(!page)visible(LOG,1);
    SendMessageW(h,EM_SETSEL,(WPARAM)-1,-1);
    if(rich){
        int heading=!wcscmp(s,L"\n你\n")||!wcscmp(s,L"\n\nHarness\n")||!wcscmp(s,L"\n\nDeepSeek\n");
        CHARFORMATW cf={sizeof cf};cf.dwMask=CFM_COLOR|CFM_BOLD|CFM_ITALIC|CFM_FACE;cf.dwEffects=heading?CFE_BOLD:0;
        cf.crTextColor=heading?accent:ink;lstrcpynW(cf.szFaceName,L"Microsoft Sans Serif",LF_FACESIZE);
        SendMessageW(h,EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&cf);
    }
    SendMessageW(h,EM_REPLACESEL,0,(LPARAM)text);
    SendMessageW(h,EM_SCROLLCARET,0,0);
}
static void append_text(const wchar_t *s) {
    int n=lstrlenW(s);if(!n)return;
    wchar_t *text=calloc(n*2+1,sizeof *text);
    if(!text)return;
    int j=0;for(int i=0;i<n;i++) {
        if(s[i]=='\n'&&(!i||s[i-1]!='\r'))text[j++]='\r';
        text[j++]=s[i];
    }
    if(GetWindowTextLengthW(ui[LOG])+j>1400000){
        SetWindowTextW(ui[LOG],L"[较早的显示内容已折叠]\r\n");
        source_reset();const wchar_t *cut=L"[较早的显示内容已折叠]\r\n";
        source_append(cut,lstrlenW(cut));
    }
    source_append(text,j);
    ui_insert_text(s,text,j);
    free(text);
}
static void display(const char *s) {
    if(quiet_output)return;
    wchar_t *w=wide(s);if(w)SendMessageW(win,OUTPUT,0,(LPARAM)w);free(w);
}
static void display_reasoning(const char *s) {
    wchar_t *w=wide(s);if(!w)return;
    int n=lstrlenW(w);if(!n){free(w);return;}
    wchar_t *text=calloc(n*2+1,sizeof *text);
    if(!text){free(w);return;}
    int j=0;for(int i=0;i<n;i++){
        if(w[i]=='\n'&&(!i||w[i-1]!='\r'))text[j++]='\r';
        text[j++]=w[i];
    }
    if(GetWindowTextLengthW(ui[LOG])+j>1400000){
        SetWindowTextW(ui[LOG],L"[较早的显示内容已折叠]\r\n");
        source_reset();const wchar_t *cut=L"[较早的显示内容已折叠]\r\n";
        source_append(cut,lstrlenW(cut));
    }
    if(!thinking_depth){
        wchar_t mark[2]={0xE000,(wchar_t)(0xE100+(think_next_id++%MAX_THINK))};
        source_append(mark,2);thinking_depth=1;
        think_live_id=think_next_id-1;
        think_live_hidden=0;think_live_len=0;
    }
    source_append(text,j);
    if(!think_live_hidden){
        ui_insert_text(w,text,j);
        think_live_len+=(size_t)n;
        if(think_live_len>=THINK_LIVE_LIMIT){
            think_live_hidden=1;
            if(think_live_id>=0&&think_live_id<MAX_THINK){think_auto[think_live_id]=1;think_expanded[think_live_id]=0;}
            const wchar_t *note=L"\r\n[思考内容较长，已自动折叠；服务器仍在继续思考…]\r\n";
            ui_insert_text(note,note,lstrlenW(note));
        }
    }
    free(text);free(w);
}
static void end_reasoning(void) {
    if(thinking_depth){
        wchar_t mark[3]={'\n',0xE001,'\n'};
        source_append(mark,3);thinking_depth=0;
        think_live_hidden=0;think_live_len=0;
    }
}
static int confirm(const wchar_t *s){return SendMessageW(win,ASK,0,(LPARAM)s)==IDYES;}
static void md_insert(const wchar_t *s,size_t n,DWORD effects,COLORREF color,const wchar_t *face) {
    if(!n||!rich)return;
    wchar_t *tmp=calloc(n+1,sizeof *tmp);if(!tmp)return;
    memcpy(tmp,s,n*sizeof *s);
    SendMessageW(ui[LOG],EM_SETSEL,(WPARAM)-1,-1);
    CHARFORMATW cf={sizeof cf};cf.dwMask=CFM_BOLD|CFM_ITALIC|CFM_UNDERLINE|CFM_STRIKEOUT|CFM_COLOR|CFM_FACE|CFM_LINK;
    cf.dwEffects=effects;cf.crTextColor=color;
    lstrcpynW(cf.szFaceName,face?face:L"Microsoft Sans Serif",LF_FACESIZE);
    SendMessageW(ui[LOG],EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&cf);
    SendMessageW(ui[LOG],EM_REPLACESEL,FALSE,(LPARAM)tmp);
    free(tmp);
}
static void md_inline(const wchar_t *s,size_t n,DWORD base,COLORREF color) {
    size_t i=0,start=0;
    while(i<n){
        if(i+1<n&&s[i]=='~'&&s[i+1]=='~'){
            size_t j=i+2;while(j+1<n&&!(s[j]=='~'&&s[j+1]=='~'))j++;
            if(j+1<n){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+2,j-(i+2),base|CFE_STRIKEOUT,color,NULL);i=j+2;start=i;continue;}
        }
        if(i+2<n&&s[i]=='*'&&s[i+1]=='*'&&s[i+2]=='*'){
            size_t j=i+3;while(j+2<n&&!(s[j]=='*'&&s[j+1]=='*'&&s[j+2]=='*'))j++;
            if(j+2<n){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+3,j-(i+3),base|CFE_BOLD|CFE_ITALIC,color,NULL);i=j+3;start=i;continue;}
        }
        if(i+1<n&&s[i]=='*'&&s[i+1]=='*'){
            size_t j=i+2;while(j+1<n&&!(s[j]=='*'&&s[j+1]=='*'))j++;
            if(j+1<n){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+2,j-(i+2),base|CFE_BOLD,color,NULL);i=j+2;start=i;continue;}
        }
        if(s[i]=='`'){
            size_t j=i+1;while(j<n&&s[j]!='`')j++;
            if(j<n){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+1,j-i-1,base,color,L"Courier New");i=j+1;start=i;continue;}
        }
        if(s[i]=='['){
            size_t j=i+1;while(j<n&&s[j]!=']')j++;
            if(j+1<n&&s[j+1]=='('){
                size_t k=j+2;while(k<n&&s[k]!=')')k++;
                if(k<n){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+1,j-i-1,base|CFE_UNDERLINE,accent,NULL);i=k+1;start=i;continue;}
            }
        }
        if(s[i]=='*'&&(i+1>=n||s[i+1]!='*')){
            size_t j=i+1;while(j<n&&!(s[j]=='*'&&(j+1>=n||s[j+1]!='*')))j++;
            if(j<n&&j>i+1){md_insert(s+start,i-start,base,color,NULL);md_insert(s+i+1,j-i-1,base|CFE_ITALIC,color,NULL);i=j+1;start=i;continue;}
        }
        i++;
    }
    md_insert(s+start,n-start,base,color,NULL);
}
static void markdown_render_ex(int preserve) {
    if(!rich||!rich_source)return;
    POINT scroll={0};int havescroll=0;
    if(preserve)havescroll=(int)SendMessageW(ui[LOG],EM_GETSCROLLPOS,0,(LPARAM)&scroll);
    wchar_t *filtered=calloc(rich_size*2+2,sizeof *filtered);
    if(!filtered)return;
    size_t k=0;int skip=0;
    for(size_t i=0;i<rich_size;i++){
        wchar_t c=rich_source[i];
        if(c==0xE000){
            int id=0;
            if(i+1<rich_size&&rich_source[i+1]>=0xE100&&rich_source[i+1]<0xE100+MAX_THINK){id=rich_source[i+1]-0xE100;i++;}
            if(id<MAX_THINK&&think_expanded[id]&&!think_auto[id])filtered[k++]=0xE002;else skip=1;
            continue;
        }
        if(c==0xE001){
            if(skip)skip=0;else filtered[k++]=0xE003;
            continue;
        }
        if(!skip)filtered[k++]=c;
    }
    filtered[k]=0;
    wchar_t *src=filtered;SetWindowTextW(ui[LOG],L"");
    int code=0,in_think=0;wchar_t *p=src;think_header_count=0;
    while(*p){
        wchar_t *line=p;while(*p&&*p!='\n')p++;size_t len=p-line;int nl=*p=='\n';if(nl)p++;
        if(len&&line[len-1]=='\r')len--;
        if(len>0&&line[0]==0xE002){
            in_think=1;
            for(int i=0;i<18;i++)md_insert(L"\u2500",1,0,hint,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            if(len>1){
                md_insert(L"\u2502 ",2,0,accent,NULL);
                md_inline(line+1,len-1,CFE_ITALIC,hint);
                if(nl)md_insert(L"\n",1,0,ink,NULL);
            }
            continue;
        }
        if(len>0&&line[0]==0xE003){
            in_think=0;
            for(int i=0;i<18;i++)md_insert(L"\u2500",1,0,hint,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        if(in_think){
            md_insert(L"\u2502 ",2,0,accent,NULL);
            md_inline(line,len,CFE_ITALIC,hint);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        if(len>=3&&line[0]=='`'&&line[1]=='`'&&line[2]=='`'){
            code=!code;if(nl)md_insert(L"\n",1,0,ink,NULL);continue;
        }
        if(code){md_insert(line,len,0,ink,L"Courier New");if(nl)md_insert(L"\n",1,0,ink,L"Courier New");continue;}
        if(len==2&&!wcsncmp(line,L"你",2)){
            for(int i=0;i<30;i++)md_insert(L"\u2500",1,0,hint,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            md_insert(line,len,CFE_BOLD,accent,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        if((len==7&&!wcsncmp(line,L"Harness",7))||(len==8&&!wcsncmp(line,L"DeepSeek",8))){
            md_insert(line,len,CFE_BOLD,accent,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        size_t lead=0;while(lead<len&&(line[lead]==' '||line[lead]=='\t'))lead++;
        if(len==2&&!wcsncmp(line,L"思考",2)){
            int id=think_header_count;
            wchar_t label[80];
            int open=id<MAX_THINK&&think_expanded[id]&&!think_auto[id];
            wsprintfW(label,L"思考 %d  %s  点击%s",id+1,open?L"\u25be":L"\u25b8",open?L"折叠":L"展开");
            DWORD s0=0,e0=0,s1=0,e1=0;
            SendMessageW(ui[LOG],EM_GETSEL,(WPARAM)&s0,(LPARAM)&e0);
            md_insert(label,lstrlenW(label),CFE_LINK,accent,NULL);
            SendMessageW(ui[LOG],EM_GETSEL,(WPARAM)&s1,(LPARAM)&e1);
            if(id<MAX_THINK){think_header_pos[id]=e0;think_header_end[id]=e1;think_header_count++;}
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        int hr=0,hrcount=0;wchar_t hrc=0;
        for(size_t i=lead;i<len;i++){
            wchar_t c=line[i];
            if(c==' '||c=='\t')continue;
            if(c!='-'&&c!='*'&&c!='_'){hr=0;break;}
            if(!hrc)hrc=c;
            if(c!=hrc){hr=0;break;}
            hrcount++;hr=1;
        }
        if(hr&&hrcount>=3){
            for(int i=0;i<18;i++)md_insert(L"\u2500",1,0,hint,NULL);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        int tsep=0,haspipe=0,hasdash=0;
        for(size_t i=lead;i<len;i++){
            wchar_t c=line[i];
            if(c=='|'){haspipe=1;tsep=1;}
            else if(c=='-'){hasdash=1;tsep=1;}
            else if(c==':'||c==' '||c=='\t')tsep=1;
            else{tsep=0;break;}
        }
        if(tsep&&haspipe&&hasdash){if(nl)md_insert(L"\n",1,0,ink,NULL);continue;}
        size_t end=len;while(end>lead&&(line[end-1]==' '||line[end-1]=='\t'))end--;
        if(end>lead&&line[lead]=='|'&&line[end-1]=='|'){
            size_t a=lead+1,b=end-1;
            while(a<b&&line[a]==' ')a++;
            while(b>a&&line[b-1]==' ')b--;
            for(size_t i=a;i<b;i++){
                if(line[i]=='|')md_insert(L" \u2502 ",3,0,ink,L"Courier New");
                else md_insert(line+i,1,0,ink,L"Courier New");
            }
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        size_t q=lead;int qdepth=0;
        while(q<len&&line[q]=='>'){qdepth++;q++;if(q<len&&line[q]==' ')q++;}
        if(qdepth){
            for(int d=0;d<qdepth;d++)md_insert(L"\u2502 ",2,0,accent,NULL);
            md_inline(line+q,len-q,CFE_ITALIC,hint);
            if(nl)md_insert(L"\n",1,0,ink,NULL);
            continue;
        }
        size_t h=0;while(lead+h<len&&line[lead+h]=='#')h++;
        if(h>0&&h<=6&&lead+h<len&&line[lead+h]==' '){
            size_t start=lead+h+1;md_inline(line+start,len-start,CFE_BOLD,accent);
            if(nl)md_insert(L"\n",1,0,ink,NULL);continue;
        }
        if(lead+1<len&&(line[lead]=='-'||line[lead]=='*'||line[lead]=='+')&&line[lead+1]==' '){
            for(size_t k=0;k<lead/2;k++)md_insert(L"  ",2,0,ink,NULL);
            md_insert(L"\u2022 ",2,0,ink,NULL);
            size_t c=lead+2;
            if(c+2<len&&line[c]=='['&&line[c+2]==']'){
                const wchar_t *box=(line[c+1]=='x'||line[c+1]=='X')?L"\u2611 ":(line[c+1]==' '?L"\u2610 ":NULL);
                if(box){md_insert(box,2,0,ink,NULL);c+=3;if(c<len&&line[c]==' ')c++;}
            }
            md_inline(line+c,len-c,0,ink);
        }else md_inline(line,len,0,ink);
        if(nl)md_insert(L"\n",1,0,ink,NULL);
    }
    if(preserve&&havescroll)SendMessageW(ui[LOG],EM_SETSCROLLPOS,0,(LPARAM)&scroll);
    else SendMessageW(ui[LOG],EM_SCROLLCARET,0,0);
    free(filtered);
}
static void markdown_render(void){markdown_render_ex(0);}
