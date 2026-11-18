#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "p4_files.h"
#include "p4_storage.h"
#include "../../backend/json.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <openssl/sha.h>
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#if (!defined(CONFIG_FATFS_LFN_HEAP) && !defined(CONFIG_FATFS_LFN_STACK)) || !defined(CONFIG_FATFS_MAX_LFN) || CONFIG_FATFS_MAX_LFN < 100
#error "p4_files requires FAT long filenames (heap recommended), max length >=100"
#endif
#endif

/* Supplied by storage, selected SD only. Tests provide a temporary volume. */
extern const char *p4_storage_sd_root(void);
static void (*read_cooperate)(void);
void p4_files_set_cooperate(void (*hook)(void)){read_cooperate=hook;}
typedef struct {char current[512],temporary[512],backup[512];} Paths;
#ifdef ESP_PLATFORM
/* The mounted ESP-IDF FAT volume has no symlinks; newlib provides stat only.
 * Host builds use lstat so their temporary-filesystem link tests fail closed. */
#define file_stat stat
#else
#define file_stat lstat
#endif
static bool fail(PipNcDiagnostic *error,uint32_t id){if(error&&!error->id)error->id=id;return false;}
static bool fail_at(PipNcDiagnostic *error,uint32_t id,const char *path){
    bool first=error&&!error->id;fail(error,id);
    if(first)pipnc_diagnostic_token(error,strrchr(path,'/')?strrchr(path,'/')+1:path);
    return false;
}
static bool io_fail(PipNcDiagnostic *error,uint32_t id,const char *path,PipNcDiagnosticStage stage,int result,int code,uint64_t position,uint64_t got,uint64_t want){
    bool first=error&&!error->id;fail_at(error,id,path);
    if(first){error->payload=PIPNC_PAYLOAD_IO;error->stage=(uint16_t)stage;
        error->fields|=PIPNC_DIAG_HAS_STAGE|PIPNC_DIAG_HAS_RESULT|PIPNC_DIAG_HAS_ERRNO|PIPNC_DIAG_HAS_POSITION|PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;
        error->data.io.result=result;error->data.io.error=code;error->data.io.position=position;error->data.io.got=got;error->data.io.want=want;}
    return false;
}
static bool limit_fail(PipNcDiagnostic *error,uint32_t id,size_t actual,size_t limit){
    bool first=error&&!error->id;fail(error,id);
    if(first){
        if(id==PIPNC_DIAG_FILES_FILE_LIMIT){error->payload=PIPNC_PAYLOAD_IO;error->fields|=PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;error->data.io.got=actual;error->data.io.want=limit;}
        else{error->payload=PIPNC_PAYLOAD_INTEGER;error->fields|=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_LIMIT;error->data.integer.actual=(int64_t)actual;error->data.integer.limit=(int64_t)limit;}
    }
    return false;
}
static bool begin(PipNcDiagnostic *error,PipNcDiagnosticResource resource){pipnc_diagnostic_clear(error);pipnc_diagnostic_resource(error,resource);return true;}
static const cJSON *get(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static bool same_ci(const char *a,const char *b){while(*a&&*b){if(tolower((unsigned char)*a++)!=tolower((unsigned char)*b++))return false;}return *a==*b;}
static bool name_valid(const char *name){
    if(!name)return false;
    size_t n=strlen(name);
    if(!n||n>P4_FILES_NAME_MAX||!((name[0]>='A'&&name[0]<='Z')||(name[0]>='a'&&name[0]<='z')||(name[0]>='0'&&name[0]<='9'))||strstr(name,".."))return false;
    for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)name[i];if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c==' '||c=='.'||c=='_'||c=='-'))return false;}
    if(name[n-1]==' '||name[n-1]=='.')return false;
    const char *dot=strrchr(name,'.');return dot&&(same_ci(dot,".nc")||same_ci(dot,".ngc")||same_ci(dot,".gcode"));
}
/* 1 regular/dir, 0 missing, -1 unreadable/link/special/wrong type. */
static int state(const char *path,bool directory){
    struct stat s;if(file_stat(path,&s)){return errno==ENOENT?0:-1;}
    return (directory?S_ISDIR(s.st_mode):S_ISREG(s.st_mode))?1:-1;
}
static bool root_path(char *out,size_t capacity,bool gcode,bool create,PipNcDiagnostic *error){
    const char *root=p4_storage_sd_root();if(!root||!*root)return fail(error,PIPNC_DIAG_FILES_SD_MISSING);
    if(state(root,true)!=1)return fail(error,PIPNC_DIAG_FILES_SD_DIRECTORY_INVALID);
    int n=snprintf(out,capacity,"%s%s",root,gcode?"/GCODE":"");
    if(n<0||(size_t)n>=capacity)return fail(error,PIPNC_DIAG_FILES_SD_PATH_LONG);
    int exists=state(out,true);
    if(!exists&&create){if(mkdir(out,0700))return fail(error,PIPNC_DIAG_FILES_GCODE_MKDIR);exists=state(out,true);}
    if(exists<0)return fail(error,PIPNC_DIAG_FILES_GCODE_DIRECTORY_INVALID);
    return true;
}
static bool paths(Paths *p,const char *name,bool gcode,bool create,PipNcDiagnostic *error){
    if(gcode&&!name_valid(name))return name?fail_at(error,PIPNC_DIAG_FILES_GCODE_NAME,name):fail(error,PIPNC_DIAG_FILES_GCODE_NAME);
    char dir[384];if(!root_path(dir,sizeof(dir),gcode,create,error))return false;
    int n=snprintf(p->current,sizeof(p->current),"%s/%s",dir,gcode?name:"Tools.json");
    if(n<0||(size_t)n+4>=sizeof(p->current))return fail(error,PIPNC_DIAG_FILES_PATH_LONG);
    memcpy(p->temporary,p->current,(size_t)n);memcpy(p->temporary+n,".tmp",5);
    memcpy(p->backup,p->current,(size_t)n);memcpy(p->backup+n,".bak",5);return true;
}
static bool clean_transaction(const Paths *p,PipNcDiagnostic *error){
    struct stat a={0},b={0};
    errno=0;const int ar=file_stat(p->temporary,&a),ae=errno;
    errno=0;const int br=file_stat(p->backup,&b),be=errno;
    if(ar==0||ae!=ENOENT||br==0||be!=ENOENT){
        if(error){
            uint16_t resource=error->resource;*error=pipnc_diagnostic(PIPNC_DIAG_FILES_TRANSACTION_ARTIFACTS);pipnc_diagnostic_resource(error,(PipNcDiagnosticResource)resource);error->payload=PIPNC_PAYLOAD_PROBES;
            error->fields|=PIPNC_DIAG_HAS_PROBE1|PIPNC_DIAG_HAS_PROBE2;
            error->data.probes[0].result=ar;error->data.probes[0].error=ae;
            error->data.probes[0].type=ar==0?(S_ISREG(a.st_mode)?PIPNC_PROBE_FILE:S_ISDIR(a.st_mode)?PIPNC_PROBE_DIRECTORY:PIPNC_PROBE_OTHER):ae==ENOENT?PIPNC_PROBE_MISSING:PIPNC_PROBE_UNKNOWN;
            error->data.probes[1].result=br;error->data.probes[1].error=be;
            error->data.probes[1].type=br==0?(S_ISREG(b.st_mode)?PIPNC_PROBE_FILE:S_ISDIR(b.st_mode)?PIPNC_PROBE_DIRECTORY:PIPNC_PROBE_OTHER):be==ENOENT?PIPNC_PROBE_MISSING:PIPNC_PROBE_UNKNOWN;
            pipnc_diagnostic_token(error,strrchr(p->current,'/')?strrchr(p->current,'/')+1:p->current);
        }
        return false;
    }
    return true;
}
static bool read_raw(const char *path,size_t limit,char **out,size_t *length,bool *missing,PipNcDiagnostic *error){
    *out=NULL;*length=0;*missing=false;int exists=state(path,false);
    if(!exists){*missing=true;return true;}
    if(exists<0)return fail(error,PIPNC_DIAG_FILES_FILE_TYPE);
    errno=0;FILE *f=fopen(path,"rb");if(!f)return io_fail(error,PIPNC_DIAG_FILES_FILE_OPEN,path,PIPNC_STAGE_OPEN,-1,errno,0,0,0);
    char *text=malloc(limit+2);if(!text){fclose(f);return fail(error,PIPNC_DIAG_FILES_READ_MEMORY);}
    size_t n=0;
    while(n<limit+1){
        size_t take=limit+1-n;if(take>4096)take=4096;
        errno=0;const size_t got=fread(text+n,1,take,f);n+=got;
        if(got<take||ferror(f))break;
        if(n<limit+1&&read_cooperate)read_cooperate();
    }
    bool read_ok=!ferror(f);int read_code=errno;errno=0;int closed=fclose(f),close_code=errno;
    if(!read_ok||closed){free(text);return io_fail(error,PIPNC_DIAG_FILES_FILE_READ,path,read_ok?PIPNC_STAGE_CLOSE:PIPNC_STAGE_READ,read_ok?closed:-1,read_ok?close_code:read_code,n,0,0);}
    if(n>limit){free(text);return limit_fail(error,PIPNC_DIAG_FILES_FILE_LIMIT,n,limit);}
    if(memchr(text,0,n)){free(text);return fail(error,PIPNC_DIAG_FILES_FILE_NUL);}
    text[n]=0;*out=text;*length=n;return true;
}
static bool matches(const char *path,const void *data,size_t length){
    FILE *f=fopen(path,"rb");if(!f)return false;
    unsigned char buffer[256];size_t offset=0;bool ok=true;
    while(offset<length){size_t n=length-offset;if(n>sizeof(buffer))n=sizeof(buffer);if(fread(buffer,1,n,f)!=n||memcmp(buffer,(const char*)data+offset,n)){ok=false;break;}offset+=n;if(offset<length&&offset%4096==0&&read_cooperate)read_cooperate();}
    if(fread(buffer,1,1,f)||ferror(f))ok=false;
    if(fclose(f))ok=false;
    return ok;
}
static bool replace(const Paths *p,const void *data,size_t length,P4StorageCommit *commit,PipNcDiagnostic *error){
    if(!clean_transaction(p,error))return false;
    int existed=state(p->current,false);if(existed<0)return fail(error,PIPNC_DIAG_FILES_CURRENT_TYPE);
    int fd=open(p->temporary,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0)return fail(error,PIPNC_DIAG_FILES_TEMP_CREATE);
    FILE *f=fdopen(fd,"wb");if(!f){close(fd);unlink(p->temporary);return fail(error,PIPNC_DIAG_FILES_TEMP_OPEN);}
    bool ok=true;size_t written=0;
    while(written<length){
        size_t take=length-written;if(take>4096)take=4096;
        size_t got=fwrite((const char*)data+written,1,take,f);written+=got;
        if(got!=take||ferror(f)){ok=false;break;}
        if(written<length&&read_cooperate)read_cooperate();
    }
    if(ok&&fflush(f))ok=false;
    if(ok&&fsync(fileno(f)))ok=false;
    if(fclose(f))ok=false;
    if(!ok||!matches(p->temporary,data,length)){unlink(p->temporary);return fail(error,PIPNC_DIAG_FILES_WRITE_READBACK);}
    if(existed&&rename(p->current,p->backup)){unlink(p->temporary);return fail(error,PIPNC_DIAG_FILES_BACKUP_RENAME);}
    if(rename(p->temporary,p->current)){
        bool restored=!existed||!rename(p->backup,p->current);unlink(p->temporary);
        return fail(error,restored?PIPNC_DIAG_FILES_EXCHANGE_ROLLED_BACK:PIPNC_DIAG_FILES_EXCHANGE_ROLLBACK_FAILED);
    }
    if(commit)commit->committed=true;
    if(existed){errno=0;const int result=unlink(p->backup),code=errno;if(result)p4_storage_commit_cleanup(commit,true,code);}
    return true;
}
bool p4_files_gcode_read(const char *name,char **text,size_t *length,PipNcDiagnostic *error){
    if(text)*text=NULL;
    if(length)*length=0;
    if(!begin(error,PIPNC_RESOURCE_GCODE)||!text||!length)return fail(error,PIPNC_DIAG_FILES_READ_ARGUMENTS);
    Paths p;if(!paths(&p,name,true,false,error)||!clean_transaction(&p,error))return false;
    bool missing;if(!read_raw(p.current,P4_FILES_SOURCE_MAX,text,length,&missing,error))return false;
    return !missing||fail(error,PIPNC_DIAG_FILES_GCODE_MISSING);
}
bool p4_files_gcode_write_result(const char *name,const void *text,size_t length,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    if(!begin(error,PIPNC_RESOURCE_GCODE)||(!text&&length))return fail(error,PIPNC_DIAG_FILES_GCODE_SOURCE);
    if(length>P4_FILES_SOURCE_MAX)return limit_fail(error,PIPNC_DIAG_FILES_FILE_LIMIT,length,P4_FILES_SOURCE_MAX);
    if(length&&memchr(text,0,length))return fail(error,PIPNC_DIAG_FILES_FILE_NUL);
    Paths p;return paths(&p,name,true,true,error)&&replace(&p,text,length,commit,error);
}
bool p4_files_gcode_write(const char *name,const void *text,size_t length,PipNcDiagnostic *error){
    P4StorageCommit commit;bool ok=p4_files_gcode_write_result(name,text,length,&commit,error);
    if(ok&&commit.cleanup_required)fail(error,PIPNC_DIAG_FILES_CLEANUP_REQUIRED);
    return ok;
}
bool p4_files_gcode_delete_result(const char *name,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    if(!begin(error,PIPNC_RESOURCE_GCODE))return false;
    Paths p;if(!paths(&p,name,true,false,error)||!clean_transaction(&p,error))return false;
    if(state(p.current,false)!=1)return fail(error,PIPNC_DIAG_FILES_DELETE_MISSING);
    if(rename(p.current,p.backup))return fail(error,PIPNC_DIAG_FILES_DELETE_BACKUP);
    if(!unlink(p.backup)){if(commit)commit->committed=true;return true;}
    bool restored=!rename(p.backup,p.current);return fail(error,restored?PIPNC_DIAG_FILES_DELETE_ROLLED_BACK:PIPNC_DIAG_FILES_DELETE_ROLLBACK_FAILED);
}
bool p4_files_gcode_delete(const char *name,PipNcDiagnostic *error){return p4_files_gcode_delete_result(name,NULL,error);}
typedef struct {char name[P4_FILES_NAME_MAX+1];size_t bytes;bool recovery;} Entry;
static int compare_entry(const void *a,const void *b){return strcmp(((const Entry*)a)->name,((const Entry*)b)->name);}
bool p4_files_gcode_list(cJSON **out,PipNcDiagnostic *error){
    if(out)*out=NULL;
    if(!begin(error,PIPNC_RESOURCE_GCODE)||!out)return fail(error,PIPNC_DIAG_FILES_LIST_ARGUMENTS);
    char dir[384];if(!root_path(dir,sizeof(dir),true,false,error))return false;
    if(!state(dir,true)){*out=cJSON_CreateArray();return *out!=NULL||fail(error,PIPNC_DIAG_FILES_LIST_MEMORY);}
    DIR *d=opendir(dir);if(!d)return fail(error,PIPNC_DIAG_FILES_LIST_OPEN);
    Entry *entries=calloc(P4_FILES_LIST_MAX,sizeof(*entries));if(!entries){closedir(d);return fail(error,PIPNC_DIAG_FILES_LIST_MEMORY);}
    unsigned count=0;bool ok=true;struct dirent *item;
    for(;;){
        errno=0;item=readdir(d);if(!item){if(errno){fail(error,PIPNC_DIAG_FILES_LIST_READ);ok=false;}break;}
        char name[P4_FILES_NAME_MAX+5];size_t n=strlen(item->d_name);if(n>=sizeof(name))continue;memcpy(name,item->d_name,n+1);
        bool side=n>4&&(!strcmp(name+n-4,".tmp")||!strcmp(name+n-4,".bak"));if(side)name[n-4]=0;if(!name_valid(name))continue;
        Paths p;if(!paths(&p,name,true,false,error)){ok=false;break;}
        int current=state(p.current,false),tmp=state(p.temporary,false),bak=state(p.backup,false);
        if(current<0||tmp<0||bak<0){fail(error,PIPNC_DIAG_FILES_LIST_TYPE);ok=false;break;}
        unsigned i;for(i=0;i<count;i++)if(!strcmp(entries[i].name,name))break;
        if(i<count)continue;
        if(count==P4_FILES_LIST_MAX){limit_fail(error,PIPNC_DIAG_FILES_LIST_LIMIT,count+1,P4_FILES_LIST_MAX);ok=false;break;}
        Entry *e=&entries[count++];snprintf(e->name,sizeof(e->name),"%s",name);e->recovery=tmp||bak;
        if(current){struct stat info;if(file_stat(p.current,&info)||info.st_size<0){fail(error,PIPNC_DIAG_FILES_LIST_STAT);ok=false;break;}e->bytes=(size_t)info.st_size;}
    }
    if(closedir(d)&&ok){fail(error,PIPNC_DIAG_FILES_LIST_CLOSE);ok=false;}
    if(!ok){free(entries);return false;}
    qsort(entries,count,sizeof(*entries),compare_entry);cJSON *result=cJSON_CreateArray();
    for(unsigned i=0;result&&i<count;i++){
        cJSON *e=cJSON_CreateObject();if(!e||!cJSON_AddStringToObject(e,"name",entries[i].name)||!cJSON_AddNumberToObject(e,"size_bytes",(double)entries[i].bytes)||!cJSON_AddBoolToObject(e,"recovery_required",entries[i].recovery)||!cJSON_AddItemToArray(result,e)){cJSON_Delete(e);cJSON_Delete(result);result=NULL;break;}
    }
    free(entries);if(!result)return fail(error,PIPNC_DIAG_FILES_LIST_MEMORY);*out=result;return true;
}
static bool exact_keys(const cJSON *o,const char *const *keys,size_t n){
    if(!cJSON_IsObject(o))return false;
    size_t count=0;
    for(const cJSON *p=o->child;p;p=p->next){size_t i;for(i=0;i<n;i++)if(p->string&&!strcmp(p->string,keys[i]))break;if(i==n)return false;for(const cJSON *q=o->child;q!=p;q=q->next)if(!strcmp(q->string,p->string))return false;count++;}return count==n;
}
static bool numeric(const cJSON *n,double lo,double hi,bool integral){return cJSON_IsNumber(n)&&isfinite(n->valuedouble)&&n->valuedouble>=lo&&n->valuedouble<=hi&&(!integral||floor(n->valuedouble)==n->valuedouble);}
static bool next_utf8(const unsigned char **cursor,uint32_t *cp){
    const unsigned char *s=*cursor;unsigned c=*s++,need=0;uint32_t v=c;
    if(c>=0xc2&&c<=0xdf){need=1;v=c&31;}else if(c>=0xe0&&c<=0xef){need=2;v=c&15;}else if(c>=0xf0&&c<=0xf4){need=3;v=c&7;}else if(c>=0x80)return false;
    for(unsigned i=0;i<need;i++){if((s[i]&0xc0)!=0x80)return false;v=(v<<6)|(s[i]&63);}s+=need;
    if((need==1&&v<0x80)||(need==2&&v<0x800)||(need==3&&v<0x10000)||v>0x10ffff||(v>=0xd800&&v<=0xdfff))return false;
    *cp=v;*cursor=s;return true;
}
static bool unicode_space(uint32_t c){return c==32||c==0xa0||c==0x1680||(c>=0x2000&&c<=0x200a)||c==0x2028||c==0x2029||c==0x202f||c==0x205f||c==0x3000;}
static char *tool_name(const cJSON *value){
    if(!cJSON_IsString(value))return NULL;
    const unsigned char *p=(const unsigned char*)value->valuestring,*first=NULL,*end=p;unsigned count=0,trimmed=0;
    while(*p){const unsigned char *start=p;uint32_t c;if(!next_utf8(&p,&c)||c<32||(c>=127&&c<160))return NULL;if(!unicode_space(c)){if(!first)first=start;end=p;trimmed=count+1;}if(first)count++;}
    if(!first||!trimmed||trimmed>80)return NULL;
    size_t n=(size_t)(end-first);char *out=malloc(n+1);if(out){memcpy(out,first,n);out[n]=0;}return out;
}
static int compare_tool(const void *a,const void *b){double x=get(*(const cJSON *const*)a,"number")->valuedouble,y=get(*(const cJSON *const*)b,"number")->valuedouble;return (x>y)-(x<y);}
static cJSON *table_document(const cJSON *tools,const cJSON *selection,PipNcDiagnostic *error){
    static const char *const keys[]={"number","name","diameter","diameter_correction"};
    if(!cJSON_IsArray(tools)||cJSON_GetArraySize(tools)>200||(!cJSON_IsNull(selection)&&!numeric(selection,1,9999,true))){fail(error,PIPNC_DIAG_FILES_TOOL_TABLE);return NULL;}
    cJSON *rows[200]={0};unsigned count=0;bool found=cJSON_IsNull(selection);
    for(const cJSON *row=tools->child;row;row=row->next){
        const cJSON *number=get(row,"number"),*diameter=get(row,"diameter"),*correction=get(row,"diameter_correction");
        if(!exact_keys(row,keys,4)||!numeric(number,1,9999,true)||!numeric(diameter,.001,1000,false)||!numeric(correction,-10,10,false)||diameter->valuedouble+correction->valuedouble<.001||diameter->valuedouble+correction->valuedouble>1000){fail(error,PIPNC_DIAG_FILES_TOOL_FIELDS);goto bad;}
        for(unsigned i=0;i<count;i++)if(get(rows[i],"number")->valuedouble==number->valuedouble){fail(error,PIPNC_DIAG_FILES_TOOL_DUPLICATE);goto bad;}
        char *name=tool_name(get(row,"name"));if(!name){fail(error,PIPNC_DIAG_FILES_TOOL_NAME);goto bad;}
        cJSON *copy=cJSON_CreateObject();bool ok=copy&&cJSON_AddNumberToObject(copy,"number",number->valuedouble)&&cJSON_AddStringToObject(copy,"name",name)&&cJSON_AddNumberToObject(copy,"diameter",diameter->valuedouble)&&cJSON_AddNumberToObject(copy,"diameter_correction",correction->valuedouble);free(name);
        if(!ok){cJSON_Delete(copy);fail(error,PIPNC_DIAG_FILES_TOOL_MEMORY);goto bad;}rows[count++]=copy;
        if(!found&&selection->valuedouble==number->valuedouble)found=true;
    }
    if(!found){fail(error,PIPNC_DIAG_FILES_TOOL_SELECTED_MISSING);goto bad;}
    qsort(rows,count,sizeof(rows[0]),compare_tool);cJSON *doc=cJSON_CreateObject(),*array=cJSON_CreateArray(),*selected=cJSON_Duplicate(selection,1);
    if(!doc||!array||!selected||!cJSON_AddNumberToObject(doc,"version",1)||!cJSON_AddItemToObject(doc,"tools",array)){cJSON_Delete(doc);cJSON_Delete(array);cJSON_Delete(selected);fail(error,PIPNC_DIAG_FILES_TOOL_MEMORY);goto bad;}
    if(!cJSON_AddItemToObject(doc,"selected_tool",selected)){cJSON_Delete(selected);cJSON_Delete(doc);fail(error,PIPNC_DIAG_FILES_TOOL_MEMORY);goto bad;}
    for(unsigned i=0;i<count;i++){if(!cJSON_AddItemToArray(array,rows[i])){for(unsigned j=i;j<count;j++)cJSON_Delete(rows[j]);cJSON_Delete(doc);fail(error,PIPNC_DIAG_FILES_TOOL_MEMORY);return NULL;}rows[i]=NULL;}
    return doc;
bad:for(unsigned i=0;i<count;i++)cJSON_Delete(rows[i]);return NULL;
}
static cJSON *parse_tool_json(const char *raw,size_t length,PipNcDiagnostic *error){
    /* cJSON stores strings as C strings: reject escaped NUL before parsing so
     * a name/key can never be silently shortened by its representation. Bound
     * nesting before recursive cJSON parsing on the MCU's finite task stack. */
    unsigned depth=0;bool quoted=false;
    for(size_t i=0;i<length;i++){
        if(quoted){
            if(raw[i]=='\\'&&i+1<length){i++;if(raw[i]=='u'&&i+4<length&&!memcmp(raw+i+1,"0000",4)){fail(error,PIPNC_DIAG_FILES_TOOL_NUL);return NULL;}}
            else if(raw[i]=='"')quoted=false;
        }else if(raw[i]=='"')quoted=true;
        else if(raw[i]=='{'||raw[i]=='['){if(++depth>4){fail(error,PIPNC_DIAG_FILES_TOOL_DEPTH);return NULL;}}
        else if(raw[i]=='}'||raw[i]==']'){if(!depth){fail(error,PIPNC_DIAG_FILES_TOOL_STRUCTURE);return NULL;}depth--;}
    }
    if(quoted||depth){fail(error,PIPNC_DIAG_FILES_TOOL_INCOMPLETE);return NULL;}
    const char *end=NULL;cJSON *doc=cJSON_ParseWithLengthOpts(raw,length+1,&end,true);
    if(!doc){fail(error,PIPNC_DIAG_FILES_TOOL_JSON);return NULL;}return doc;
}
static cJSON *parse_table(const char *raw,size_t length,PipNcDiagnostic *error){
    cJSON *doc=parse_tool_json(raw,length,error);if(!doc)return NULL;
    static const char *const keys[]={"version","tools","selected_tool"};
    if(!doc||!exact_keys(doc,keys,3)||!numeric(get(doc,"version"),1,1,true)){cJSON_Delete(doc);fail(error,PIPNC_DIAG_FILES_TOOL_VERSION);return NULL;}
    cJSON *valid=table_document(get(doc,"tools"),get(doc,"selected_tool"),error);cJSON_Delete(doc);return valid;
}
#define TOOL_FILE_MAX 2048U
#define TOOL_INDEX_MAX 4096U
static bool digest(const char *raw,size_t length,char out[65],PipNcDiagnostic *error){
    unsigned char bytes[32];if(!SHA256((const unsigned char*)raw,length,bytes))return fail(error,PIPNC_DIAG_FILES_TOOL_DIGEST);
    for(unsigned i=0;i<32;i++)snprintf(out+2*i,3,"%02x",bytes[i]);
    return true;
}
static bool digest_valid(const cJSON *value){
    if(!cJSON_IsString(value)||strlen(value->valuestring)!=64)return false;
    for(unsigned i=0;i<64;i++)if(!strchr("0123456789abcdef",value->valuestring[i]))return false;
    return true;
}
static char *tool_print(const cJSON *value,size_t limit,PipNcDiagnostic *error){
    cJSON *copy=cJSON_Duplicate(value,true);char *raw=NULL;
    if(copy&&native_json_precise_numbers(copy))raw=cJSON_PrintUnformatted(copy);
    cJSON_Delete(copy);
    if(!raw){fail(error,PIPNC_DIAG_FILES_TOOL_PRINT_MEMORY);return NULL;}
    if(strlen(raw)>limit){cJSON_free(raw);fail(error,PIPNC_DIAG_FILES_TOOL_LIMIT);return NULL;}return raw;
}
static bool content_digest(const cJSON *doc,char out[65],PipNcDiagnostic *error){
    char *raw=tool_print(doc,P4_FILES_TOOLS_MAX,error);if(!raw)return false;
    bool ok=digest(raw,strlen(raw),out,error);cJSON_free(raw);return ok;
}
static cJSON *table_result_revision(cJSON *doc,const char *revision,PipNcDiagnostic *error){
    cJSON_DeleteItemFromObjectCaseSensitive(doc,"version");
    for(cJSON *row=get(doc,"tools")->child;row;row=row->next)if(!cJSON_AddNumberToObject(row,"effective_diameter",get(row,"diameter")->valuedouble+get(row,"diameter_correction")->valuedouble)){cJSON_Delete(doc);fail(error,PIPNC_DIAG_FILES_TOOL_DIAMETER_MEMORY);return NULL;}
    if(!cJSON_AddStringToObject(doc,"revision",revision)){cJSON_Delete(doc);fail(error,PIPNC_DIAG_FILES_TOOL_REVISION_MEMORY);return NULL;}return doc;
}
static cJSON *table_result(cJSON *doc,const char *raw,size_t length,PipNcDiagnostic *error){
    char revision[65];if(!digest(raw,length,revision,error)){cJSON_Delete(doc);return NULL;}return table_result_revision(doc,revision,error);
}
static bool tool_paths(Paths *directory,Paths *legacy,PipNcDiagnostic *error){
    if(!paths(legacy,NULL,false,false,error))return false;
    size_t n=strlen(legacy->current)-5; /* Remove only the fixed ".json". */
    if(n+5>sizeof(directory->current))return fail(error,PIPNC_DIAG_FILES_TOOL_PATH_LONG);
    memcpy(directory->current,legacy->current,n);directory->current[n]=0;
    memcpy(directory->temporary,directory->current,n);memcpy(directory->temporary+n,".tmp",5);
    memcpy(directory->backup,directory->current,n);memcpy(directory->backup+n,".bak",5);return true;
}
static bool tool_child(char out[512],const char *directory,const char *name,PipNcDiagnostic *error){
    int n=snprintf(out,512,"%s/%s",directory,name);return (n>=0&&n<512)||fail(error,PIPNC_DIAG_FILES_TOOL_PATH_LONG);
}
static unsigned tool_file_number(const char *name){
    if(strlen(name)!=10||name[0]!='T'||strcmp(name+5,".json"))return 0;
    unsigned number=0;for(unsigned i=1;i<=4;i++){if(name[i]<'0'||name[i]>'9')return 0;number=number*10+(unsigned)(name[i]-'0');}return number;
}
/* Directory contents are bounded and entirely managed. Unknown entries are
 * never deleted (including symlinks on the host); cleanup first scans all. */
