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
        wchar_t info[1600],dir[MAX_PATH]={0},ctx[32],tot[32];
        GetFullPathNameW(root,MAX_PATH,dir,NULL);
        char *h=cJSON_PrintUnformatted(task.history);
        compact_tokens(ctx,task.ctx_tokens);compact_tokens(tot,task.total_tokens);
        int pct=task.ctx_tokens/10000;
        int cachePct=task.prompt_total?task.cache_hit*100/task.prompt_total:0;
        wsprintfW(info,L"当前会话\r\n\r\n运行方式    %s\r\n工作区    %s\r\n上下文窗口    %s / 1M（约 %d%%）    最近请求输入 %d tokens\r\n会话用量    %s tokens（输入 %d，输出 %d，缓存命中 %d，约 %d%%）\r\n消息    %d 条，%u 字节\r\n上轮统计    %d 次工具，%d 次请求，%d tokens（接口报告）\r\n历史记录    %s\r\n\r\n%s",
            bridgeMode?L"主机 ACP":selection()<2?L"直连聊天":L"本机智能体",bridgeMode?L"主机配置":dir,
            ctx,pct,task.ctx_tokens,tot,task.prompt_total,task.completion_total,task.cache_hit,cachePct,
            cJSON_GetArraySize(task.history),(unsigned)strlen(h),steps,task.rounds,task.tokens,bridgeMode?L"主机管理":remember?L"本机加密保存":L"本次不保存",
            bridgeMode?L"工具由主机执行。":L"本机负责调用工具，模型在 DeepSeek 服务端推理。文件、命令和网页结果会进入本轮请求。");
        SetWindowTextW(ui[OTHER],info);free(h);
    }
    refresh();
}
static void restore(Json *a) {
    newchat();Json *m,*first=item(a,0);
    replace_note(&goal,str(get(first,"goal")));
    replace_note(&todo,str(get(first,"todo")));
    lstrcpynA(task.title,str(get(first,"title")),sizeof task.title);
    Json *v=get(first,"ctx_tokens");if(cJSON_IsNumber(v))task.ctx_tokens=v->valueint;
    v=get(first,"total_tokens");if(cJSON_IsNumber(v))task.total_tokens=v->valueint;
    v=get(first,"prompt_total");if(cJSON_IsNumber(v))task.prompt_total=v->valueint;
    v=get(first,"completion_total");if(cJSON_IsNumber(v))task.completion_total=v->valueint;
    v=get(first,"cache_hit");if(cJSON_IsNumber(v))task.cache_hit=v->valueint;
    v=get(first,"tokens");if(cJSON_IsNumber(v))task.tokens=v->valueint;
    v=get(first,"rounds");if(cJSON_IsNumber(v))task.rounds=v->valueint;
    cJSON_ArrayForEach(m,a){
        const char *role=str(get(m,"role")),*text=str(get(m,"content"));
        const char *reason=str(get(m,"reasoning_content"));
        message(task.history,role,text);
        display(!strcmp(role,"user")?"\n你\n":"\n\nDeepSeek\n");
        if(*reason){display("\n思考\n");display_reasoning(reason);end_reasoning();}
        display(text);display("\n");
    }
    markdown_render();
    refresh();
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
static int add_pending_image(char *url) {
    if(!url)return 0;
    if(bridgeMode){free(url);state(L"主机模式暂不支持图片输入。");return 0;}
    if(selection()%2){free(url);state(L"Pro 模型不支持图片输入，请切换到 Flash 后再附加图片。");return 0;}
    if(task.image_count>=MAX_IMAGES){free(url);state(L"每条消息最多附加 4 张图片。");return 0;}
    size_t total=strlen(url);
    for(int i=0;i<task.image_count;i++)total+=strlen(task.images[i]);
    if(total>MAX_IMAGE_DATA){free(url);state(L"本条消息的图片总量过大，请减少图片数量或尺寸。");return 0;}
    task.images[task.image_count++]=url;
    wchar_t msg[96];wsprintfW(msg,L"已附加 %d 张图片。发送前可用 /clear-images 移除。",task.image_count);
    state(msg);
    return 1;
}
static void attach_image(void) {
    if(bridgeMode){state(L"主机模式暂不支持图片输入。");return;}
    wchar_t path[MAX_PATH]={0};
    OPENFILENAMEW of={sizeof of};
    of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=MAX_PATH;
    of.lpstrFilter=L"Images\0*.png;*.jpg;*.jpeg;*.gif;*.webp\0All files\0*.*\0";
    of.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
    if(!GetOpenFileNameW(&of))return;
    char err[160]={0};
    char *url=load_image_data_url(path,err,sizeof err);
    if(!url){wchar_t *e=wide(err);state(e);free(e);return;}
    add_pending_image(url);
    SetFocus(ui[PROMPT]);
}
static int paste_image(void) {
    if(bridgeMode)return 0;
    char err[160]={0};
    char *url=clipboard_image_data_url(err,sizeof err);
    if(url)return add_pending_image(url);
    if(IsClipboardFormatAvailable(CF_HDROP)) {
        if(!OpenClipboard(NULL))return 0;
        HANDLE h=GetClipboardData(CF_HDROP);
        int added=0;
        if(h) {
            UINT n=DragQueryFileW((HDROP)h,0xFFFFFFFF,NULL,0);
            for(UINT i=0;i<n;i++) {
                wchar_t path[MAX_PATH];
                if(!DragQueryFileW((HDROP)h,i,path,MAX_PATH))continue;
                char *u=load_image_data_url(path,err,sizeof err);
                if(u&&add_pending_image(u))added=1;
            }
        }
        CloseClipboard();
        return added;
    }
    return 0;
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
    if(id==ADDTEXT){
        const wchar_t *names[]={L"附加文本文件",L"附加图片（也可在输入框 Ctrl+V 粘贴截图）"};
        int n=popup(id,names,2,-1);
        if(n==0)attach_text();else if(n==1)attach_image();
        return 1;
    }
    if(id==SKILLS){show_page(0);skills_list();state(L"输入 /技能名 和任务，例如 /summary 后接正文。");return 1;}
    if(id>=RECENT&&id<LAST){
        if(!may_reset())return 1;
        Json *a=recall_file(recent[id-RECENT].path);
        if(a){restore(a);lstrcpyW(current_file,recent[id-RECENT].path);drop(a);refresh();}
        else state(L"无法打开本地加密历史。");
        return 1;
    }
    if(id==THINK&&!bridgeMode){
        if(!think_header_count){state(L"当前没有可折叠的思考内容。");return 1;}
        int n=think_header_count;if(n>40)n=40;
        const wchar_t *names[42];wchar_t label[40][64];
        names[0]=L"展开全部思考";names[1]=L"折叠全部思考";
        for(int i=0;i<n;i++){
            wsprintfW(label[i],L"思考 %d  %s",i+1,think_expanded[i]?L"\u25be 已展开":L"\u25b8 已折叠");
            names[i+2]=label[i];
        }
        int choice=popup(id,names,n+2,-1);
        if(choice==0){for(int i=0;i<n;i++){think_expanded[i]=1;think_auto[i]=0;}}
        else if(choice==1){for(int i=0;i<n;i++)think_expanded[i]=0;}
        else if(choice>=2&&choice-2<n){int id=choice-2;think_auto[id]=0;think_expanded[id]^=1;}
        if(choice>=0){refresh();markdown_render_ex(1);}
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
    if(id==EFFORT&&!bridgeMode){
        const wchar_t *levels[]={L"关闭思考",L"Low  ·  低",L"High  ·  高",L"Max  ·  最大"};
        int n=popup(id,levels,4,task.effort);
        if(n>=0){task.effort=n;refresh();state(n?L"已开启推理，思考会增加耗时和令牌用量。":L"已关闭推理。");}
        return 1;
    }
    if(id==ONLINE&&!bridgeMode){
        if(!task.online&&selection()%2){state(L"Pro 模型不支持服务端联网，请切换到 Flash 后再开启。");return 1;}
        task.online=!task.online;refresh();
        state(task.online?L"模型可通过 DeepSeek 搜索和阅读链接，查询内容可能包含会话信息。":L"已关闭服务端搜索与链接阅读。本地工具权限另设。");
        return 1;
    }
    if(id==PRESET&&!bridgeMode){
        const wchar_t *names[]={L"标准  ·  本机工具",L"批处理  ·  组合多步操作",L"极简  ·  文件与命令",L"创造  ·  查看工具定义与开发技能"};
        int n=popup(id,names,4,preset);
        if(n>=0){preset=n;refresh();}
        return 1;
    }
    if(id==ACCESS){
        if(selection()<2||bridgeMode){state(L"请先切换到本机智能体。");return 1;}
        const wchar_t *names[]={L"只读工作区",L"工作区修改  ·  写入前确认",L"逐次批准  ·  可执行命令",L"自动批准  ·  工作区读写与网页，命令和回收询问",L"完全访问  ·  本会话不逐条询问"};
        int n=popup(id,names,5,permission);
        if(n==FULL_ACCESS&&permission!=n&&!confirm(L"本会话允许模型直接执行命令，读写任意本机路径并访问网络，具有当前用户的全部权限。文件可能丢失，敏感数据可能外传。仅用于可信的隔离环境。新会话会退出此模式。\n\n确认启用？"))return 1;
        if(n>=0){if(permission!=n)close_job();permission=n;refresh();state(n==FULL_ACCESS?L"完全访问已开启，命令与文件操作不再询问。":n>=WITH_SHELL?L"命令可访问工作区外的文件，执行前会询问。":L"已更新工作区权限。");}
        return 1;
    }
    if(id==MORE){
        const wchar_t *names[]={remember?L"关闭本次自动保存":L"开启本机加密保存",L"打开历史记录目录",L"本机信息",L"帮助",local_root?L"移除本次额外信任":L"本次信任本机根证书 (.der)",L"检查 DeepSeek 证书链（无需密钥）"};
        int n=popup(id,names,6,-1);
        if(n==4){
            if(local_root){free(local_root);local_root=NULL;state(L"已恢复内置的公共信任列表。");}
            else{
                wchar_t path[MAX_PATH]={0};OPENFILENAMEW of={sizeof of};
                of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=MAX_PATH;
                of.lpstrFilter=L"DER root CA\0*.der;*.cer\0";of.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
                if(GetOpenFileNameW(&of))state(trust_file(path)?L"本次运行已信任选定根证书。":L"未添加证书，请确认格式、日期和授权。");
            }
        }
        if(n==5){show_page(0);SetWindowTextW(ui[PROMPT],L"/tls");}
        if(n==0){remember=!remember;state(remember?L"后续问答自动加密保存。":L"已暂停自动保存，已有文件仍会保留。");}
        if(n==1&&*store_dir)ShellExecuteW(win,L"open",store_dir,NULL,NULL,SW_SHOWNORMAL);
        if(n==2||n==3){show_page(0);SetWindowTextW(ui[PROMPT],n==2?L"/sys":L"/help");}
        return 1;
    }
    return 0;
}
static wchar_t *trim_line(wchar_t *s) {
    while(*s==' '||*s=='\t'||*s=='\r'||*s=='\n')s++;
    wchar_t *e=s+lstrlenW(s);
    while(e>s&&(e[-1]==' '||e[-1]=='\t'||e[-1]=='\r'||e[-1]=='\n'))*--e=0;
    return s;
}
static void strip_history_images(void) {
    Json *m,*c;
    cJSON_ArrayForEach(m,task.history){
        c=get(m,"content");
        if(!cJSON_IsArray(c))continue;
        char *text=content_text(m);
        cJSON_DeleteItemFromObjectCaseSensitive(m,"content");
        add(m,"content",text?text:"");
        free(text);
    }
}
static int offline_command(void) {
    wchar_t line[100];
    if(GetWindowTextLengthW(ui[PROMPT])>90)return 0;
    GetWindowTextW(ui[PROMPT],line,100);
    wchar_t *cmd=trim_line(line);
    if(!*cmd)return 0;
    if(!wcscmp(cmd,L"/jobs")||!wcscmp(cmd,L"/stop-job")){
        show_page(0);char *s=job_report(!wcscmp(cmd,L"/stop-job"));display("\n");display(s);display("\n");free(s);
    }else if(!lstrcmpW(cmd,L"/tasks")){
        show_page(0);display("\n目标\n");display(goal?goal:"未设置");
        display("\n待办\n");display(todo?todo:"未设置");display("\n提醒\n");display(delayed?reminder:"无");display("\n");
    }else if(!lstrcmpW(cmd,L"/context")){
        show_page(2);
    }else if(!lstrcmpW(cmd,L"/clear-images")){
        clear_images();
        if(tool_image_pending){free(tool_image_pending);tool_image_pending=NULL;}
        strip_history_images();task.ctx_tokens=0;
        refresh();
        display("\n已移除待发送及会话历史中的图片数据（历史图片保留文字占位）。\n");
        SetWindowTextW(ui[PROMPT],L"");
        state(L"已移除待发送及历史中的图片数据。");
        return 1;
    }else if(!lstrcmpW(cmd,L"/images")){
        char msg[80];wsprintfA(msg,"\n待发送图片：%d 张。\n",task.image_count);display(msg);
    }else if(!lstrcmpW(cmd,L"/compact")){
        Json *a=pairs_only(task.history);
        while(cJSON_GetArraySize(a)>12){cJSON_DeleteItemFromArray(a,0);cJSON_DeleteItemFromArray(a,0);}
        drop(task.history);task.history=a;current_file[0]=0;task.ctx_tokens=0;
        display("\n已分支，后续仅携带最近六轮问答和任务笔记。\n");
    }else if(!lstrcmpW(cmd,L"/fork")){
        current_file[0]=0;display("\n下一轮将另存为新会话。\n");
    }else if(!wcsncmp(cmd,L"/think",6)&&(cmd[6]==0||cmd[6]==L' ')){
        wchar_t *v=trim_line(cmd+6);int n=0;wchar_t *q=v;
        while(*q>=L'0'&&*q<=L'9'){n=n*10+(*q-L'0');q++;}
        if(!*v){
            display("\n思考块：");
            if(!think_header_count)display("无");
            for(int i=0;i<think_header_count&&i<MAX_THINK;i++){char b[24];wsprintfA(b," %d=%s",i+1,think_expanded[i]?"展开":"折叠");display(b);}
            display("\n");
        }else if(!wcscmp(v,L"all")||!wcscmp(v,L"none")){
            int open=!wcscmp(v,L"all");
 for(int i=0;i<think_header_count&&i<MAX_THINK;i++){think_expanded[i]=open;think_auto[i]=0;}
            refresh();markdown_render_ex(1);display(open?"\n已展开全部思考块。\n":"\n已折叠全部思考块。\n");
        }else if(*q==0&&n>=1&&n<=think_header_count&&n<=MAX_THINK){
 think_auto[n-1]=0;think_expanded[n-1]^=1;refresh();markdown_render_ex(1);
            char b[64];wsprintfA(b,"\n思考块 %d 已%s。\n",n,think_expanded[n-1]?"展开":"折叠");display(b);
        }else display("\n用法：/think [n|all|none]；不带参数列出思考块。\n");
    }else if(!wcsncmp(cmd,L"/permission",11)&&(cmd[11]==0||cmd[11]==L' ')){
        wchar_t *v=trim_line(cmd+11);int n=-1;
        if(!*v)display("\n当前权限：只读(read-only) / 工作区修改(workspace-write) / 逐次命令(shell) / 自动批准工作区(auto) / 完全访问(danger-full-access)。\n");
        else{
            if(!wcscmp(v,L"read-only"))n=READ_ONLY;
            else if(!wcscmp(v,L"workspace-write"))n=EDIT_FILES;
            else if(!wcscmp(v,L"shell"))n=WITH_SHELL;
            else if(!wcscmp(v,L"auto"))n=AUTO_EDIT;
            else if(!wcscmp(v,L"danger-full-access"))n=FULL_ACCESS;
            if(n<0)display("\n用法：/permission read-only|workspace-write|shell|auto|danger-full-access\n");
            else if(n==FULL_ACCESS&&permission!=n&&!confirm(L"本会话允许模型直接执行命令，读写任意本机路径并访问网络，具有当前用户的全部权限。仅用于可信的隔离环境。新会话会退出此模式。\n\n确认启用？"))display("\n已取消。\n");
            else{
                if(permission!=n)close_job();
                permission=n;refresh();
                display("\n已更新工作区权限。\n");
            }
        }
    }else if(!lstrcmpW(cmd,L"/cancel-reminder")){
        delayed=0;display("\n已取消提醒。\n");
    }else {
    if(lstrcmpW(cmd,L"/sys")&&lstrcmpW(cmd,L"/skills")&&lstrcmpW(cmd,L"/help"))return 0;
    show_page(0);
    if(!lstrcmpW(cmd,L"/sys")){char *s=system_info(0);display("\n本机信息\n");display(s);free(s);}
    else if(!lstrcmpW(cmd,L"/skills"))skills_list();
    else display("\n本机指令\n\n/sys  系统信息    /tls  检查证书链\n/skills  技能列表    /summary 正文  摘要\n/jobs  后台输出    /stop-job  终止作业\n/tasks  目标、待办与提醒    /cancel-reminder  取消提醒\n/context  上下文与 token 用量    /compact  仅保留最近六轮问答用于后续请求\n/images  待发送图片    /clear-images  移除待发送及历史中的图片数据\n/think [n|all|none]  折叠或展开指定思考块\n/permission [read-only|workspace-write|shell|auto|danger-full-access]\n/fork  分支会话\n\n联网开关控制 DeepSeek 搜索和链接阅读。推理有关闭、Low、High、Max。空输入时按 ↑ 召回上条消息。命令拥有当前 Windows 用户的权限。\n");
    }
    SetWindowTextW(ui[PROMPT],L"");state(L"本机指令已完成，未调用模型。");return 1;
}
