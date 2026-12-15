#define MAX_TEXT (512*1024)
enum {READ_ONLY, EDIT_FILES, WITH_SHELL, AUTO_EDIT, FULL_ACCESS};
static int permission=EDIT_FILES,read_granted;
enum {STANDARD, BATCH, MINIMAL, CREATOR};
static int preset;
#include "command.h"
#include "terminal.h"
static wchar_t root[MAX_PATH]=L"workspace";
static int safe_dir(const wchar_t *path) {
    DWORD f=GetFileAttributesW(path);
    return f!=INVALID_FILE_ATTRIBUTES&&(f&FILE_ATTRIBUTE_DIRECTORY)&&!(f&FILE_ATTRIBUTE_REPARSE_POINT);
}
static int valid_segment(const wchar_t *s) {
    int n=lstrlenW(s);
    if(!n||n>128||s[0]==' '||s[n-1]==' '||s[n-1]=='.'||(s[0]=='.'&&(permission!=FULL_ACCESS||!lstrcmpiW(s,L".dsh-backups")))) return 0;
    for(int i=0;i<n;i++) if(s[i]<32||wcschr(L"\\/:*?\"<>|~",s[i])||
        (s[i]>=0x202a&&s[i]<=0x202e)||(s[i]>=0x2066&&s[i]<=0x2069)) return 0;
    wchar_t base[130];lstrcpyW(base,s);
    wchar_t *dot=wcschr(base,L'.');if(dot)*dot=0;
    int m=lstrlenW(base);while(m&&base[m-1]==' ') base[--m]=0;
    if(!lstrcmpiW(base,L"CON")||!lstrcmpiW(base,L"NUL")||!lstrcmpiW(base,L"AUX")||
       !lstrcmpiW(base,L"PRN")||!lstrcmpiW(base,L"CONIN$")||!lstrcmpiW(base,L"CONOUT$")) return 0;
    if(m==4) {
        base[3]=0;
        if(!lstrcmpiW(base,L"COM")||!lstrcmpiW(base,L"LPT")) return 0;
    }
    return 1;
}
static int allowed(const wchar_t *s) {
    if(!valid_segment(s))return 0;
    const wchar_t *ext=wcsrchr(s,'.');
    if(permission==FULL_ACCESS)return 1;
    if(!ext)return !lstrcmpiW(s,L"Makefile")||!lstrcmpiW(s,L"LICENSE")||!lstrcmpiW(s,L"README");
    const wchar_t *types[]={L".md",L".txt",L".csv",L".json",L".xml",L".yml",L".yaml",L".ini",L".log",L".rst",L".tsv",
      L".png",L".jpg",L".jpeg",L".gif",L".webp",
      L".c",L".cpp",L".h",L".hpp",L".cs",L".go",L".rs",L".py",L".js",L".ts",L".java",L".lua",L".sql",L".html",L".css",L".svg",L".toml",L".tex",L".tsx",L".jsx",L".vue",L".kt",L".rb",L".rs",L".php",L".pas",L".asm",L".cfg",L".rc",L".srt",L".diff",L".patch",L".cmake",NULL};
    for(int i=0;types[i];i++) if(!lstrcmpiW(types[i],ext))return 1;
    return 0;
}
static int path_for(const char *rel,wchar_t *dest,int dir) {
    if(!safe_dir(root)||lstrlenW(root)>220)return 0;
    lstrcpyW(dest,root);
    if(!*rel||!strcmp(rel,"."))return dir;
    wchar_t *s=wide(rel);
    if(!s||lstrlenW(s)>234){free(s);return 0;}
    for(wchar_t *p=s;*p;p++) if(*p=='/')*p='\\';
    wchar_t *part=s;
    if(permission==FULL_ACCESS&&s[0]&&s[1]==':'&&s[2]=='\\'&&
       ((s[0]>='A'&&s[0]<='Z')||(s[0]>='a'&&s[0]<='z'))){
        part=s+3;dest[0]=s[0];dest[1]=':';dest[2]=0;
        if(!*part){lstrcatW(dest,L"\\");free(s);return dir;}
    }
    if(lstrlenW(dest)+lstrlenW(part)>234){free(s);return 0;}
    for(;;) {
        wchar_t *next=wcschr(part,'\\');
        if(next)*next=0;
        if(!valid_segment(part)||(!next&&!dir&&!allowed(part))){free(s);return 0;}
        lstrcatW(dest,L"\\");lstrcatW(dest,part);
        DWORD f=GetFileAttributesW(dest);
        if((f!=INVALID_FILE_ATTRIBUTES&&(f&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)))||
            (next&&!safe_dir(dest))){free(s);return 0;}
        if(!next)break;
        part=next+1;
    }
    free(s);return 1;
}
static char *load_text(const wchar_t *path,int *editable) {
    DWORD n;
    char *s=readfile(path,MAX_TEXT,&n);
    if(!s)return NULL;
    *editable=0;
    if(n>=2&&!(n%2)&&!memcmp(s,"\xff\xfe",2)){
        wchar_t *w=calloc(n/2+1,2);memcpy(w,s+2,n-2);free(s);
        char *t=utf(w);free(w);return t;
    }
    if(strlen(s)!=n){free(s);return NULL;}
    char *text=decode_text(s,CP_ACP);
    *editable=!strcmp(text,s);
    free(s);return text;
}
static void explore(const wchar_t *dir,const char *prefix,const char *query,Buffer *out,int depth,int *budget) {
    if(depth>8||lstrlenW(dir)>234||cancelled)return;
    wchar_t pattern[MAX_PATH];wsprintfW(pattern,L"%s\\*",dir);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pattern,&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    do {
        if(--*budget<0||cancelled||out->len>24000)break;
        if((fd.dwFileAttributes&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_REPARSE_POINT))||
            !valid_segment(fd.cFileName)||lstrlenW(dir)+lstrlenW(fd.cFileName)>234) continue;
        wchar_t full[MAX_PATH];wsprintfW(full,L"%s\\%s",dir,fd.cFileName);
        char *file=utf(fd.cFileName);
        Buffer name={0};append(&name,prefix);append(&name,file);free(file);
        int folder=!!(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY);
        if(folder)append(&name,"/");
        if(!query||strstr(name.s,query)){
            char size[80]="";
            if(!folder)wsprintfA(size,"  %lu B",fd.nFileSizeLow);
            append(out,name.s);append(out,size);append(out,"\n");
        }
        if(query&&folder)explore(full,name.s,query,out,depth+1,budget);
        else if(query&&allowed(fd.cFileName)&&!fd.nFileSizeHigh&&fd.nFileSizeLow<=MAX_TEXT) {
            int edit; char *data=load_text(full,&edit);
            if(data){
                char *p=data;
                for(int i=1;*p&&out->len<24000&&i<=15000;i++){
                    char *e=strchr(p,'\n');if(e)*e=0;
                    if(strstr(p,query)){
                        char line[40];wsprintfA(line,":%d  ",i);
                        append(out,name.s);append(out,line);
                        if(strlen(p)>320) {char *cut=p+320;while((*cut&0xc0)==0x80)cut--;*cut=0;}
                        append(out,p);append(out,"\n");
                    }
                    if(!e)break;
                    p=e+1;
                }
                free(data);
            }
        }
        free(name.s);
    }while(FindNextFileW(h,&fd));
    FindClose(h);
}
static int glob_char(char a,char b) {
    if(a=='\\')a='/';
    if(b=='\\')b='/';
    if(a>='A'&&a<='Z')a+=32;
    if(b>='A'&&b<='Z')b+=32;
    return a==b;
}
static int glob_match(const char *p,const char *s) {
    if(!*p)return !*s;
    if(*p=='*') {
        while(*p=='*')p++;
        if(!*p)return 1;
        for(;;s++) {
            if(glob_match(p,s))return 1;
            if(!*s)break;
        }
        return 0;
    }
    if(!*s)return 0;
    if(*p!='?'&&!glob_char(*p,*s))return 0;
    return glob_match(p+1,s+1);
}
static void glob_explore(const wchar_t *dir,const char *prefix,const char *pattern,Buffer *out,int depth,int *budget) {
    if(depth>8||lstrlenW(dir)>234||cancelled)return;
    wchar_t pat[MAX_PATH];wsprintfW(pat,L"%s\\*",dir);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pat,&fd);
    if(h==INVALID_HANDLE_VALUE)return;
    do {
        if(--*budget<0||cancelled||out->len>24000)break;
        if((fd.dwFileAttributes&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_REPARSE_POINT))||
            !valid_segment(fd.cFileName)||lstrlenW(dir)+lstrlenW(fd.cFileName)>234)continue;
        wchar_t full[MAX_PATH];wsprintfW(full,L"%s\\%s",dir,fd.cFileName);
        char *file=utf(fd.cFileName);
        Buffer name={0};append(&name,prefix);append(&name,file);free(file);
        int folder=!!(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY);
        if(folder)append(&name,"/");
        if(glob_match(pattern,name.s)) {
            char size[80]="";
            if(!folder)wsprintfA(size,"  %lu B",fd.nFileSizeLow);
            append(out,name.s);append(out,size);append(out,"\n");
        }
        if(folder)glob_explore(full,name.s,pattern,out,depth+1,budget);
        free(name.s);
    }while(FindNextFileW(h,&fd));
    FindClose(h);
}
static char *read_page(const wchar_t *path,Json *args) {
    int edit;char *s=load_text(path,&edit);
    if(!s)return _strdup("Not a readable text file (512 KiB maximum).");
    Json *start=get(args,"start");
    int from=cJSON_IsNumber(start)?max(1,start->valueint):1;
    int i=1;char *p=s;
    while(*p&&i<from)if(*p++=='\n')i++;
    char *e=p;int lines=0;
    while(*e&&lines<400&&e-p<40000)if(*e++=='\n')lines++;
    Buffer result={0};
    if(*e){
        while(e>p&&(*e&0xc0)==0x80)e--;
        *e=0;append(&result,p);
        char next[90];wsprintfA(next,"\n[truncated, next line %d]",from+lines);
        append(&result,next);
    } else append(&result,p);
    free(s);return result.s;
}
/* Backups are outside the traversable namespace. Commit through a sibling temp file. */
static char *change(const wchar_t *path,const char *op,Json *args) {
    int removeFile=!strcmp(op,"recycle_file"),edit=!strcmp(op,"edit_file"),mkdir=!strcmp(op,"make_dir");
    const char *text=str(get(args,"text")),*old=str(get(args,"old"));
    if(!removeFile&&!mkdir&&(!cJSON_IsString(get(args,"text"))||strlen(text)>131072))return _strdup("Expected text up to 128 KiB.");
    char *before=NULL;Buffer after={0};
    if(edit) {
        int editable;
        before=load_text(path,&editable);
        if(!before||!editable||!*old){free(before);return _strdup("Need an existing UTF-8 file and nonempty old text.");}
        char *match=strstr(before,old);
        if(!match||strstr(match+1,old)){free(before);return _strdup("Old text must match exactly once. Read the file again.");}
        *match=0;append(&after,before);append(&after,text);append(&after,match+strlen(old));
        *match=old[0];
        if(after.len>MAX_TEXT){free(before);free(after.s);return _strdup("File would exceed 512 KiB.");}
    }
    wchar_t *neww=wide(text),*oldw=wide(old),question[1200];
    if(lstrlenW(neww)>320)lstrcpyW(neww+316,L"…");
    if(lstrlenW(oldw)>160)lstrcpyW(oldw+156,L"…");
    wsprintfW(question,L"%s\n%s\n\n%s%s%s%s",removeFile?L"移入工作区 .dsh-backups 目录？":edit?L"替换唯一匹配并保存备份？":mkdir?L"创建目录？":L"创建文件？",
        path,edit?L"原文\n":L"",edit?oldw:L"",edit?L"\n\n替换为\n":L"",neww);
    free(neww);free(oldw);
    char *reply=NULL;
    if(cancelled||((permission<AUTO_EDIT||(permission==AUTO_EDIT&&removeFile))&&!confirm(question))||cancelled)reply=_strdup("Denied by user.");
    else if(mkdir) reply=_strdup(CreateDirectoryW(path,NULL)?"Directory created.":"Cannot create directory.");
    else if(!removeFile&&!edit)reply=_strdup(savefile(path,text,CREATE_NEW)?"Created.":"Cannot create. Existing files are never replaced.");
    else {
        wchar_t backup[MAX_PATH],dir[MAX_PATH],tmp[MAX_PATH];SYSTEMTIME now;
        GetLocalTime(&now);
        wsprintfW(dir,L"%s\\.dsh-backups",root);CreateDirectoryW(dir,NULL);
        static unsigned serial;
        unsigned suffix=(++serial)&65535;
        wsprintfW(backup,L"%s\\%04u%02u%02u-%02u%02u%02u-%03u-%04x.bak",dir,now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,now.wMilliseconds,suffix);
        int ok=0;
        DWORD f=GetFileAttributesW(path);
        if(safe_dir(dir)&&!(f&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM))){
            if(removeFile) ok=MoveFileW(path,backup);
            else {
                wsprintfW(tmp,L"%s.new",backup);
                if(savefile(tmp,after.s,CREATE_NEW)){
                    if(CopyFileW(path,backup,TRUE)) {
                        DWORD n;
                        char *check=readfile(backup,MAX_TEXT,&n);
                        if(check&&n==strlen(before)&&!memcmp(before,check,n))
                            ok=MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
                        free(check);
                    }
                    if(!ok)DeleteFileW(tmp);
                }
            }
        }
        if(ok){
            Buffer out={0};char *rel=utf(backup+lstrlenW(root)+1);
            append(&out,edit?"Edited. Backup: ":"Recycled: ");append(&out,rel);free(rel);reply=out.s;
        }else reply=_strdup("No change. Check conflicts, path or permissions.");
    }
    free(before);free(after.s);return reply;
}
