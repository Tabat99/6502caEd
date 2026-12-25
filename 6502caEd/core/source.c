#include "source.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/stat.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

/* Open only regular files. POSIX nonblocking open prevents a FIFO (including
 * a path swapped between lookup and open) from hanging the assembler. */
FILE *source_open_regular(const char *path) {
    if(!path || !*path) return NULL;
    struct stat st;
    if(stat(path,&st)!=0 || !S_ISREG(st.st_mode)) return NULL;
#ifdef _WIN32
    return fopen(path,"rb");
#else
    int fd=open(path,O_RDONLY|O_NONBLOCK);
    if(fd<0) return NULL;
    if(fstat(fd,&st)!=0 || !S_ISREG(st.st_mode)) {close(fd);return NULL;}
    FILE *f=fdopen(fd,"rb");
    if(!f) close(fd);
    return f;
#endif
}

/* Match the preprocessor's maximum expanded text size. Reject short reads,
 * growing inputs and invalid seek results rather than assembling a prefix. */
bool source_load(const char* path, source_t* out) {
    if(!out) return false;
    memset(out,0,sizeof *out);
    FILE *f=source_open_regular(path);
    if(!f) return false;
    long n=-1;
    if(fseek(f,0,SEEK_END)==0) n=ftell(f);
    if(n<0 || (unsigned long)n>CAED_MAX_SOURCE_BYTES || fseek(f,0,SEEK_SET)!=0) {
        fclose(f);return false;
    }
    char *text=malloc((size_t)n+1);
    if(!text) {fclose(f);return false;}
    bool ok=fread(text,1,(size_t)n,f)==(size_t)n && !ferror(f);
    if(ok) ok=fgetc(f)==EOF && !ferror(f);
    if(fclose(f)!=0) ok=false;
    if(ok && (memchr(text,0,(size_t)n) || memchr(text,0x1d,(size_t)n) ||
              memchr(text,0x1e,(size_t)n) || memchr(text,0x1f,(size_t)n))) ok=false;
    if(!ok) {free(text);return false;}
    text[n]='\0';out->text=text;out->len=(size_t)n;
    return true;
}

/* Free the heap buffer. */
void source_free(source_t* s) {
    free(s->text);
    s->text = NULL;
    s->len = 0;
}

/* Erase comments in-place by overwriting their characters with spaces.
 * All newlines are left intact so that line/column tracking in the
 * assembler and diagnostics remains correct after this call.
 *
 * Comment styles handled:
 *   ; comment       — semicolon to end of line (standard 6502 assembler style)
 *   // comment      — C++ style
 *   /* comment * /  — C block comment (may span multiple lines)
 *
 * String literals are tracked so that a ; or // inside a string is not
 * treated as a comment start. */
void source_strip_comments_preserve_layout(source_t* s) {
    char quote = 0;
    bool in_block = false;

    for (size_t i = 0; i < s->len; ++i) {
        char c = s->text[i];
        char n1 = (i + 1 < s->len) ? s->text[i + 1] : '\0';

        if (in_block) {
            /* Inside a block comment: erase until the closing delimiter. */
            if (c == '*' && n1 == '/') {
                s->text[i] = ' ';
                s->text[i + 1] = ' ';
                i++;
                in_block = false;
            } else {
                if (c != '\n') s->text[i] = ' ';
            }
            continue;
        }

        if (quote) {
            if (c=='\n') quote=0; // malformed literal is diagnosed by expression parser
            else if (c=='\\' && n1 && n1!='\n') ++i;
            else if (c==quote) quote=0;
            continue;
        }
        {
            if (c == '/' && n1 == '*') {
                s->text[i] = ' ';
                s->text[i + 1] = ' ';
                i++;
                in_block = true;
                continue;
            }
            if (c == '/' && n1 == '/') {
                /* erase until newline */
                s->text[i] = ' ';
                s->text[i + 1] = ' ';
                i += 2;
                for (; i < s->len && s->text[i] != '\n'; ++i) s->text[i] = ' ';
                i--; /* for-loop will ++ */
                continue;
            }
            if (c == ';') {
                /* erase until newline */
                for (; i < s->len && s->text[i] != '\n'; ++i) s->text[i] = ' ';
                i--;
                continue;
            }
        }

        if (c=='"' || c=='\'') quote=c;
    }
}

