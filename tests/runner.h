#include "../src/sessions.h"
static int approvals;
static void display(const char *s) {
    DWORD n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,strlen(s),&n,NULL);
}
static int confirm(const wchar_t *t){(void)t;return approvals;}
#define CHECK(x) do{if(!(x)){display("FAIL " #x "\n");return 1;}}while(0)
/* Fixed responses only, neither network requests nor model credentials. */
static int scripted_agent(const char *json,Reply *reply) {
    static int round;
    Json *input=cJSON_Parse(json),*msgs=get(input,"messages");
    {
        Json *am;
        cJSON_ArrayForEach(am,msgs)
            if(!strcmp(str(get(am,"role")),"assistant")&&get(am,"tool_calls"))
                CHECK(get(am,"reasoning_content")!=NULL);
    }
    const char *last=str(get(item(msgs,cJSON_GetArraySize(msgs)-1),"content"));
    const char *expect[]={"Test locally","Plan recorded","Created.","Edited.","result=42","LOCAL_VERIFY"};
    const char *ops[]={"plan","create_file","edit_file","read_file","run_command"};
    const char *args[]={"{\"text\":\"Create, edit, verify\"}","{\"name\":\"sample.txt\",\"text\":\"result=41\"}",
        "{\"name\":\"sample.txt\",\"old\":\"41\",\"text\":\"42\"}","{\"name\":\"sample.txt\"}",
        "{\"command\":\"type sample.txt && echo LOCAL_VERIFY\"}"};
    CHECK(round<6&&strstr(last,expect[round]));
    if(round==5)CHECK(strstr(last,"result=42"));
    drop(input);
    Json *d=cJSON_CreateObject();
    if(round==5)add(d,"content","Done.");
    else {
        Json *t=cJSON_CreateObject(),*fn=cJSON_AddObjectToObject(t,"function");
        char id[16];wsprintfA(id,"call%d",round);
        add(fn,"name",ops[round]);add(fn,"arguments",args[round]);
        cJSON_AddNumberToObject(t,"index",0);add(t,"id",id);
        push(cJSON_AddArrayToObject(d,"tool_calls"),t);
    }
    char *delta=cJSON_PrintUnformatted(d);drop(d);
    Buffer s={0};append(&s,"data: {\"choices\":[{\"delta\":");append(&s,delta);append(&s,"}]}\n\ndata: [DONE]\n");
    int result=0;
    for(char *p=s.s;*p&&!result;p++)result=event_byte(reply,(unsigned char)*p);
    free(delta);free(s.s);round++;return result==1?200:0;
}
static int capture_reasoning;
static int capture_agent(const char *json,Reply *reply) {
    Json *input=cJSON_Parse(json),*m=item(get(input,"messages"),2);
    if(!get(m,"reasoning_content")||strcmp(str(get(m,"reasoning_content")),"")) capture_reasoning=0;
    drop(input);
    const char *s="data: {\"choices\":[{\"delta\":{\"content\":\"ok\"}}],\"usage\":{\"prompt_tokens\":1234,\"completion_tokens\":5,\"total_tokens\":1239,\"prompt_cache_hit_tokens\":1000}}\n\ndata: [DONE]\n";
    int result=0;
    for(;*s&&!result;s++) result=event_byte(reply,(unsigned char)*s);
    return result==1?200:0;
}
static int capture_image(const char *json,Reply *reply) {
    Json *input=cJSON_Parse(json),*msgs=get(input,"messages");
    Json *msg=item(msgs,cJSON_GetArraySize(msgs)-1),*content=get(msg,"content");
    int ok=cJSON_IsArray(content)&&cJSON_GetArraySize(content)==2;
    if(ok) {
        Json *text=item(content,0),*img=item(content,1);
        ok=!strcmp(str(get(text,"type")),"text")&&!strcmp(str(get(text,"text")),"看图")&&
           !strcmp(str(get(img,"type")),"image_url")&&
           !strncmp(str(get(get(img,"image_url"),"url")),"data:image/png;base64,",22);
    }
    drop(input);
    if(!ok)return 0;
    const char *s="data: {\"choices\":[{\"delta\":{\"content\":\"ok\"}}],\"usage\":{\"prompt_tokens\":1234,\"completion_tokens\":5,\"total_tokens\":1239,\"prompt_cache_hit_tokens\":1000}}\n\ndata: [DONE]\n";
    int result=0;
    for(;*s&&!result;s++)result=event_byte(reply,(unsigned char)*s);
    return result==1?200:0;
}
static int scripted_read_image(const char *json,Reply *reply) {
    static int round;
    Json *input=cJSON_Parse(json),*msgs=get(input,"messages");
    Json *last=item(msgs,cJSON_GetArraySize(msgs)-1);
    int ok=1;
    Json *d=cJSON_CreateObject();
    if(round==0) {
        Json *call=cJSON_CreateObject(),*fn=cJSON_AddObjectToObject(call,"function");
        add(fn,"name","read_image");add(fn,"arguments","{\"name\":\"pic.png\"}");
        cJSON_AddNumberToObject(call,"index",0);add(call,"id","img1");
        push(cJSON_AddArrayToObject(d,"tool_calls"),call);
    } else {
        Json *content=get(last,"content");
        ok=!strcmp(str(get(last,"role")),"tool")&&cJSON_IsArray(content)&&cJSON_GetArraySize(content)==2&&
           !strcmp(str(get(item(content,1),"type")),"image_url")&&
           !strncmp(str(get(get(item(content,1),"image_url"),"url")),"data:image/png;base64,",22);
        add(d,"content","ok");
    }
    drop(input);
    if(!ok){drop(d);return 0;}
    char *delta=cJSON_PrintUnformatted(d);drop(d);
    Buffer s={0};append(&s,"data: {\"choices\":[{\"delta\":");append(&s,delta);append(&s,"}]}\n\ndata: [DONE]\n");
    int result=0;
    for(char *p=s.s;*p&&!result;p++)result=event_byte(reply,(unsigned char)*p);
    free(delta);free(s.s);round++;return result==1?200:0;
}
static int run(void) {
    char *cmd=GetCommandLineA();
    if(strstr(cmd,"--local-ca")){
        approvals=1;CHECK(trust_file(L"local-ca.der"));approvals=0;
    }
    if(strstr(cmd,"--diagnose")){
        diagnosing=1;
        return post("api.deepseek.com",0,"","",NULL)==200?0:1;
    }
    if(strstr(cmd,"--web")&&!strstr(cmd,"--webfetch")) {
        approvals=1;
        char *body=fetch_url("https://api-docs.deepseek.com/");
        int ok=strstr(body,"DeepSeek")!=NULL;
        display(ok?"PASS HTTPS GET\n":body);free(body);return ok?0:1;
    }
    if(strstr(cmd,"--probe")) {
        Reply r={0};
        int code=post("api.deepseek.com",0,"invalid","{}",&r);
        char s[64];wsprintfA(s,"HTTP status %d\n",code);display(s);
        release(&r);
        return code==401?0:1;
    }
    if(strstr(cmd,"--errors")) {
        static const char *models[]={"case-400-json","case-401-json","case-429-json",
            "case-400-badjson","case-400-html","case-400-huge","case-400-redact","case-400-disconnect"};
        static const int expect[]={400,401,429,400,400,400,400,400};
        for(int i=0;i<8;i++){
            Reply r={0};
            char body[80];wsprintfA(body,"{\"model\":\"%s\"}",models[i]);
            int code=post("api.deepseek.com",0,"offline-test",body,&r);
            char detail[700];describe_error(&r,detail,sizeof detail);
            char line[900];wsprintfA(line,"CASE %s code=%d %s\n",models[i],code,detail);
            display(line);
            CHECK(code==expect[i]);
            if(i==0){
                CHECK(!strcmp(r.err_type,"invalid_request_error"));
                CHECK(!strcmp(r.err_code,"invalid_request"));
                CHECK(!strcmp(r.err_param,"tools"));
                CHECK(strstr(r.err_msg,"bad field"));
                CHECK(!strcmp(r.req_id,"req_abc123"));
            }
            if(i==1){CHECK(strstr(r.err_msg,"invalid key"));CHECK(!strcmp(r.req_id,"hdr-401-xyz"));}
            if(i==2){CHECK(!strcmp(r.err_code,"rate_limit"));CHECK(!strcmp(r.req_id,"req_429"));}
            if(i==3){CHECK(!strcmp(r.err_type,"invalid-json"));CHECK(strstr(r.err_msg,"broken"));}
            if(i==4){CHECK(!strcmp(r.err_type,"html-error"));CHECK(!strstr(r.err_msg,"<html"));}
            if(i==5){CHECK(strlen(r.err_msg)<=240);CHECK(strstr(r.err_msg,"begin"));}
            if(i==6){
                CHECK(strstr(detail,"[redacted]"));
                CHECK(!strstr(detail,"SECRET123"));
                CHECK(!strstr(detail,"pass@"));
                CHECK(!strstr(detail,"offline-test"));
            }
            if(i==7){CHECK(!strcmp(r.err_type,"empty"));}
            release(&r);
        }
        display("PASS error responses\n");
        return 0;
    }
    if(strstr(cmd,"--webfetch")) {
        strcpy(task.key,"offline-test");approvals=1;permission=EDIT_FILES;
        Json *args=cJSON_Parse("{\"url\":\"https://example.com/page\"}");
        char *s=tool("deepseek_web_fetch",args);
        display(s);display("\n");
        int ok=s&&strstr(s,"Fetched body")!=NULL;
        free(s);drop(args);return ok?0:1;
    }
    if(strstr(cmd,"--png")) {
        unsigned char dib[40+2*12]={0};
        BITMAPINFOHEADER *bh=(BITMAPINFOHEADER*)dib;
        bh->biSize=40;bh->biWidth=3;bh->biHeight=2;bh->biPlanes=1;bh->biBitCount=24;bh->biCompression=BI_RGB;
        for(int i=40;i<(int)sizeof dib;i++)dib[i]=(unsigned char)(i*7);
        size_t pnglen=0;char err[80]={0};
        unsigned char *png=png_from_dib(dib,sizeof dib,&pnglen,err,sizeof err);
        if(!png){display(err);return 1;}
        char num[48];wsprintfA(num,"PNG bytes=%u\n",(unsigned)pnglen);display(num);
        HANDLE f=CreateFileW(L"test-dib.png",GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL);
        if(f!=INVALID_HANDLE_VALUE){DWORD w=0;WriteFile(f,png,pnglen,&w,NULL);CloseHandle(f);}
        char *u=load_image_data_url(L"test-dib.png",err,sizeof err);
        int ok=u&&!strncmp(u,"data:image/png;base64,",22)&&pnglen>57;
        free(u);free(png);return ok?0:1;
    }
    if(strstr(cmd,"--clipboard")) {
        char err[160]={0};
        char *u=clipboard_image_data_url(err,sizeof err);
        if(!u){display("clipboard error: ");display(err);display("\n");return 1;}
        char num[64];wsprintfA(num,"clipboard data URL bytes=%u\n",(unsigned)strlen(u));display(num);
        int ok=!strncmp(u,"data:image/",11);free(u);return ok?0:1;
    }
    if(strstr(cmd,"--request")) {
        Task t={0};t.tools=1;t.online=1;t.effort=0;
        Json *body=cJSON_CreateObject();direct_options(body,&t);
        Json *msgs=cJSON_CreateArray();message(msgs,"system","You are dsh-winxp.");message(msgs,"user","?");
        put(body,"messages",msgs);
        char *s=cJSON_PrintUnformatted(body);display(s);display("\n");
        free(s);drop(body);return 0;
    }
    CHECK(!allowed(L"..\\priv.txt")&&!allowed(L"C:\\memo.txt")&&!allowed(L"CON.txt"));
    CHECK(!allowed(L"lpt1.md")&&!allowed(L"ok.bat")&&!allowed(L"x.txt:ads.txt"));
    CHECK(!public_ipv4((struct in_addr){.s_addr=htonl(0x7f000001)}));
    CHECK(!public_ipv4((struct in_addr){.s_addr=htonl(0xc0a80001)}));
    CHECK(allowed(L"测试.md"));
    for(int i=0;i<=3;i++){
        Task opt={0};opt.effort=i;opt.pro=1;
        Json *body=cJSON_CreateObject();direct_options(body,&opt);
        CHECK(!get(body,"tools")&&!strcmp(str(get(body,"model")),"deepseek-v4-pro"));
        CHECK(!strcmp(str(get(body,"reasoning_effort")),i?efforts[i]:""));
        CHECK(!strcmp(str(get(get(body,"thinking"),"type")),i?"enabled":"disabled"));drop(body);
    }
    {
        Task proonline={0};proonline.pro=1;proonline.online=1;
        Json *body=cJSON_CreateObject();direct_options(body,&proonline);
        CHECK(!get(body,"tools"));drop(body);
    }
    {
        Task opt={0};opt.tools=1;opt.online=1;
        Json *body=cJSON_CreateObject();direct_options(body,&opt);
        Json *params=get(get(item(get(body,"tools"),0),"function"),"parameters");
        CHECK(cJSON_IsObject(params)&&!get(params,"required"));
        Json *tool_entry;int found_search_files=0,reserved=0;
        cJSON_ArrayForEach(tool_entry,get(body,"tools")){
            const char *name=str(get(get(tool_entry,"function"),"name"));
            if(!strcmp(name,"search_files"))found_search_files=1;
            if(!strcmp(name,"search")||!strcmp(name,"open_page")||!strcmp(name,"find_in_page"))reserved=1;
        }
        CHECK(found_search_files&&!reserved);
        drop(body);
    }
    CHECK(!skill_name("../a",4)&&skill_name("summarize",9));
    char *prompt=_strdup("/skills");CHECK(!expand_skill(&prompt));free(prompt);
    wchar_t *w=wide("你好 XP");char *s=utf(w);
    CHECK(!strcmp(s,"你好 XP"));free(w);free(s);
    Json *args=cJSON_Parse("{\"name\":\"test.txt\"}");
    s=tool("read_file",args);CHECK(!strcmp(s,"Denied by user."));free(s);drop(args);
    if(strstr(cmd,"--files")) {
        approvals=1;
        args=cJSON_Parse("{\"name\":\"笔记.md\",\"text\":\"UTF-8 文件测试\"}");
        s=tool("create_file",args);CHECK(!strcmp(s,"Created."));free(s);
        s=tool("create_file",args);CHECK(strstr(s,"never replaced"));free(s);
        s=tool("read_file",args);CHECK(!strcmp(s,"UTF-8 文件测试"));free(s);
        Json *blank=cJSON_CreateObject();
        s=tool("list_files",blank);CHECK(strstr(s,"笔记.md"));free(s);
        add(args,"old","UTF-8");cJSON_ReplaceItemInObject(args,"text",cJSON_CreateString("本地"));
        permission=READ_ONLY;
        s=tool("edit_file",args);CHECK(strstr(s,"Read-only"));free(s);
        permission=EDIT_FILES;
        s=tool("edit_file",args);CHECK(strstr(s,"Edited."));free(s);
        s=tool("edit_file",args);CHECK(strstr(s,"exactly once"));free(s);
        add(blank,"query","本地");
        s=tool("search_files",blank);CHECK(strstr(s,"本地 文件测试"));free(s);
        s=tool("search",blank);CHECK(strstr(s,"本地 文件测试"));free(s);
        s=tool("recycle_file",args);CHECK(strstr(s,"Recycled"));free(s);drop(args);
        CHECK(!path_for("..\\x.txt",(wchar_t[MAX_PATH]){0},0));
        CHECK(!path_for("x/../x.txt",(wchar_t[MAX_PATH]){0},0));
        add(blank,"name","src");
        s=tool("make_dir",blank);CHECK(strstr(s,"created"));free(s);
        args=cJSON_Parse("{\"name\":\"src/test.c\",\"text\":\"int main(void){}\"}");
        s=tool("create_file",args);CHECK(strstr(s,"Created"));free(s);drop(args);
        {
            Json *g=cJSON_Parse("{\"pattern\":\"src/*.c\"}");
            s=tool("glob",g);CHECK(s&&strstr(s,"src/test.c"));free(s);drop(g);
            Json *nf=cJSON_Parse("{\"name\":\"notes.md\",\"text\":\"note\"}");
            s=tool("create_file",nf);CHECK(strstr(s,"Created"));free(s);drop(nf);
            g=cJSON_Parse("{\"pattern\":\"*.md\"}");
            s=tool("glob",g);CHECK(s&&strstr(s,"notes.md"));free(s);drop(g);
        }
        s=tool("system_info",blank);CHECK(strstr(s,"Windows NT"));display(s);free(s);
        s=tool("list_processes",blank);CHECK(strstr(s,"PID "));free(s);
        add(blank,"command","echo LOCAL_OK && dir /b src");
        s=tool("run_command",blank);CHECK(strstr(s,"disabled"));free(s);
        permission=WITH_SHELL;approvals=0;
        s=tool("run_command",blank);CHECK(strstr(s,"Denied"));free(s);
        approvals=1;
        s=tool("run_command",blank);display(s);CHECK(strstr(s,"LOCAL_OK")&&strstr(s,"test.c"));free(s);
        drop(blank);
        wchar_t temp[MAX_PATH];
        CHECK(GetCurrentDirectoryW(MAX_PATH,temp)>0);
        CHECK(SetEnvironmentVariableW(L"APPDATA",temp));
        recent_files();
        task.history=cJSON_CreateArray();
        message(task.history,"user","问答测试");
        message(task.history,"tool","private tool output");
        message(task.history,"assistant","恢复成功");
        replace_note(&goal,"test-goal");replace_note(&todo,"check");
        CHECK(persist_chat());
        recent_files();
        Json *saved=recall_file(recent[0].path);
        CHECK(cJSON_GetArraySize(saved)==2&&!strcmp(str(get(item(saved,1),"content")),"恢复成功"));
        CHECK(!strcmp(str(get(item(saved,0),"goal")),"test-goal"));
        s=history_query("恢复");CHECK(strstr(s,"恢复成功"));free(s);
        CHECK(save_secret("local-secret-key"));
        {
            char *got=load_secret();CHECK(got&&!strcmp(got,"local-secret-key"));free(got);
            wchar_t kp[MAX_PATH];wsprintfW(kp,L"%s\\apikey.bin",store_dir);
            DWORD kn=0;char *raw=readfile(kp,4096,&kn);int plain=0;
            if(raw)for(DWORD i=0;i+15<=kn;i++)if(!memcmp(raw+i,"local-secret-key",15))plain=1;
            CHECK(raw&&kn>0&&!plain);free(raw);
        }
        permission=AUTO_EDIT;approvals=0;preset=BATCH;
        args=cJSON_Parse("{\"operations\":[{\"op\":\"create_file\",\"name\":\"auto.txt\",\"text\":\"batched\"},{\"op\":\"read_file\",\"name\":\"auto.txt\"}]}");
        s=tool("run_batch",args);CHECK(strstr(s,"batched"));free(s);drop(args);
        args=cJSON_Parse("{\"command\":\"echo TRUSTED\"}");
        s=tool("run_command",args);CHECK(strstr(s,"Denied"));free(s);
        permission=FULL_ACCESS;
        s=tool("job_start",args);CHECK(strstr(s,"Started."));free(s);
        CHECK(WaitForSingleObject(background->thread,5000)==WAIT_OBJECT_0);
        s=tool("job_output",args);CHECK(strstr(s,"TRUSTED")&&strstr(s,"exit=0"));free(s);close_job();
        s=tool("run_command",args);CHECK(strstr(s,"TRUSTED"));free(s);drop(args);
        CHECK(path_for("C:\\test.bat",(wchar_t[MAX_PATH]){0},0));
        CHECK(!path_for("C:\\..\\test.bat",(wchar_t[MAX_PATH]){0},0));
        preset=STANDARD;permission=WITH_SHELL;approvals=1;
        drop(saved);drop(task.history);task.history=NULL;
        {
            static const unsigned char sig[8]={0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a};
            char err[80]={0};
            char *u=image_bytes_to_data_url(sig,8,err,sizeof err);
            CHECK(u&&!strncmp(u,"data:image/png;base64,iVBORw0KGgo=",33));free(u);
            CHECK(savefile(L"workspace\\pic.png","\x89PNG\r\n\x1a\n",CREATE_ALWAYS));
            Json *ia=cJSON_Parse("{\"name\":\"pic.png\"}");
            char *ir=tool("read_image",ia);
            CHECK(ir&&tool_image_pending&&!strncmp(tool_image_pending,"data:image/png;base64,",22));
            free(ir);free(tool_image_pending);tool_image_pending=NULL;drop(ia);
            {
                Task rt={0};rt.tools=1;rt.history=cJSON_CreateArray();rt.prompt="inspect";
                approvals=1;offline_model=scripted_read_image;
                CHECK(turn(&rt)==200);
                offline_model=NULL;drop(rt.history);
            }
            DeleteFileW(L"workspace\\pic.png");
            Json *arr=cJSON_CreateArray(),*um=cJSON_CreateObject();
            add(um,"role","user");
            Json *content=cJSON_CreateArray(),*txt=cJSON_CreateObject();
            add(txt,"type","text");add(txt,"text","看图");push(content,txt);
            Json *img=cJSON_CreateObject();add(img,"type","image_url");
            Json *iu=cJSON_AddObjectToObject(img,"image_url");add(iu,"url","data:image/png;base64,AAAA");
            push(content,img);put(um,"content",content);push(arr,um);
            message(arr,"assistant","看到了");
            Json *pairs=pairs_only(arr);
            const char *pt=str(get(item(pairs,0),"content"));
            CHECK(cJSON_GetArraySize(pairs)==2&&strstr(pt,"看图")&&strstr(pt,"[图片]"));
            CHECK(history_has_images(arr));
            drop(pairs);drop(arr);
            {
                Json *h=cJSON_CreateArray();
                message(h,"user","q");message(h,"tool","x");
                CHECK(history_has_tools(h));drop(h);
            }
            Task it={0};it.history=cJSON_CreateArray();it.prompt="看图";
            it.images[0]=_strdup("data:image/png;base64,AAAA");it.image_count=1;
            offline_model=capture_image;
            CHECK(turn(&it)==200&&it.total_tokens==1239&&it.ctx_tokens==1234&&it.cache_hit==1000);
            offline_model=NULL;free(it.images[0]);drop(it.history);
            Task proimg={0};proimg.pro=1;proimg.prompt="看图";
            proimg.images[0]=_strdup("data:image/png;base64,AAAA");proimg.image_count=1;
            CHECK(turn(&proimg)==-8&&strstr(proimg.error,"Pro"));
            free(proimg.images[0]);
        }
        {
            CreateDirectoryW(L"plugins",NULL);
            CHECK(savefile(L"plugins\\echo.json","{\"name\":\"plugin_echo\",\"description\":\"Echo plugin\",\"fields\":\"text\",\"command\":\"plugins\\\\echo.bat\"}",CREATE_ALWAYS));
            CHECK(savefile(L"plugins\\echo.bat","@echo off\r\necho plugin:%DSH_ARG_text%\r\n",CREATE_ALWAYS));
            approvals=1;permission=WITH_SHELL;
            Json *tb=toolbox(),*entry;int found=0;
            cJSON_ArrayForEach(entry,tb)if(!strcmp(str(get(get(entry,"function"),"name")),"plugin_echo"))found=1;
            CHECK(found);drop(tb);
            Json *pa=cJSON_Parse("{\"text\":\"hello\"}");
            char *ps=tool("plugin_echo",pa);
            CHECK(ps&&strstr(ps,"plugin:hello"));free(ps);drop(pa);
            DeleteFileW(L"plugins\\echo.json");DeleteFileW(L"plugins\\echo.bat");RemoveDirectoryW(L"plugins");
        }
        {
            approvals=1;permission=WITH_SHELL;
            Json *ea=cJSON_CreateObject();
            char *ts=tool("terminal_start",ea);
            CHECK(ts&&strstr(ts,"started"));free(ts);
            Json *sa=cJSON_Parse("{\"text\":\"echo term-ok\"}");
            char *ss=tool("terminal_send",sa);CHECK(ss&&strstr(ss,"Sent"));free(ss);
            Sleep(500);
            char *rs=tool("terminal_read",ea);CHECK(rs&&strstr(rs,"term-ok"));free(rs);
            Json *va=cJSON_Parse("{\"text\":\"set TERM=42\"}");
            char *vs=tool("terminal_send",va);CHECK(vs&&strstr(vs,"Sent"));free(vs);Sleep(300);
            char *vr=tool("terminal_read",ea);free(vr);
            Json *va2=cJSON_Parse("{\"text\":\"echo %TERM%\"}");
            char *vs2=tool("terminal_send",va2);free(vs2);Sleep(500);
            char *vr2=tool("terminal_read",ea);CHECK(vr2&&strstr(vr2,"42"));free(vr2);
            char *st=tool("terminal_stop",ea);CHECK(st&&strstr(st,"stopped"));free(st);
            drop(sa);drop(va);drop(va2);drop(ea);
        }
        {
            char script[600]={0};GetEnvironmentVariableA("DSH_TEST_MCP",script,sizeof script);
            if(*script){
                CreateDirectoryW(L"mcp",NULL);CreateDirectoryW(L"workspace",NULL);
                Json *man=cJSON_CreateObject();add(man,"name","mock");add(man,"command","node");
                Json *arr=cJSON_CreateArray();push(arr,cJSON_CreateString(script));put(man,"args",arr);
                char *ms=cJSON_PrintUnformatted(man);drop(man);
                CHECK(savefile(L"mcp\\mock.json",ms,CREATE_ALWAYS));free(ms);
                approvals=1;permission=WITH_SHELL;
                Json *tb=toolbox(),*entry;int found=0;
                cJSON_ArrayForEach(entry,tb)if(!strcmp(str(get(get(entry,"function"),"name")),"mcp_mock_echo"))found=1;
                CHECK(found);drop(tb);
                Json *ma=cJSON_Parse("{\"text\":\"hello\"}");
                char *mr=tool("mcp_mock_echo",ma);
                CHECK(mr&&strstr(mr,"mcp:hello"));free(mr);drop(ma);
                DeleteFileW(L"mcp\\mock.json");RemoveDirectoryW(L"mcp");
            }
        }
        display("PASS encrypted history\n");
        prompt=_strdup("/summary 任务");
        CHECK(expand_skill(&prompt)&&strstr(prompt,"任务")&&strstr(prompt,"Skill instructions:")&&!strstr(prompt,"description:"));
        free(prompt);
        Task t={0};t.tools=1;t.history=cJSON_CreateArray();t.prompt="Test locally";
        offline_model=scripted_agent;
        CHECK(turn(&t)==200&&steps==5);
        offline_model=NULL;drop(t.history);
        Task restored={0};restored.tools=1;restored.history=cJSON_CreateArray();restored.prompt="next";
        message(restored.history,"user","old");message(restored.history,"assistant","old answer");
        capture_reasoning=1;offline_model=capture_agent;
        CHECK(turn(&restored)==200&&capture_reasoning);
        offline_model=NULL;drop(restored.history);
        display("\nPASS local agent loop (synthetic model)\n");
        approvals=0;
        display("PASS files & skill\n");
    }
    Reply r={0};
    const char *p=": hello\r\n\r\ndata: {\"choices\":[{\"delta\":{\"content\":\"\\u4f60好\"}}]}\r\n\r\ndata: [DONE]\n";
    int n=0;
    while(*p) n=event_byte(&r,(unsigned char)*p++);
    CHECK(n==1&&!strcmp(r.text.s,"你好"));release(&r);
    {
        Reply u={0};
        const char *ev="data: {\"choices\":[{\"delta\":{\"content\":\"x\"}}],\"usage\":{\"prompt_tokens\":123,\"completion_tokens\":45,\"total_tokens\":168,\"prompt_cache_hit_tokens\":100}}\n\ndata: [DONE]\n";
        n=0;while(*ev)n=event_byte(&u,(unsigned char)*ev++);
        CHECK(n==1&&u.prompt_tokens==123&&u.completion_tokens==45&&u.tokens==168&&u.cache_hit==100);
        release(&u);
    }
    api_parse_url("https://example.com:8443/v1/");
    CHECK(!strcmp(api_host,"example.com")&&api_port==8443&&!strcmp(api_prefix,"/v1"));
    api_parse_url("https://api.deepseek.com");
    CHECK(!strcmp(api_host,"api.deepseek.com")&&api_port==443&&!api_prefix[0]);
    stop_request();CHECK(cancelled);cancelled=0;
    display("\nPASS offline\n");
    if(!strstr(cmd,"--agent")&&!strstr(cmd,"--acp")&&!strstr(cmd,"--badca")) return 0;
    task.history=cJSON_CreateArray();
    task.bridge=!strstr(cmd,"--agent");
    task.tools=!task.bridge;
    task.online=1;task.effort=3;
    strcpy(task.key,task.bridge?"0123456789abcdef0123456789abcdef":"offline-test");
    strcpy(task.host,strstr(cmd,"--badca")?"127.0.0.1":"localhost");
    strcpy(task.session,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    task.prompt="你好 XP";
    int code=turn(&task);
    char msg[64];wsprintfA(msg,"\nstatus=%d\n",code);display(msg);
    if(strstr(cmd,"--badca")) return code==-1056?0:1;
    CHECK(code==200);
    if(!task.bridge) CHECK(cJSON_GetArraySize(task.history)==4);
    task.prompt="第二轮";CHECK(turn(&task)==200);
    drop(task.history);
    display("\nPASS two turns\n");
    return 0;
}