static bool tool_names(const char *directory,char names[201][11],unsigned *count,PipNcDiagnostic *error){
    *count=0;DIR *d=opendir(directory);if(!d)return fail(error,PIPNC_DIAG_FILES_TOOL_DIRECTORY_OPEN);
    bool ok=true;struct dirent *entry;
    for(;;){
        errno=0;entry=readdir(d);if(!entry){if(errno)ok=fail(error,PIPNC_DIAG_FILES_TOOL_DIRECTORY_READ);break;}
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        if(*count>=201||(!tool_file_number(entry->d_name)&&strcmp(entry->d_name,"index.json"))){ok=fail(error,PIPNC_DIAG_FILES_TOOL_DIRECTORY_CONTENTS);break;}
        char child[512];if(!tool_child(child,directory,entry->d_name,error)||state(child,false)!=1){ok=fail(error,PIPNC_DIAG_FILES_TOOL_DIRECTORY_TYPE);break;}
        memcpy(names[(*count)++],entry->d_name,strlen(entry->d_name)+1);
    }
    if(closedir(d)&&ok)ok=fail(error,PIPNC_DIAG_FILES_TOOL_DIRECTORY_CLOSE);
    return ok;
}
static bool remove_tool_directory(const char *directory,PipNcDiagnostic *error){
    int exists=state(directory,true);if(!exists)return true;
    if(exists<0)return fail(error,PIPNC_DIAG_FILES_TOOL_CLEANUP_TYPE);
    char (*names)[11]=calloc(201,sizeof(*names));if(!names)return fail(error,PIPNC_DIAG_FILES_TOOL_CLEANUP_MEMORY);
    unsigned count;bool ok=tool_names(directory,names,&count,error);
    for(unsigned i=0;ok&&i<count;i++){char child[512];ok=tool_child(child,directory,names[i],error)&&!unlink(child);}
    free(names);if(ok)ok=!rmdir(directory);
    return ok||fail(error,PIPNC_DIAG_FILES_TOOL_CLEANUP);
}
static cJSON *tool_directory(const char *directory,PipNcDiagnostic *error){
    char child[512],*raw=NULL;size_t length;bool missing;
    if(!tool_child(child,directory,"index.json",error)||!read_raw(child,TOOL_INDEX_MAX,&raw,&length,&missing,error))return NULL;
    if(missing){fail(error,PIPNC_DIAG_FILES_TOOL_INDEX_MISSING);return NULL;}
    cJSON *index=parse_tool_json(raw,length,error);free(raw);raw=NULL;
    static const char *const keys[]={"version","selected_tool","revision","content_sha256"};
    if(!index||!exact_keys(index,keys,4)||!numeric(get(index,"version"),1,1,true)||!digest_valid(get(index,"revision"))||!digest_valid(get(index,"content_sha256"))){cJSON_Delete(index);fail(error,PIPNC_DIAG_FILES_TOOL_INDEX);return NULL;}
    cJSON *rows=cJSON_CreateArray(),*doc=NULL,*result=NULL;char (*names)[11]=calloc(201,sizeof(*names));unsigned count=0;
    if(!rows||!names){fail(error,PIPNC_DIAG_FILES_TOOL_FILES_MEMORY);goto done;}
    if(!tool_names(directory,names,&count,error))goto done;
    for(unsigned i=0;i<count;i++){
        unsigned number=tool_file_number(names[i]);if(!number)continue;
        if(!tool_child(child,directory,names[i],error)||!read_raw(child,TOOL_FILE_MAX,&raw,&length,&missing,error))goto done;
        if(missing){fail(error,PIPNC_DIAG_FILES_TOOL_FILE_MISSING);goto done;}
        cJSON *row=parse_tool_json(raw,length,error);free(raw);raw=NULL;
        if(!row||!numeric(get(row,"number"),number,number,true)){cJSON_Delete(row);fail(error,PIPNC_DIAG_FILES_TOOL_FILENAME_NUMBER);goto done;}
        if(!cJSON_AddItemToArray(rows,row)){cJSON_Delete(row);fail(error,PIPNC_DIAG_FILES_TOOL_ROWS_MEMORY);goto done;}
    }
    doc=table_document(rows,get(index,"selected_tool"),error);
    char content[65];if(!doc||!content_digest(doc,content,error))goto done;
    /* A migration alias is valid only for the identical canonical content.
     * Manual edits get their actual new content revision, never a stale alias. */
    const char *revision=!strcmp(content,get(index,"content_sha256")->valuestring)?get(index,"revision")->valuestring:content;
    result=table_result_revision(doc,revision,error);doc=NULL;
done:free(raw);free(names);cJSON_Delete(rows);cJSON_Delete(index);cJSON_Delete(doc);return result;
}
static bool exact_number(const cJSON *a,const cJSON *b){return cJSON_IsNumber(a)&&cJSON_IsNumber(b)&&!memcmp(&a->valuedouble,&b->valuedouble,sizeof(double));}
static bool same_tools(const cJSON *a,const cJSON *b){
    if(!a||!b||strcmp(get(a,"revision")->valuestring,get(b,"revision")->valuestring))return false;
    const cJSON *as=get(a,"selected_tool"),*bs=get(b,"selected_tool");
    if(!((cJSON_IsNull(as)&&cJSON_IsNull(bs))||exact_number(as,bs)))return false;
    const cJSON *ar=get(a,"tools"),*br=get(b,"tools");if(cJSON_GetArraySize(ar)!=cJSON_GetArraySize(br))return false;
    for(const cJSON *x=ar->child,*y=br->child;x;x=x->next,y=y->next){
        if(strcmp(get(x,"name")->valuestring,get(y,"name")->valuestring))return false;
        const char *fields[]={"number","diameter","diameter_correction","effective_diameter"};
        for(unsigned i=0;i<4;i++)if(!exact_number(get(x,fields[i]),get(y,fields[i])))return false;
    }return true;
}
bool p4_files_tools_read(cJSON **out,PipNcDiagnostic *error){
    if(out)*out=NULL;
    if(!begin(error,PIPNC_RESOURCE_TOOLS)||!out)return fail(error,PIPNC_DIAG_FILES_TOOL_READ_ARGUMENTS);
    Paths directory,legacy;if(!tool_paths(&directory,&legacy,error)||!clean_transaction(&directory,error)||!clean_transaction(&legacy,error))return false;
    int current=state(directory.current,true),old=state(legacy.current,false);
    if(current<0||old<0)return fail(error,PIPNC_DIAG_FILES_TOOL_STORE_TYPE);
    if(current&&old)return fail(error,PIPNC_DIAG_FILES_TOOL_STORES_CONFLICT);
    if(current){*out=tool_directory(directory.current,error);return *out!=NULL;}
    char *raw;size_t length;bool missing;if(!read_raw(legacy.current,P4_FILES_TOOLS_MAX,&raw,&length,&missing,error))return false;
    if(missing){cJSON *rows=cJSON_CreateArray(),*selection=cJSON_CreateNull();cJSON *doc=table_document(rows,selection,error);cJSON_Delete(rows);cJSON_Delete(selection);if(!doc)return false;*out=table_result(doc,"EMPTY-TOOL-TABLE",16,error);}
    else{cJSON *doc=parse_table(raw,length,error);if(doc)*out=table_result(doc,raw,length,error);free(raw);}
    return *out!=NULL;
}
static bool tool_write_new(const char *directory,const char *name,const cJSON *value,size_t limit,PipNcDiagnostic *error){
    char child[512];if(!tool_child(child,directory,name,error))return false;
    char *raw=tool_print(value,limit,error);if(!raw)return false;size_t length=strlen(raw);
    int fd=open(child,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0){cJSON_free(raw);return fail(error,PIPNC_DIAG_FILES_TOOL_CREATE);}
    FILE *f=fdopen(fd,"wb");if(!f){close(fd);cJSON_free(raw);return fail(error,PIPNC_DIAG_FILES_TOOL_OPEN);}
    bool ok=fwrite(raw,1,length,f)==length;
    if(ok&&fflush(f))ok=false;
    if(ok&&fsync(fileno(f)))ok=false;
    if(fclose(f))ok=false;
    if(ok)ok=matches(child,raw,length);
    cJSON_free(raw);
    return ok||fail(error,PIPNC_DIAG_FILES_TOOL_WRITE_READBACK);
}
static bool rollback_tools(const Paths *directory,bool had_current,PipNcDiagnostic *error){
    bool moved=!rename(directory->current,directory->temporary);
    bool restored=moved&&(!had_current||!rename(directory->backup,directory->current));
    if(moved&&restored)(void)remove_tool_directory(directory->temporary,NULL);
    /* Preserve the validation cause and its observations while reporting the
     * independently observed rollback result, which must never be hidden. */
    if(error){
        uint32_t cause=error->id;
        error->id=restored?PIPNC_DIAG_FILES_TOOL_READBACK_ROLLED_BACK:PIPNC_DIAG_FILES_TOOL_READBACK_ROLLBACK_FAILED;
        if(cause){error->child_id=cause;error->fields|=PIPNC_DIAG_HAS_CHILD;}
    }
    return false;
}
/* File-service snapshots are accessed under the CPU0 file transaction lock.
 * Every caller receives its own immutable-for-the-caller copy. */
