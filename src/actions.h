#include <shellapi.h>
#include <shlobj.h>
static void show_page(int i) {
    page=i;
    if(i==1){
        wchar_t *s=live_trace?live_trace:L"暂无工具轨迹。这里会显示最近一轮的工具参数和结果摘要。";
        int n=lstrlenW(s),j=0;
        wchar_t *formatted=calloc(n*2+1,sizeof *formatted);
        for(int k=0;k<n;k++){
            if(s[k]=='\n'&&(!k||s[k-1]!='\r'))formatted[j++]='\r';
            formatted[j++]=s[k];
        }
        SetWindowTextW(ui[OTHER],formatted);free(formatted);
        SendMessageW(ui[OTHER],EM_SETSEL,-1,-1);SendMessageW(ui[OTHER],EM_SCROLLCARET,0,0);
    } else if(i==2) {
        wchar_t info[1024],dir[MAX_PATH]={0};
        GetFullPathNameW(root,MAX_PATH,dir,NULL);
        char *h=cJSON_PrintUnformatted(task.history);
        wsprintfW(info,L"当前会话\r\n\r\n运行方式    %s\r\n工作区    %s\r\n上下文    %d 条消息，%u 字节\r\n上轮工具调用    %d 次\r\n历史记录    %s\r\n\r\n%s",
            bridgeMode?L"主机 ACP":selection()<2?L"直连聊天":L"本机智能体",bridgeMode?L"主机配置":dir,
            cJSON_GetArraySize(task.history),(unsigned)strlen(h),steps,bridgeMode?L"主机管理":remember?L"本机加密保存":L"本次不保存",
            bridgeMode?L"工具由主机执行。":L"本机负责调用工具，模型在 DeepSeek 服务端推理。文件、命令和网页结果会进入本轮请求。");
        SetWindowTextW(ui[OTHER],info);free(h);
    }
    refresh();
}
static void restore(Json *a) {
    newchat();Json *m;
    cJSON_ArrayForEach(m,a){
        const char *role=str(get(m,"role")),*text=str(get(m,"content"));
        message(task.history,role,text);
        display(!strcmp(role,"user")?"\n你\n":"\n\nDeepSeek\n");display(text);display("\n");
    }
    state(L"已恢复问答。下次发送将包含这些内容，工具返回值不会恢复。");
}
static void choose_folder(void){
    if(bridgeMode||!may_reset())return;
    BROWSEINFOW b={0};b.hwndOwner=win;b.lpszTitle=L"选择独立工作区。请勿选择含有敏感资料的目录。";
    b.ulFlags=BIF_RETURNONLYFSDIRS|BIF_EDITBOX;
    LPITEMIDLIST id=SHBrowseForFolderW(&b);
    if(!id)return;
    wchar_t dir[MAX_PATH];
    if(SHGetPathFromIDListW(id,dir)&&safe_dir(dir)&&lstrlenW(dir)>3&&dir[1]==':'&&lstrlenW(dir)<=202){
        lstrcpyW(root,dir);newchat();state(root);
    }else state(L"请选择路径较短的本地子目录。");
    CoTaskMemFree(id);
}
static void attach_text(void) {
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW of={sizeof of};
    of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=MAX_PATH;
    of.lpstrFilter=L"Text / source\0*.*\0";of.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
    if(!GetOpenFileNameW(&of))return;
    int editable;
    char *data=load_text(path,&editable);wchar_t *w=data?wide(data):NULL;free(data);
    if(!w||lstrlenW(w)+GetWindowTextLengthW(ui[PROMPT])>65000)state(L"需要较短的文本文件，输入区上限约 65000 字符。");
    else {
        SendMessageW(ui[PROMPT],EM_SETSEL,-1,-1);
        SendMessageW(ui[PROMPT],EM_REPLACESEL,TRUE,(LPARAM)L"\r\n\r\n--- 附件 ---\r\n");
        SendMessageW(ui[PROMPT],EM_REPLACESEL,TRUE,(LPARAM)w);
        state(L"已插入文本。请检查内容后再发送。");SetFocus(ui[PROMPT]);
    }
    free(w);
}
static int popup(int id,const wchar_t **names,int n,int check) {
    HMENU menu=CreatePopupMenu();RECT r;
    for(int i=0;i<n;i++)AppendMenuW(menu,MF_STRING|(i==check?MF_CHECKED:0),i+1,names[i]);
    GetWindowRect(ui[id],&r);
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_LEFTALIGN,r.left,r.bottom,0,win,NULL);
    DestroyMenu(menu);return choice-1;
}
static int action(int id) {
    if(id>=CHAT&&id<=CONTEXT_TAB){show_page(id-CHAT);return 1;}
    if(id==FOLDER){choose_folder();return 1;}
    if(id==ADDTEXT){attach_text();return 1;}
    if(id==SKILLS){show_page(0);skills_list();state(L"输入 /技能名 和任务，例如 /summary 后接正文。");return 1;}
    if(id>=RECENT&&id<LAST){
        if(!may_reset())return 1;
        Json *a=recall_file(recent[id-RECENT].path);
        if(a){restore(a);lstrcpyW(current_file,recent[id-RECENT].path);drop(a);refresh();}
        else state(L"无法打开本地加密历史。");
        return 1;
    }
    if(id==MODELBTN){
        const wchar_t *names[]={L"Flash  ·  对话",L"Pro  ·  对话",L"Flash  ·  本机智能体",L"Pro  ·  本机智能体",L"Harness  ·  主机连接"};
        int n=popup(id,names,5,selection());
        if(n>=0){
            SendMessageW(ui[MODE],CB_SETCURSEL,n,0);
            SendMessageW(win,WM_COMMAND,MAKEWPARAM(MODE,CBN_SELCHANGE),(LPARAM)ui[MODE]);
        }
        return 1;
    }
    if(id==ACCESS){
        if(selection()<2||bridgeMode){state(L"请先切换到本机智能体。");return 1;}
        const wchar_t *names[]={L"只读工作区",L"允许修改，写入前确认",L"允许修改与执行命令，逐次确认"};
        int n=popup(id,names,3,permission);
        if(n>=0){permission=n;refresh();state(n==WITH_SHELL?L"命令可访问工作区外的文件，请逐条检查。":L"已更新工作区权限。");}
        return 1;
    }
    if(id==MORE){
        const wchar_t *names[]={remember?L"关闭本次自动保存":L"开启本机加密保存",L"打开历史记录目录",L"本机信息",L"帮助"};
        int n=popup(id,names,4,-1);
        if(n==0){remember=!remember;state(remember?L"后续问答自动加密保存。":L"已暂停自动保存，已有文件仍会保留。");}
        if(n==1&&*store_dir)ShellExecuteW(win,L"open",store_dir,NULL,NULL,SW_SHOWNORMAL);
        if(n==2||n==3){show_page(0);SetWindowTextW(ui[PROMPT],n==2?L"/sys":L"/help");}
        return 1;
    }
    return 0;
}
static int offline_command(void) {
    wchar_t line[100];
    if(GetWindowTextLengthW(ui[PROMPT])>90)return 0;
    GetWindowTextW(ui[PROMPT],line,100);
    if(lstrcmpW(line,L"/sys")&&lstrcmpW(line,L"/skills")&&lstrcmpW(line,L"/help"))return 0;
    show_page(0);
    if(!lstrcmpW(line,L"/sys")){char *s=system_info(0);display("\n本机信息\n");display(s);free(s);}
    else if(!lstrcmpW(line,L"/skills"))skills_list();
    else display("\n本机指令\n\n/sys   查看系统与内存\n/skills   列出本地技能\n/summary 文本   使用技能总结\n\n用左侧选择工作区。输入区左下角切换只读、编辑或执行命令。＋ 可插入文本。\n\n智能体可搜索、编辑、备份、收集进程信息，按需读取 HTTPS 网页。请仔细检查每次授权。命令以当前账户运行，可访问目录之外的文件。轨迹页显示本轮工具结果。\n");
    SetWindowTextW(ui[PROMPT],L"");state(L"本机指令已完成，未调用模型。");return 1;
}
