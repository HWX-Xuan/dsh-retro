static int approvals;
static void display(const char *s) {
    DWORD n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,strlen(s),&n,NULL);
}
static int confirm(const wchar_t *t){(void)t;return approvals;}
#define CHECK(x) do{if(!(x)){display("FAIL " #x "\n");return 1;}}while(0)
static int run(void) {
    char *cmd=GetCommandLineA();
    if(strstr(cmd,"--probe")) {
        Reply r={0};
        int code=post("api.deepseek.com",0,"invalid","{}",&r);
        char s[64];wsprintfA(s,"HTTP status %d\n",code);display(s);
        release(&r);
        return code==401?0:1;
    }
    CHECK(!allowed(L"..\\priv.txt")&&!allowed(L"C:\\memo.txt")&&!allowed(L"CON.txt"));
    CHECK(!allowed(L"lpt1.md")&&!allowed(L"ok.bat")&&!allowed(L"x.txt:ads.txt"));
    CHECK(allowed(L"测试.md"));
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
        s=tool("list_files",args);CHECK(strstr(s,"笔记.md"));free(s);drop(args);
        prompt=_strdup("/summary 任务");
        CHECK(expand_skill(&prompt)&&strstr(prompt,"任务")&&strstr(prompt,"Skill instructions:")&&!strstr(prompt,"description:"));
        free(prompt);
        approvals=0;
        display("PASS files & skill\n");
    }
    Reply r={0};
    const char *p=": hello\r\n\r\ndata: {\"choices\":[{\"delta\":{\"content\":\"\\u4f60好\"}}]}\r\n\r\ndata: [DONE]\n";
    int n=0;
    while(*p) n=event_byte(&r,(unsigned char)*p++);
    CHECK(n==1&&!strcmp(r.text.s,"你好"));release(&r);
    stop_request();CHECK(cancelled);cancelled=0;
    display("\nPASS offline\n");
    if(!strstr(cmd,"--agent")&&!strstr(cmd,"--acp")&&!strstr(cmd,"--badca")) return 0;
    task.history=cJSON_CreateArray();
    task.bridge=!strstr(cmd,"--agent");
    task.tools=!task.bridge;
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