static cJSON *tools_shadow;
static PipNcDiagnostic tools_shadow_error;

bool p4_files_tools_refresh(PipNcDiagnostic *error){
    PipNcDiagnostic read_error={0};
    cJSON *next=NULL;
    bool ok=p4_files_tools_read(&next,&read_error);
    cJSON_Delete(tools_shadow);
    tools_shadow=next;
    tools_shadow_error=read_error;
    if(error)*error=read_error;
    return ok;
}

bool p4_files_tools_snapshot(cJSON **out,PipNcDiagnostic *error){
    if(!begin(error,PIPNC_RESOURCE_TOOLS)||!out)return fail(error,PIPNC_DIAG_FILES_TOOL_READ_ARGUMENTS);
    *out=NULL;
    if(!tools_shadow){
        if(error&&tools_shadow_error.id)*error=tools_shadow_error;
        return fail(error,PIPNC_DIAG_FILES_TOOL_READ_ARGUMENTS);
    }
    *out=cJSON_Duplicate(tools_shadow,true);
    return *out!=NULL||fail(error,PIPNC_DIAG_FILES_TOOL_RESULT_MEMORY);
}

static bool tools_write(const cJSON *tools,const cJSON *selection,const char *revision,cJSON **out,
                        P4StorageCommit *commit,PipNcDiagnostic *error,bool publish){
    p4_storage_commit_reset(commit);
    if(out)*out=NULL;
    if(!begin(error,PIPNC_RESOURCE_TOOLS)||!out||!revision||strlen(revision)!=64)return fail(error,PIPNC_DIAG_FILES_TOOL_WRITE_ARGUMENTS);
    cJSON *doc=table_document(tools,selection,error),*previous=NULL,*index=NULL,*result=NULL,*shadow=NULL;bool ok=false;
    if(!doc||!p4_files_tools_read(&previous,error))goto done;
    /* Preserve existing stores of up to 200 rows. They can be edited or
     * reduced, but cannot grow while above the new 100-row limit. */
    if(publish&&cJSON_GetArraySize(tools)>100&&cJSON_GetArraySize(tools)>cJSON_GetArraySize(get(previous,"tools"))){
        fail(error,PIPNC_DIAG_FILES_TOOL_CAPACITY);goto done;
    }
    char old_revision[65];snprintf(old_revision,sizeof(old_revision),"%s",get(previous,"revision")->valuestring);
    if(strcmp(old_revision,revision)){fail(error,PIPNC_DIAG_FILES_TOOL_REVISION_CONFLICT);goto done;}
    for(cJSON *row=get(previous,"tools")->child;row;row=row->next)cJSON_DeleteItemFromObjectCaseSensitive(row,"effective_diameter");
    cJSON *old_doc=table_document(get(previous,"tools"),get(previous,"selected_tool"),error);char old_content[65],content[65];
    bool hashed=old_doc&&content_digest(old_doc,old_content,error)&&content_digest(doc,content,error);cJSON_Delete(old_doc);if(!hashed)goto done;
    const char *next_revision=!strcmp(old_content,content)?old_revision:content;
    index=cJSON_CreateObject();cJSON *selected=cJSON_Duplicate(selection,true);
    if(!index||!selected||!cJSON_AddNumberToObject(index,"version",1)){cJSON_Delete(selected);fail(error,PIPNC_DIAG_FILES_TOOL_INDEX_MEMORY);goto done;}
    if(!cJSON_AddItemToObject(index,"selected_tool",selected)){cJSON_Delete(selected);fail(error,PIPNC_DIAG_FILES_TOOL_SELECTION_MEMORY);goto done;}
    if(!cJSON_AddStringToObject(index,"revision",next_revision)||!cJSON_AddStringToObject(index,"content_sha256",content)){fail(error,PIPNC_DIAG_FILES_TOOL_REVISION_RESULT_MEMORY);goto done;}
    cJSON *copy=cJSON_Duplicate(doc,true);result=copy?table_result_revision(copy,next_revision,error):NULL;
    if(!result){fail(error,PIPNC_DIAG_FILES_TOOL_RESULT_MEMORY);goto done;}
    if(publish&&!(shadow=cJSON_Duplicate(result,true))){fail(error,PIPNC_DIAG_FILES_TOOL_RESULT_MEMORY);goto done;}
    Paths directory,legacy;if(!tool_paths(&directory,&legacy,error))goto done;
    if(mkdir(directory.temporary,0700)){fail(error,PIPNC_DIAG_FILES_TOOL_STAGE_MKDIR);goto done;}
    bool staged=true;
    for(const cJSON *row=get(doc,"tools")->child;staged&&row;row=row->next){char name[11];snprintf(name,sizeof(name),"T%04u.json",(unsigned)get(row,"number")->valuedouble);staged=tool_write_new(directory.temporary,name,row,TOOL_FILE_MAX,error);if(staged&&read_cooperate)read_cooperate();}
    if(staged)staged=tool_write_new(directory.temporary,"index.json",index,TOOL_INDEX_MAX,error);
    cJSON *checked=staged?tool_directory(directory.temporary,error):NULL;
    staged=checked&&same_tools(result,checked);cJSON_Delete(checked);
    if(!staged){(void)remove_tool_directory(directory.temporary,NULL);if(!pipnc_diagnostic_present(error))fail(error,PIPNC_DIAG_FILES_TOOL_STAGE_UNVERIFIED);goto done;}
    int current=state(directory.current,true);
    if(current<0){(void)remove_tool_directory(directory.temporary,NULL);fail(error,PIPNC_DIAG_FILES_TOOL_PRECOMMIT_PROBE);goto done;}
    bool existed=current==1;
    if(existed&&rename(directory.current,directory.backup)){(void)remove_tool_directory(directory.temporary,NULL);fail(error,PIPNC_DIAG_FILES_TOOL_BACKUP_RENAME);goto done;}
    if(rename(directory.temporary,directory.current)){
        bool restored=!existed||!rename(directory.backup,directory.current);(void)remove_tool_directory(directory.temporary,NULL);
        fail(error,restored?PIPNC_DIAG_FILES_TOOL_EXCHANGE_ROLLED_BACK:PIPNC_DIAG_FILES_TOOL_EXCHANGE_ROLLBACK_FAILED);goto done;
    }
    checked=tool_directory(directory.current,error);bool verified=checked&&same_tools(result,checked);cJSON_Delete(checked);
    if(!verified){rollback_tools(&directory,existed,error);goto done;}
    /* Legacy is untouched until the new directory is committed AND read back.
     * Cleanup is a separate fact; never invite a retry of a verified commit. */
    if(commit)commit->committed=true;
    int old=state(legacy.current,false);
    if(old<0||(old&&unlink(legacy.current))||!remove_tool_directory(directory.backup,error)){
        p4_storage_commit_cleanup(commit,false,0);pipnc_diagnostic_clear(error);
    }
    if(publish){cJSON_Delete(tools_shadow);tools_shadow=shadow;shadow=NULL;pipnc_diagnostic_clear(&tools_shadow_error);}
    *out=result;result=NULL;ok=true;
done:cJSON_Delete(doc);cJSON_Delete(previous);cJSON_Delete(index);cJSON_Delete(result);cJSON_Delete(shadow);return ok;
}
bool p4_files_tools_write_result(const cJSON *tools,const cJSON *selection,const char *revision,cJSON **out,P4StorageCommit *commit,PipNcDiagnostic *error){
    return tools_write(tools,selection,revision,out,commit,error,false);
}
bool p4_files_tools_save(const cJSON *tools,const cJSON *selection,const char *revision,cJSON **out,P4StorageCommit *commit,PipNcDiagnostic *error){
    PipNcDiagnostic cause={0};
    bool ok=tools_write(tools,selection,revision,out,commit,&cause,true);
    const cJSON *cached_revision=get(tools_shadow,"revision");
    if(!ok&&(cause.id==PIPNC_DIAG_FILES_TOOL_EXCHANGE_ROLLBACK_FAILED||
             cause.id==PIPNC_DIAG_FILES_TOOL_READBACK_ROLLBACK_FAILED||
             cause.id==PIPNC_DIAG_FILES_TRANSACTION_ARTIFACTS||
             cause.id==PIPNC_DIAG_FILES_TOOL_STORES_CONFLICT||
             (cause.id==PIPNC_DIAG_FILES_TOOL_REVISION_CONFLICT&&
              (!cJSON_IsString(cached_revision)||!strcmp(revision,cached_revision->valuestring)))))
        (void)p4_files_tools_refresh(NULL);
    if(error)*error=cause;
    return ok;
}
bool p4_files_tools_write(const cJSON *tools,const cJSON *selection,const char *revision,cJSON **out,PipNcDiagnostic *error){
    P4StorageCommit commit;bool ok=p4_files_tools_write_result(tools,selection,revision,out,&commit,error);
    if(ok&&commit.cleanup_required)fail(error,PIPNC_DIAG_FILES_TOOL_COMMITTED_CLEANUP);
    return ok;
}
static bool recovery(const Paths *p,bool restore,bool tools,PipNcDiagnostic *error){
    int current=state(p->current,false),tmp=state(p->temporary,false),bak=state(p->backup,false);
    if(current<0||tmp<0||bak<0)return fail(error,PIPNC_DIAG_FILES_RECOVERY_TYPE);
    if(restore?(current||!bak):!current)return fail(error,restore?PIPNC_DIAG_FILES_RECOVERY_RESTORE_REQUIRED:PIPNC_DIAG_FILES_RECOVERY_KEEP_REQUIRED);
    char *raw;size_t length;bool missing;if(!read_raw(restore?p->backup:p->current,tools?P4_FILES_TOOLS_MAX:P4_FILES_SOURCE_MAX,&raw,&length,&missing,error))return false;
    bool valid=!missing;if(valid&&tools){cJSON *doc=parse_table(raw,length,error);valid=doc!=NULL;cJSON_Delete(doc);}free(raw);if(!valid)return false;
    if(restore&&rename(p->backup,p->current))return fail(error,PIPNC_DIAG_FILES_RECOVERY_RENAME);
    if(tmp&&unlink(p->temporary))return fail(error,PIPNC_DIAG_FILES_RECOVERY_TMP_UNLINK);
    if(!restore&&bak&&unlink(p->backup))return fail(error,PIPNC_DIAG_FILES_RECOVERY_BACKUP_UNLINK);
    return true;
}
bool p4_files_gcode_recover(const char *name,bool restore,PipNcDiagnostic *error){if(!begin(error,PIPNC_RESOURCE_GCODE))return false;Paths p;return paths(&p,name,true,false,error)&&recovery(&p,restore,false,error);}
static bool valid_legacy(const char *path,PipNcDiagnostic *error){
    char *raw;size_t length;bool missing;
    if(!read_raw(path,P4_FILES_TOOLS_MAX,&raw,&length,&missing,error))return false;
    cJSON *doc=missing?NULL:parse_table(raw,length,error);free(raw);
    bool valid=doc!=NULL;cJSON_Delete(doc);return valid||fail(error,PIPNC_DIAG_FILES_TOOL_LEGACY_INVALID);
}
bool p4_files_tools_recover(bool restore,PipNcDiagnostic *error){
    if(!begin(error,PIPNC_RESOURCE_TOOLS))return false;
    Paths directory,legacy;if(!tool_paths(&directory,&legacy,error))return false;
    int current=state(directory.current,true),tmp=state(directory.temporary,true),bak=state(directory.backup,true);
    int old=state(legacy.current,false),old_tmp=state(legacy.temporary,false),old_bak=state(legacy.backup,false);
    if(current<0||tmp<0||bak<0||old<0||old_tmp<0||old_bak<0)return fail(error,PIPNC_DIAG_FILES_TOOL_RECOVERY_TYPE);
    bool keep_directory=current!=0,restored_legacy=false;
    if(restore){
        if(current||old||bak+old_bak!=1)return fail(error,PIPNC_DIAG_FILES_TOOL_RECOVERY_BACKUP_COUNT);
        if(bak){cJSON *checked=tool_directory(directory.backup,error);if(!checked)return false;cJSON_Delete(checked);if(rename(directory.backup,directory.current))return fail(error,PIPNC_DIAG_FILES_TOOL_RECOVERY_RENAME);keep_directory=true;}
        else{if(!valid_legacy(legacy.backup,error)||rename(legacy.backup,legacy.current))return fail(error,PIPNC_DIAG_FILES_TOOL_LEGACY_RECOVERY_RENAME);restored_legacy=true;}
    }else if(current){
        cJSON *checked=tool_directory(directory.current,error);if(!checked)return false;cJSON_Delete(checked);
    }else if(!old||!valid_legacy(legacy.current,error))return fail(error,PIPNC_DIAG_FILES_TOOL_RECOVERY_KEEP);
    /* Explicit keep chooses the validated new Tools directory if both current
     * representations remain after interrupted migration. Never merge them. */
    if(!remove_tool_directory(directory.temporary,error)||!remove_tool_directory(directory.backup,error))return false;
    if((old_tmp&&unlink(legacy.temporary))||(old_bak&&!restored_legacy&&unlink(legacy.backup))||
       (keep_directory&&old&&unlink(legacy.current)))return fail(error,PIPNC_DIAG_FILES_TOOL_RECOVERY_CLEANUP);
    return true;
}


bool p4_files_tools_restore(bool restore,PipNcDiagnostic *error){
    PipNcDiagnostic cause={0};
    bool ok=p4_files_tools_recover(restore,&cause);
    (void)p4_files_tools_refresh(NULL);
    if(error)*error=cause;
    return ok;
}
