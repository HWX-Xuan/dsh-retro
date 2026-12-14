/* A small, explicit subset of DSH's filesystem skills. No script execution. */
static int skill_name(const char *s,size_t n) {
    return n>0&&n<=64&&strspn(s,"abcdefghijklmnopqrstuvwxyz0123456789-")==n&&s[0]!='-'&&s[n-1]!='-';
}
static int skill_path(const char *name,wchar_t *path) {
    if(!skill_name(name,strlen(name))) return 0;
    wchar_t *w=wide(name);
    wsprintfW(path,L"skills\\%s",w);free(w);
    DWORD f=GetFileAttributesW(path);
    if((GetFileAttributesW(L"skills")&FILE_ATTRIBUTE_REPARSE_POINT)||
       (f&FILE_ATTRIBUTE_REPARSE_POINT)||!(f&FILE_ATTRIBUTE_DIRECTORY)) return 0;
    lstrcatW(path,L"\\SKILL.md");
    return !(GetFileAttributesW(path)&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY));
}
static void skills_list(void) {
    display("\n本地技能  /  输入 /名称 和任务\n");
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(L"skills\\*",&fd);
    int count=0;
    if(h!=INVALID_HANDLE_VALUE) {
        do {
            char *name=utf(fd.cFileName);
            wchar_t path[128];
            if(skill_path(name,path)) {display("  /");display(name);display("\n");count++;}
            free(name);
        } while(count<100&&FindNextFileW(h,&fd));
        FindClose(h);
    }
    if(!count) display("未发现 skills\\名称\\SKILL.md\n");
}
static int expand_skill(char **prompt) {
    char *p=*prompt;
    if(*p!='/') return 1;
    if(!strcmp(p,"/skills")) {skills_list();return 0;}
    size_t n=strcspn(p+1," \r\n\t");
    if(!n||n>64) return 1;
    char name[65]={0};memcpy(name,p+1,n);
    wchar_t path[128],question[320];
    if(!skill_path(name,path)) return 1;
    DWORD size=0;
    char *s=readfile(path,32768,&size);
    if(!s||!size||strlen(s)!=size) {free(s);display("\n技能文件无效或超过 32 KiB。\n");return 0;}
    wsprintfW(question,L"将以下技能文本附加到本次请求？\n%s\n\n仅加载可信来源。文本也会进入已保存的对话。",path);
    if(!confirm(question)) {free(s);return 0;}
    char *body=s;
    if(!strncmp(body,"\xef\xbb\xbf",3)) body+=3;
    if(!strncmp(body,"---\n",4)||!strncmp(body,"---\r\n",5)) {
        char *end=strstr(body,"\n---");
        if(end&&strchr(end+4,'\n')) body=strchr(end+4,'\n')+1;
    }
    Buffer b={0};
    int ok=append(&b,"Skill instructions:\n")&&append(&b,body)&&append(&b,"\n\nTask:\n")&&append(&b,p+n+1);
    free(s);
    if(!ok){free(b.s);return 0;}
    free(p);*prompt=b.s;
    return 1;
}
