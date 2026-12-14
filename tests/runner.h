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
static int run(void) {
    char *cmd=GetCommandLineA();
    if(strstr(cmd,"--web")) {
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
    CHECK(!allowed(L"..\\priv.txt")&&!allowed(L"C:\\memo.txt")&&!allowed(L"CON.txt"));
    CHECK(!allowed(L"lpt1.md")&&!allowed(L"ok.bat")&&!allowed(L"x.txt:ads.txt"));
    CHECK(!public_ipv4((struct in_addr){.s_addr=htonl(0x7f000001)}));
    CHECK(!public_ipv4((struct in_addr){.s_addr=htonl(0xc0a80001)}));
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
        Json *blank=cJSON_CreateObject();
        s=tool("list_files",blank);CHECK(strstr(s,"笔记.md"));free(s);
        add(args,"old","UTF-8");cJSON_ReplaceItemInObject(args,"text",cJSON_CreateString("本地"));
        permission=READ_ONLY;
        s=tool("edit_file",args);CHECK(strstr(s,"Read-only"));free(s);
        permission=EDIT_FILES;
        s=tool("edit_file",args);CHECK(strstr(s,"Edited."));free(s);
        s=tool("edit_file",args);CHECK(strstr(s,"exactly once"));free(s);
        add(blank,"query","本地");
        s=tool("search",blank);CHECK(strstr(s,"本地 文件测试"));free(s);
        s=tool("recycle_file",args);CHECK(strstr(s,"Recycled"));free(s);drop(args);
        CHECK(!path_for("..\\x.txt",(wchar_t[MAX_PATH]){0},0));
        CHECK(!path_for("x/../x.txt",(wchar_t[MAX_PATH]){0},0));
        add(blank,"name","src");
        s=tool("make_dir",blank);CHECK(strstr(s,"created"));free(s);
        args=cJSON_Parse("{\"name\":\"src/test.c\",\"text\":\"int main(void){}\"}");
        s=tool("create_file",args);CHECK(strstr(s,"Created"));free(s);drop(args);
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
        CHECK(persist_chat());
        recent_files();
        Json *saved=recall_file(recent[0].path);
        CHECK(cJSON_GetArraySize(saved)==2&&!strcmp(str(get(item(saved,1),"content")),"恢复成功"));
        drop(saved);drop(task.history);task.history=NULL;
        display("PASS encrypted history\n");
        prompt=_strdup("/summary 任务");
        CHECK(expand_skill(&prompt)&&strstr(prompt,"任务")&&strstr(prompt,"Skill instructions:")&&!strstr(prompt,"description:"));
        free(prompt);
        Task t={0};t.tools=1;t.history=cJSON_CreateArray();t.prompt="Test locally";
        offline_model=scripted_agent;
        CHECK(turn(&t)==200&&steps==5);
        offline_model=NULL;drop(t.history);
        display("\nPASS local agent loop (synthetic model)\n");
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
