#include "workspace.h"
#include "web.h"
static Buffer timeline;
static int steps;
static void trace_line(const char *s) {
    if(timeline.len<180000) {append(&timeline,s);append(&timeline,"\n");}
}
static void trace_preview(const char *result){
    if(strlen(result)<1800)trace_line(result);
    else {
        char text[1810];
        memcpy(text,result,1800);
        int n=1800;while(n&&(result[n]&0xc0)==0x80)n--;
        strcpy(text+n," ...");trace_line(text);
    }
    trace_line("");
}
static void define_tool(Json *tools,const char *name,const char *desc,const char *fields) {
    Json *call=cJSON_CreateObject(),*fieldspec;
    push(tools,call);add(call,"type","function");
    Json *fn=cJSON_AddObjectToObject(call,"function");
    add(fn,"name",name);add(fn,"description",desc);
    Json *params=cJSON_AddObjectToObject(fn,"parameters");
    add(params,"type","object");Json *props=cJSON_AddObjectToObject(params,"properties");
    Json *required=cJSON_AddArrayToObject(params,"required");
    while(*fields) {
        int optional=*fields=='?'; if(optional)fields++;
        char field[48]={0};size_t len=strcspn(fields,",");memcpy(field,fields,len);
        fieldspec=cJSON_AddObjectToObject(props,field);
        add(fieldspec,"type",!strcmp(field,"start")?"integer":"string");
        if(!optional)push(required,cJSON_CreateString(field));
        fields+=len;if(*fields)fields++;
    }
}
static Json *toolbox(void) {
    Json *t=cJSON_CreateArray();
    define_tool(t,"plan","Set a short numbered plan for multi-step work. Update progress as you go.","text");
    define_tool(t,"fetch_url","Fetch a public HTTPS text document with explicit permission. Use only when asked. No redirects.","url");
    define_tool(t,"system_info","Local Windows version, CPU count, memory and date.","");
    define_tool(t,"list_processes","List running processes and PIDs on this PC.","");
    define_tool(t,"list_files","List a workspace directory; name is a relative path, default root.","?name");
    define_tool(t,"search","Search file names and text recursively for an exact case-sensitive substring.","query,?name");
    define_tool(t,"read_file","Read text up to 512 KiB by relative path. Optional start is a 1-based line.","name,?start");
    if(permission>=EDIT_FILES) {
        define_tool(t,"make_dir","Create one workspace subdirectory, parent must exist.","name");
        define_tool(t,"create_file","Create new UTF-8 text/source file, parent must exist.","name,text");
        define_tool(t,"edit_file","Replace the unique exact old substring with text in a UTF-8 file, with backup.","name,old,text");
        define_tool(t,"recycle_file","Move a text file to .dsh-backups. Use only when the user asks to remove it.","name");
    }
    if(permission==WITH_SHELL)define_tool(t,"run_command","Run one local Windows cmd command in the workspace with user approval. 30s, no interaction.","command");
    return t;
}
static char *tool(const char *op,Json *args) {
    const char *name=str(get(args,"name")),*query=str(get(args,"query"));
    if(!strcmp(op,"plan"))return _strdup("Plan recorded.");
    if(!strcmp(op,"fetch_url"))return fetch_url(str(get(args,"url")));
    if(!strcmp(op,"system_info")||!strcmp(op,"list_processes")) {
        int proc=!strcmp(op,"list_processes");
        if(!confirm(proc?L"允许查询进程名称和 PID 并发送给模型？":L"允许将本机系统版本、处理器数量、可用内存和时间发送给模型？"))return _strdup("Denied by user.");
        return system_info(proc);
    }
    int list=!strcmp(op,"list_files"),search=!strcmp(op,"search"),read=!strcmp(op,"read_file"),mkdir=!strcmp(op,"make_dir");
    if(!lstrcmpW(root,L"workspace"))CreateDirectoryW(root,NULL);
    if(!safe_dir(root)||lstrlenW(root)>202)return _strdup("Select a writable workspace with a shorter path.");
    if(!strcmp(op,"run_command"))return permission==WITH_SHELL?run_command(root,str(get(args,"command"))):_strdup("Shell disabled.");
    if(!list&&!read&&!search&&!mkdir&&strcmp(op,"edit_file")&&strcmp(op,"create_file")&&strcmp(op,"recycle_file"))
        return _strdup("Unknown tool.");
    wchar_t path[MAX_PATH];
    if(!path_for(name,path,list||search||mkdir)||(mkdir&&(!*name||!strcmp(name,"."))))return _strdup("Unsupported tool, path or size.");
    if(list||search||read){
        if(!read_granted){
            wchar_t question[600];
            wsprintfW(question,L"允许本轮读取工作区？\n\n%s\n\n本轮可列出文件、搜索和读取文本，结果会发给模型。仅选择可信且不含机密的目录。",root);
            if(!confirm(question)||cancelled)return _strdup("Denied by user.");
            read_granted=1;
        }
        if(read)return read_page(path,args);
        if(!safe_dir(path)||(search&&!*query))return _strdup("Expected directory and non-empty query.");
        Buffer b={0};int budget=search?500:1200;
        explore(path,"",search?query:NULL,&b,0,&budget);
        if(budget<0||b.len>24000)append(&b,"\n[truncated]");
        return b.s?b.s:_strdup("No entries.");
    }
    return permission>=EDIT_FILES?change(path,op,args):_strdup("Read-only mode.");
}
