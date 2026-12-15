/* Conversation state lives independently of model history and command permissions. */
static char *goal,*todo;
static void replace_note(char **slot,const char *text){
    free(*slot);*slot=*text&&strlen(text)<=4096?_strdup(text):NULL;
}
static char *history_query(const char *q);
static char *second_opinion(const char *prompt);
static char *tool(const char *op,Json *args);
static Json *toolbox(void);
static int delayed;
static DWORD reminder_at;
static char reminder[512];
static char *skill_info(const char *name){
    if(*name){
        wchar_t path[128];
        if(!skill_path(name,path))return _strdup("Unknown skill.");
        char *s=readfile(path,32768,NULL);
        return s?s:_strdup("Could not read skill.");
    }
    WIN32_FIND_DATAW fd;Buffer b={0};
    HANDLE h=FindFirstFileW(L"skills\\*",&fd);
    if(h!=INVALID_HANDLE_VALUE){
        do {
            wchar_t path[128];char *s=utf(fd.cFileName);
            if(skill_path(s,path)){append(&b,s);append(&b,"\n");}
            free(s);
        }while(b.len<4096&&FindNextFileW(h,&fd));
        FindClose(h);
    }
    return b.s?b.s:_strdup("No skills installed.");
}
static char *batch(Json *args){
    Json *a=get(args,"operations"),*it;
    if(!cJSON_IsArray(a)||!a->child||cJSON_GetArraySize(a)>12)return _strdup("Expected 1 to 12 operations.");
    Buffer out={0};
    cJSON_ArrayForEach(it,a){
        const char *op=str(get(it,"op"));
        if(cancelled||out.len>40000){append(&out,"[stopped]\n");break;}
        if(strcmp(op,"list_files")&&strcmp(op,"search_files")&&strcmp(op,"search")&&strcmp(op,"read_file")&&strcmp(op,"make_dir")&&
           strcmp(op,"create_file")&&strcmp(op,"edit_file")&&strcmp(op,"run_command")){
            append(&out,"Unsupported operation. Stopped.");break;
        }
        char *s=tool(op,it);
        append(&out,op);append(&out,"\n");append(&out,s);append(&out,"\n");
        int denied=!strcmp(s,"Denied by user.");free(s);
        if(denied)break;
    }
    return out.s?out.s:_strdup("Stopped.");
}
static char *workflow(const char *op,Json *args){
    const char *text=str(get(args,"text"));
    if(!strcmp(op,"get_goal")){
        Buffer b={0};append(&b,"Goal: ");append(&b,goal?goal:"");append(&b,"\nTodo: ");append(&b,todo?todo:"");return b.s;
    }
    if(!strcmp(op,"create_goal")||!strcmp(op,"update_goal")||!strcmp(op,"todo_write")){
        if(strlen(text)>4096||!cJSON_IsString(get(args,"text")))return _strdup("Expected text up to 4096 bytes.");
        replace_note(!strcmp(op,"todo_write")?&todo:&goal,text);
        return _strdup("Saved in this session.");
    }
    if(!strcmp(op,"ask_user_question")){
        if(!*text||strlen(text)>1200)return _strdup("Ask one short yes/no question.");
        wchar_t *q=wide(text),prompt[1500];lstrcpyW(prompt,L"模型提问（不会更改权限）\n\n");lstrcatW(prompt,q);free(q);
        return _strdup(confirm(prompt)?"Yes.":"No.");
    }
    if(!strcmp(op,"remind")){
        Json *mins=get(args,"minutes");
        if(!cJSON_IsNumber(mins)||mins->valueint<1||mins->valueint>10080||!*text||strlen(text)>=sizeof reminder)
            return _strdup("Specify 1 to 10080 minutes and a short reminder.");
        reminder_at=GetTickCount()+60000UL*mins->valueint;strcpy(reminder,text);delayed=1;
        return _strdup("Reminder scheduled while the app stays open.");
    }
    if(!strcmp(op,"skill"))return skill_info(str(get(args,"name")));
    if(!strcmp(op,"session_query"))return history_query(str(get(args,"query")));
    if(!strcmp(op,"subagent"))return second_opinion(text);
    if(!strcmp(op,"run_batch")&&preset==BATCH)return batch(args);
    if(!strcmp(op,"inspect_tools")&&preset==CREATOR){
        Json *t=toolbox();char *s=cJSON_PrintUnformatted(t);drop(t);return s;
    }
    return NULL;
}
