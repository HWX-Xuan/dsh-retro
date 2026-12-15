#include <shellapi.h>
#include <stdio.h>
#include "sessions.h"
static void display(const char *s){
    DWORD n;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,strlen(s),&n,NULL);
}
static void display_reasoning(const char *s){display(s);}
static void end_reasoning(void){}
/* Headless never waits for an interactive approval. */
static int confirm(const wchar_t *q){(void)q;return 0;}
static int usage(int code){
    display("dsh-winxp 0.3.0-preview\n"
        "dsh [--profile headless] [--pro] [--effort off|low|high|max] [--online]\n"
        "    [--workspace DIR [--edit|--full-access]] [--batch] [--image FILE]\n"
        "    [--session FILE] \"prompt\"\n"
        "dsh --tls | --sys | --skills | --version\n"
        "Set DEEPSEEK_API_KEY in the environment. Output: UTF-8.\n"
        "Optional: DEEPSEEK_BASE_URL=https://host[:port][/prefix], DSH_MODEL, DSH_MODEL_PRO.\n"
        "Default chat; --workspace grants read access; --edit grants workspace changes.\n"
        "--full-access allows arbitrary commands and file changes without confirmation.\n");
    return code;
}
static int run(void){
    int argc=0;
    wchar_t **argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv||argc==1)return usage(0);
    wchar_t session_path[MAX_PATH]={0};
    permission=READ_ONLY;task.effort=1;remember=0;
    for(int i=1;i<argc;i++){
        wchar_t *a=argv[i];
        if(!wcscmp(a,L"--version")){display("0.3.0-preview\n");return 0;}
        if(!wcscmp(a,L"--help")||!wcscmp(a,L"-h"))return usage(0);
        if(!wcscmp(a,L"--sys")){char *s=system_info(0);display(s);free(s);return 0;}
        if(!wcscmp(a,L"--skills")){skills_list();return 0;}
        if(!wcscmp(a,L"--tls")){diagnosing=1;return post("api.deepseek.com",0,"","",NULL)==200?0:1;}
        if(!wcscmp(a,L"--profile")&&i+1<argc&&!wcscmp(argv[i+1],L"headless")){i++;continue;}
        if(!wcscmp(a,L"--pro"))task.pro=1;
        else if(!wcscmp(a,L"--online"))task.online=1;
        else if(!wcscmp(a,L"--edit"))permission=AUTO_EDIT;
        else if(!wcscmp(a,L"--full-access"))permission=FULL_ACCESS;
        else if(!wcscmp(a,L"--batch"))preset=BATCH;
        else if(!wcscmp(a,L"--effort")&&i+1<argc){
            char *level=utf(argv[++i]);int n=0;
            while(n<4&&strcmp(level,efforts[n]))n++;
            free(level);if(n>=4)return usage(2);
            task.effort=n;
        }else if(!wcscmp(a,L"--workspace")&&i+1<argc){
            DWORD n=GetFullPathNameW(argv[++i],MAX_PATH,root,NULL);
            if(n<=3||n>202||root[1]!=':'||!safe_dir(root))return usage(2);
            task.tools=1;read_granted=1;
        }else if(!wcscmp(a,L"--image")&&i+1<argc){
            if(task.image_count>=MAX_IMAGES)return usage(2);
            char err[160]={0};
            char *u=load_image_data_url(argv[++i],err,sizeof err);
            if(!u){display("Image error: ");display(err);display("\n");return 2;}
            task.images[task.image_count++]=u;
        }else if(!wcscmp(a,L"--session")&&i+1<argc){
            if(!GetFullPathNameW(argv[++i],MAX_PATH,session_path,NULL))return usage(2);
        }else if(i==argc-1&&*a&&*a!='-')task.prompt=utf(a);
        else return usage(2);
    }
    LocalFree(argv);
    if(!task.prompt||(!task.tools&&(permission!=READ_ONLY||preset!=STANDARD)))return usage(2);
    if(task.online&&task.pro){display("Pro model does not support server web tools; --online ignored.\n");task.online=0;}
    DWORD n=GetEnvironmentVariableA("DEEPSEEK_API_KEY",task.key,sizeof task.key);
    SetEnvironmentVariableA("DEEPSEEK_API_KEY",NULL);
    if(!n||n>512){display("Missing or invalid DEEPSEEK_API_KEY\n");return 2;}
    task.history=cJSON_CreateArray();
    if(session_path[0]){
        Json *saved=recall_file(session_path);
        if(!saved){display("Invalid or unreadable encrypted session file.\n");return 2;}
        drop(task.history);task.history=saved;
    }
    int code=turn(&task);SecureZeroMemory(task.key,sizeof task.key);
    drop(task.history);free(task.prompt);display("\n");
    if(code!=200){
        char s[60];wsprintfA(s,"Request failed (%d)\n",code);display(s);
        if(task.error[0]){display(task.error);display("\n");}
        return 1;
    }
    return 0;
}