#include <ctype.h>
#include <strings.h>

static bool span_equal(const char *a,const char *b,const char *word,bool ci) {
    size_t n=(size_t)(b-a);
    return n==strlen(word) && (ci?!strncasecmp(a,word,n):!memcmp(a,word,n));
}
source_cpu_profile_t source_cpu_profile_read(const char *text,const char *file,
                                             diags_t *diags) {
    source_cpu_profile_t r={.allow_undoc=-1};
    bool opened=false,closed=false,in_profile=false;
    unsigned line=0;
    for(const char *p=text; p && *p;) {
        const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);
        const char *a=p,*b=end;
        ++line;
        if(line==1 && b-a>=3 && !memcmp(a,"\xef\xbb\xbf",3))a+=3;
        p=*end?end+1:end;
        while(a<b&&isspace((unsigned char)*a))a++;
        while(b>a&&isspace((unsigned char)b[-1]))b--;
        if(a==b||*a++!=';')continue;
        while(a<b&&isspace((unsigned char)*a))a++;
        if(span_equal(a,b,"[profile]",false)) {
            if(opened){diag_addf(diags,DIAG_ERROR,file,line,1,1,"Multiple source profile blocks");continue;}
            opened=in_profile=true;continue;
        }
        if(span_equal(a,b,"[/profile]",false)){if(opened)closed=true;in_profile=false;continue;}
        if(!opened||closed||a==b)continue;
        if(*a=='['){in_profile=false;continue;}
        if(!in_profile)continue;
        const char *eq=memchr(a,'=',(size_t)(b-a));if(!eq)continue;
        const char *keyend=eq,*v=eq+1;
        while(keyend>a&&isspace((unsigned char)keyend[-1]))keyend--;
        while(v<b&&isspace((unsigned char)*v))v++;
        if(span_equal(a,keyend,"cpu",false)){
            const char *names[]={"6502","6502u","65c02","65816"};
            const char *match=NULL;
            for(int i=0;i<4;i++)if(span_equal(v,b,names[i],true))match=names[i];
            if(!match)diag_addf(diags,DIAG_ERROR,file,line,1,1,"Unknown source profile CPU");
            else{r.cpu=match;r.cpu_line=line;}
        } else if(span_equal(a,keyend,"allow_undoc",false)){
            if(span_equal(v,b,"1",false)||span_equal(v,b,"yes",true)||span_equal(v,b,"true",true))r.allow_undoc=1;
            else if(span_equal(v,b,"0",false)||span_equal(v,b,"no",true)||span_equal(v,b,"false",true))r.allow_undoc=0;
            else {diag_addf(diags,DIAG_ERROR,file,line,1,1,"allow_undoc requires 0/1, true/false or yes/no");continue;}
            r.undoc_line=line;
        }
    }
    if(opened&&!closed)diag_addf(diags,DIAG_ERROR,file,line?line:1,1,1,"Source profile missing ;[/profile]");
    return r;
}
int source_cpu_profile_resolve(const source_cpu_profile_t *p,const char *cpuv,
                               const char *file,bool default_undoc,
                               asm_cpu_t *cpu,bool *undoc,diags_t *diags) {
    /* Preprocessor also accepts numeric 6503 for CMOS. */
    *cpu=cpuv&&!strcmp(cpuv,"6503")?ASM_CPU_65C02:asm_cpu_from_name(cpuv?cpuv:"6502");
    bool from_cpu=cpuv&&!strcasecmp(cpuv,"6502u");
    int policy=-1;
    if(p->cpu){
        asm_cpu_t selected=asm_cpu_from_name(p->cpu);
        if(selected!=*cpu)diag_addf(diags,DIAG_ERROR,file,p->cpu_line,1,1,"Source profile CPU conflicts with .cpu directive");
        *cpu=selected;
        if(selected==ASM_CPU_6502)policy=!strcmp(p->cpu,"6502u");
    }
    if(p->allow_undoc>=0){
        if(*cpu!=ASM_CPU_6502)diag_addf(diags,DIAG_ERROR,file,p->undoc_line,1,1,"allow_undoc is only valid for NMOS 6502");
        else policy=p->allow_undoc;
    }
    *undoc=*cpu==ASM_CPU_6502 && (policy>=0?policy!=0:(from_cpu||default_undoc));
    return policy;
}
