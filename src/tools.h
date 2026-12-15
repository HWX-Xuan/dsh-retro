#include "workspace.h"
#include "web.h"
static Buffer timeline;
static int steps;
static char *tool_image_pending;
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
    Json *required=cJSON_CreateArray();
    int required_count=0;
    while(*fields) {
        int optional=*fields=='?'; if(optional)fields++;
        char field[48]={0};size_t len=strcspn(fields,",");memcpy(field,fields,len);
        fieldspec=cJSON_AddObjectToObject(props,field);
        if(!strcmp(field,"operations")){
            add(fieldspec,"type","array");
            Json *it=cJSON_AddObjectToObject(fieldspec,"items");add(it,"type","object");
            Json *props=cJSON_AddObjectToObject(it,"properties");
            const char *keys[]={"op","name","old","text","command","query",NULL};
            for(int i=0;keys[i];i++)add(cJSON_AddObjectToObject(props,keys[i]),"type","string");
            push(cJSON_AddArrayToObject(it,"required"),cJSON_CreateString("op"));
        }else add(fieldspec,"type",(!strcmp(field,"start")||!strcmp(field,"minutes"))?"integer":"string");
        if(!optional){push(required,cJSON_CreateString(field));required_count++;}
        fields+=len;if(*fields)fields++;
    }
    if(required_count)put(params,"required",required);else drop(required);
}
#include "mcp.h"
#include "plugins.h"
#include "workflow.h"
static Json *toolbox(void) {
    Json *t=cJSON_CreateArray();
    if(preset!=MINIMAL){
    define_tool(t,"get_goal","Read this session's goal and todo list.","");
    define_tool(t,"update_goal","Create or replace the goal at user request. Empty clears.","text");
    define_tool(t,"todo_write","Replace task checklist with progress, as Markdown.","text");
    define_tool(t,"ask_user_question","Ask the user a yes/no question. Cannot grant permissions.","text");
    define_tool(t,"skill","List installed skills, or load an installed SKILL.md by name.","?name");
    define_tool(t,"session_query","Search recent local chat history with consent.","query");
    define_tool(t,"subagent","Get one independent model review of supplied text. No tools or previous context. Additional request.","text");
#ifndef CLI
    define_tool(t,"remind","Set or replace one local reminder in minutes while app is open.","minutes,text");
#endif
    if(preset==BATCH)define_tool(t,"run_batch","Run up to 12 sequential file or command tools. Each object holds op and its normal fields. No rollback.","operations");
    if(preset==CREATOR)define_tool(t,"inspect_tools","Inspect installed native tool schemas to design skills.","");
    define_tool(t,"plan","Set a short numbered plan for multi-step work. Update progress as you go.","text");
    define_tool(t,"fetch_url","Fetch a public HTTPS text document without API credentials. No redirects.","url");
    define_tool(t,"deepseek_web_fetch","Fetch one web page as Markdown through DeepSeek Fetch API. Costs money per successful request; asks for confirmation.","url");
    define_tool(t,"system_info","Local Windows version, CPU count, memory and date.","");
    define_tool(t,"list_processes","List running processes and PIDs on this PC.","");
    }
    define_tool(t,"list_files","List a workspace directory; name is a relative path, default root.","?name");
    define_tool(t,"glob","List workspace paths matching a wildcard pattern. Supports * and ?; paths use /.","pattern");
    define_tool(t,"search_files","Search file names and text recursively for an exact case-sensitive substring.","query,?name");
    define_tool(t,"read_file","Read text up to 512 KiB by relative path. Optional start is a 1-based line.","name,?start");
    define_tool(t,"read_image","Read an image file from the workspace for visual analysis (Flash model only; PNG, JPEG, GIF, WebP).","name");
    if(permission>=EDIT_FILES) {
        define_tool(t,"make_dir","Create one workspace subdirectory, parent must exist.","name");
        define_tool(t,"create_file","Create new UTF-8 text/source file, parent must exist.","name,text");
        define_tool(t,"edit_file","Replace the unique exact old substring with text in a UTF-8 file, with backup.","name,old,text");
        define_tool(t,"recycle_file","Move a text file to .dsh-backups. Use only when the user asks to remove it.","name");
    }
    if(permission>=WITH_SHELL&&preset!=MINIMAL){
        define_tool(t,"job_start","Start one background cmd job (10 minutes). Replaces finished output.","command");
        define_tool(t,"job_output","Check status and first 32 KiB of output.","");
        define_tool(t,"job_stop","Stop the background job tree and return output.","");
    }
    if(permission>=WITH_SHELL)define_tool(t,"run_command","Run one local Windows cmd command in the workspace using current account privileges. 120s, no interaction.","command");
    if(permission>=WITH_SHELL){
        define_tool(t,"terminal_start","Start one persistent cmd.exe session in the workspace for interactive commands.","");
        define_tool(t,"terminal_send","Send one line to the persistent terminal. Each input is confirmed.","text");
        define_tool(t,"terminal_read","Read new output from the persistent terminal.","");
        define_tool(t,"terminal_stop","Stop the persistent terminal and return remaining output.","");
    }
    if(preset!=MINIMAL&&permission>=WITH_SHELL){
        mcp_load(root);
        for(int i=0;i<mcp_tool_count;i++)mcp_define_tool(t,mcp_names[i],mcp_desc[i],mcp_schema[i]);
    }
    if(preset!=MINIMAL)plugin_load(t);
    return t;
}
static char *tool(const char *op,Json *args) {
    const char *name=str(get(args,"name")),*query=str(get(args,"query"));
    if(cancelled)return _strdup("Cancelled.");
    char *extra=workflow(op,args);
    if(extra)return extra;
    if(!strcmp(op,"plan"))return _strdup("Plan recorded.");
    if(!strcmp(op,"fetch_url"))return fetch_url(str(get(args,"url")));
    if(!strcmp(op,"deepseek_web_fetch")){
        if(permission!=FULL_ACCESS&&!confirm(L"调用 DeepSeek Fetch API 抓取网页？\n\n成功请求按每 1000 次 5 元计费（约 0.005 元/次），从 API 余额扣减；失败请求不计费。\n\n确认调用？"))return _strdup("Denied by user.");
        if(cancelled)return _strdup("Cancelled.");
        return deepseek_web_fetch(str(get(args,"url")),task.key);
    }
    if(!strcmp(op,"system_info")||!strcmp(op,"list_processes")) {
        int proc=!strcmp(op,"list_processes");
        if(permission<AUTO_EDIT&&!confirm(proc?L"允许查询进程名称和 PID 并发送给模型？":L"允许将本机系统版本、处理器数量、可用内存和时间发送给模型？"))return _strdup("Denied by user.");
        return system_info(proc);
    }
    int list=!strcmp(op,"list_files"),search=!strcmp(op,"search_files")||!strcmp(op,"search"),read=!strcmp(op,"read_file"),img=!strcmp(op,"read_image"),mkdir=!strcmp(op,"make_dir");
    if(!lstrcmpW(root,L"workspace"))CreateDirectoryW(root,NULL);
    if(!safe_dir(root)||lstrlenW(root)>202)return _strdup("Select a writable workspace with a shorter path.");
    if(!strcmp(op,"glob")){
        const char *pattern=str(get(args,"pattern"));
        if(!*pattern)return _strdup("Expected a non-empty wildcard pattern.");
        if(permission<AUTO_EDIT&&!read_granted){
            wchar_t question[600];
            wsprintfW(question,L"允许本轮读取工作区？\n\n%s\n\n本轮可列出文件和读取图片，结果会发给模型。仅选择可信且不含机密的目录。",root);
            if(!confirm(question)||cancelled)return _strdup("Denied by user.");
            read_granted=1;
        }
        Buffer b={0};int budget=1200;
        glob_explore(root,"",pattern,&b,0,&budget);
        if(budget<0||b.len>24000)append(&b,"\n[truncated]");
        return b.s?b.s:_strdup("No matches.");
    }
    if(!strcmp(op,"job_output")||!strcmp(op,"job_stop"))return permission>=WITH_SHELL?job_report(!strcmp(op,"job_stop")):_strdup("Shell disabled.");
    if(!strcmp(op,"run_command")||!strcmp(op,"job_start"))return permission>=WITH_SHELL?launch_command(root,str(get(args,"command")),!strcmp(op,"job_start")):_strdup("Shell disabled.");
    if(!strcmp(op,"terminal_start"))return permission>=WITH_SHELL?terminal_start(root):_strdup("Shell disabled.");
    if(!strcmp(op,"terminal_send"))return permission>=WITH_SHELL?terminal_send(str(get(args,"text"))):_strdup("Shell disabled.");
    if(!strcmp(op,"terminal_read"))return permission>=WITH_SHELL?terminal_read():_strdup("Shell disabled.");
    if(!strcmp(op,"terminal_stop"))return permission>=WITH_SHELL?terminal_stop():_strdup("Shell disabled.");
    if(!list&&!read&&!search&&!img&&!mkdir&&strcmp(op,"edit_file")&&strcmp(op,"create_file")&&strcmp(op,"recycle_file")) {
        char *mcp=mcp_call(op,args);
        if(mcp)return mcp;
        char *plugin=plugin_call(op,args);
        return plugin?plugin:_strdup("Unknown tool.");
    }
    wchar_t path[MAX_PATH];
    if(!path_for(name,path,list||search||mkdir)||(mkdir&&(!*name||!strcmp(name,"."))))return _strdup("Unsupported tool, path or size.");
    if(list||search||read||img){
        if(permission<AUTO_EDIT&&!read_granted){
            wchar_t question[600];
            wsprintfW(question,L"允许本轮读取工作区？\n\n%s\n\n本轮可列出文件、搜索和读取文本，结果会发给模型。仅选择可信且不含机密的目录。",root);
            if(!confirm(question)||cancelled)return _strdup("Denied by user.");
            read_granted=1;
        }
        if(read)return read_page(path,args);
        if(img){
            if(task.pro)return _strdup("Pro 模型不支持图片输入，请切换到 Flash。");
            DWORD size=0;char *raw=readfile(path,MAX_IMAGE_RAW,&size);
            if(!raw||!size){free(raw);return _strdup("Image unreadable, empty, or larger than 8 MiB.");}
            char err[160]={0};
            char *url=image_bytes_to_data_url((const unsigned char*)raw,size,err,sizeof err);
            free(raw);
            if(!url)return _strdup(err);
            free(tool_image_pending);tool_image_pending=url;
            char result[320];wsprintfA(result,"Image attached for analysis: %.200s (%lu bytes).",name,(unsigned long)size);
            return _strdup(result);
        }
        if(!safe_dir(path)||(search&&!*query))return _strdup("Expected directory and non-empty query.");
        Buffer b={0};int budget=search?500:1200;
        explore(path,"",search?query:NULL,&b,0,&budget);
        if(budget<0||b.len>24000)append(&b,"\n[truncated]");
        return b.s?b.s:_strdup("No entries.");
    }
    return permission>=EDIT_FILES?change(path,op,args):_strdup("Read-only mode.");
}
