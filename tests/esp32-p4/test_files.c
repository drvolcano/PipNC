/* Real p4_files module on a temporary POSIX volume with FAT no-overwrite
 * rename semantics and injected I/O faults. No SDK/device/network access. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <limits.h>
#ifdef P4_FILES_TEST_COMPILER
#include "../../src/backend/programs.h"
#endif
static char volume[256];
static bool mounted;
static unsigned rename_calls,fail_rename_first,fail_rename_second;
static bool fail_sync,fail_backup_unlink,corrupt_readback,corrupt_committed,fail_legacy_unlink,corrupt_stage_aggregate;
static unsigned sync_calls,fail_sync_at,stage_tool1_reads,names_allocations,fail_names_at;
static const char *failed_stat_suffix;
static int failed_stat_errno;
static unsigned tmp_stat_calls,bak_stat_calls,current_probe_calls,fail_current_probe;
static int late_current_errno;static bool late_current_type;
static bool probe_reads,read_inside,read_fault,read_close_failure,read_full_error;
static FILE *read_file;static unsigned read_calls,read_closes,read_yields,read_fail_at;
static size_t read_max_request,read_total_request,read_last_got;
static bool probe_writes,write_inside;
static unsigned write_calls,write_fail_at,write_yields;static size_t write_max_request;
static size_t injected_fwrite(const void *data,size_t bytes,size_t count,FILE *file){
 if(!probe_writes)return fwrite(data,bytes,count,file);
 assert(!write_inside&&bytes==1);write_inside=true;write_calls++;
 if(count>write_max_request)write_max_request=count;
 size_t take=count;if(write_calls==write_fail_at&&take>7)take=7;
 const size_t got=fwrite(data,bytes,take,file);write_inside=false;return got;
}
static void write_cooperate(void){assert(probe_writes&&!write_inside&&!read_inside);write_yields++;}
static size_t injected_fread(void *out,size_t bytes,size_t count,FILE *file){
 if(!probe_reads||file!=read_file)return fread(out,bytes,count,file);
 assert(!read_inside&&bytes==1);read_inside=true;read_calls++;
 if(count>read_max_request)read_max_request=count;read_total_request+=count;
 size_t take=count;if(read_calls==read_fail_at&&!read_full_error&&take>7)take=7;
 const size_t got=fread(out,bytes,take,file);read_last_got=got;
 if(read_calls==read_fail_at){read_fault=true;errno=EIO;}
 read_inside=false;return got;
}
static int injected_ferror(FILE *file){return probe_reads&&file==read_file&&read_fault?1:ferror(file);}
static int injected_fclose(FILE *file){
 if(!probe_reads||file!=read_file)return fclose(file);
 assert(!read_inside);read_closes++;const int result=fclose(file);read_file=NULL;
 if(read_close_failure){errno=EIO;return EOF;}return result;
}
static void file_cooperate(void){assert(probe_reads&&read_file&&!read_inside&&read_last_got==4096&&!read_fault);read_yields++;}
const char *p4_storage_sd_root(void){return mounted?volume:NULL;}
static int fat_rename(const char *from,const char *to){
 rename_calls++;if(rename_calls==fail_rename_first||rename_calls==fail_rename_second){errno=EIO;return -1;}
 struct stat s;if(!lstat(to,&s)){errno=EEXIST;return -1;}return rename(from,to);
}
static int injected_sync(int fd){sync_calls++;if(fail_sync||sync_calls==fail_sync_at){errno=EIO;return -1;}return fsync(fd);}
static int injected_unlink(const char *path){if(fail_legacy_unlink&&strstr(path,"/Tools.json")){errno=EIO;return -1;}if(fail_backup_unlink&&strstr(path,".bak")){errno=EIO;return -1;}return unlink(path);}
static FILE *injected_fopen(const char *path,const char *mode){
 FILE *f=fopen(path,mode);
 if(f&&corrupt_stage_aggregate&&strstr(path,"/Tools.tmp/T0001.json")&&!strcmp(mode,"rb")&&++stage_tool1_reads==2){
  const char *changed="{\"number\":1,\"name\":\"Bohrer\",\"diameter\":5.0000000000000009,\"diameter_correction\":-0}";
  FILE *w=fopen(path,"wb");assert(w);assert(fwrite(changed,1,strlen(changed),w)==strlen(changed));assert(!fclose(w));
 }
 if(f&&((corrupt_readback&&strstr(path,".tmp"))||(corrupt_committed&&strstr(path,"/Tools/")&&rename_calls))&&!strcmp(mode,"rb")){
  FILE *w=fopen(path,"r+b");assert(w);assert(fputc('!',w)!=EOF);assert(!fclose(w));
 }
 if(f&&probe_reads&&!strcmp(mode,"rb")){assert(!read_file);read_file=f;}
 return f;
}
static int injected_lstat(const char *path,struct stat *info){
 size_t n=strlen(path);
 if(n>=6&&!strcmp(path+n-6,"/Tools")&&++current_probe_calls==fail_current_probe){
  if(late_current_type){memset(info,0,sizeof(*info));info->st_mode=S_IFREG|0600;return 0;}
  errno=late_current_errno;return -1;
 }
if(n>=4&&!strcmp(path+n-4,".tmp"))tmp_stat_calls++;if(n>=4&&!strcmp(path+n-4,".bak"))bak_stat_calls++;
 if(failed_stat_suffix&&n>=strlen(failed_stat_suffix)&&!strcmp(path+n-strlen(failed_stat_suffix),failed_stat_suffix)){errno=failed_stat_errno;return -1;}return lstat(path,info);
}
static void *injected_calloc(size_t count,size_t bytes){if(count==201&&bytes==11&&++names_allocations==fail_names_at)return NULL;return calloc(count,bytes);}
#define calloc injected_calloc
#define rename fat_rename
#define fsync injected_sync
#define unlink injected_unlink
#define fopen injected_fopen
#define fwrite injected_fwrite
#define fread injected_fread
#define ferror injected_ferror
#define fclose injected_fclose
#define lstat injected_lstat
#include "../../src/firmware/main/p4_files.c"
#undef lstat
#undef fclose
#undef ferror
#undef fread
#undef fwrite
#undef fopen
#undef unlink
#undef fsync
#undef rename
#undef calloc

static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"files line%d: %s (id=%u)\n",__LINE__,#x,error.id);abort();}}while(0)
static PipNcDiagnostic error={0};
static void reset_faults(void){rename_calls=fail_rename_first=fail_rename_second=0;fail_sync=fail_backup_unlink=corrupt_readback=corrupt_committed=fail_legacy_unlink=corrupt_stage_aggregate=false;sync_calls=fail_sync_at=stage_tool1_reads=names_allocations=fail_names_at=0;failed_stat_suffix=NULL;failed_stat_errno=0;tmp_stat_calls=bak_stat_calls=current_probe_calls=fail_current_probe=0;late_current_errno=0;late_current_type=false;}
static void path(char *out,size_t n,const char *relative){int k=snprintf(out,n,"%s/%s",volume,relative);assert(k>0&&(size_t)k<n);}
static void raw_write(const char *relative,const void *bytes,size_t size){char p[512];path(p,sizeof(p),relative);FILE *f=fopen(p,"wb");CHECK(f);CHECK(fwrite(bytes,1,size,f)==size);CHECK(!fclose(f));}
static void remove_file(const char *relative){char p[512];path(p,sizeof(p),relative);CHECK(!unlink(p));}
static bool exists(const char *relative){char p[512];path(p,sizeof(p),relative);struct stat s;return !lstat(p,&s);}
static void assert_raw(const char *relative,const char *expected){char p[512],text[64];path(p,sizeof(p),relative);FILE *f=fopen(p,"rb");CHECK(f);size_t n=fread(text,1,sizeof(text),f);CHECK(!ferror(f)&&!fclose(f));CHECK(n==strlen(expected)&&!memcmp(text,expected,n));}
static void assert_content(const char *name,const char *expected){char *text=NULL;size_t length=99;CHECK(p4_files_gcode_read(name,&text,&length,&error));CHECK(length==strlen(expected)&&!memcmp(text,expected,length)&&text[length]==0);free(text);}
static cJSON *field(cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static void basics(void){
 cJSON *list=NULL;mounted=false;CHECK(!p4_files_gcode_list(&list,&error)&&!list);CHECK(!p4_files_gcode_write("a.nc","",0,&error));
 mounted=true;CHECK(!p4_files_gcode_write("oversize.nc",(const void*)1,SIZE_MAX,&error));CHECK(error.id==PIPNC_DIAG_FILES_FILE_LIMIT&&error.data.io.got==SIZE_MAX&&error.data.io.want==P4_FILES_SOURCE_MAX);
 mounted=true;CHECK(p4_files_gcode_list(&list,&error));CHECK(cJSON_IsArray(list)&&!cJSON_GetArraySize(list));cJSON_Delete(list);
 char p[512];path(p,sizeof(p),"Network.ini");raw_write("Network.ini","secret-network",14);raw_write("Machine.ini","secret-machine",14);
 const char *bad[]={"../Network.ini","/a.nc","a/b.nc","a\\b.nc",".nc","a..nc","Network.ini","Machine.ini","Tools.json","a.nc ","a.nc.","a\n.nc","ä.nc","a:1.nc","a.nc/tmp"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){
  char *text=NULL;size_t length=0;
  CHECK(!p4_files_gcode_write(bad[i],"G1",2,&error));CHECK(!p4_files_gcode_read(bad[i],&text,&length,&error)&&!text&&!length);CHECK(!p4_files_gcode_delete(bad[i],&error));
 }
 char longname[110];memset(longname,'a',sizeof(longname));memcpy(longname+101,".nc",4);CHECK(!p4_files_gcode_write(longname,"",0,&error));
 CHECK(p4_files_gcode_write("A 1.NGC","G1 X1\n",6,&error));assert_content("A 1.NGC","G1 X1\n");
 CHECK(p4_files_gcode_write("a.gcode",NULL,0,&error));assert_content("a.gcode","");
 CHECK(!p4_files_gcode_write("bad.nc","a\0b",3,&error));CHECK(!p4_files_gcode_write("bad.nc",NULL,1,&error));
 char *large=malloc(P4_FILES_SOURCE_MAX+1);CHECK(large);memset(large,'x',P4_FILES_SOURCE_MAX+1);
 CHECK(p4_files_gcode_write("max.nc",large,P4_FILES_SOURCE_MAX,&error));CHECK(!p4_files_gcode_write("over.nc",large,P4_FILES_SOURCE_MAX+1,&error));
 char *read=NULL;size_t length=0;CHECK(p4_files_gcode_read("max.nc",&read,&length,&error));CHECK(length==P4_FILES_SOURCE_MAX&&!memcmp(read,large,length));free(read);
 raw_write("GCODE/oversize.nc",large,P4_FILES_SOURCE_MAX+1);CHECK(!p4_files_gcode_read("oversize.nc",&read,&length,&error)&&!read);remove_file("GCODE/oversize.nc");free(large);
 CHECK(p4_files_gcode_list(&list,&error));CHECK(cJSON_GetArraySize(list)==3);CHECK(!strcmp(field(cJSON_GetArrayItem(list,0),"name")->valuestring,"A 1.NGC"));cJSON_Delete(list);
 CHECK(p4_files_gcode_delete("a.gcode",&error));CHECK(!p4_files_gcode_delete("a.gcode",&error));
 CHECK(exists("Network.ini")&&exists("Machine.ini"));assert_raw("Network.ini","secret-network");assert_raw("Machine.ini","secret-machine");
}

static void read_probe_begin(void){
 probe_reads=true;read_inside=read_fault=read_close_failure=read_full_error=false;read_file=NULL;
 read_calls=read_closes=read_yields=read_fail_at=0;read_max_request=read_total_request=read_last_got=0;
 p4_files_set_cooperate(file_cooperate);
}
static void read_probe_end(void){CHECK(!read_file&&!read_inside);probe_reads=false;p4_files_set_cooperate(NULL);}
static void cooperative_writes(void){
 const size_t lengths[]={0,1,4096,4097,9000,P4_FILES_SOURCE_MAX};
 char *text=malloc(P4_FILES_SOURCE_MAX);CHECK(text);memset(text,'G',P4_FILES_SOURCE_MAX);
 for(unsigned i=0;i<sizeof(lengths)/sizeof(*lengths);i++){
  write_calls=write_fail_at=write_yields=0;write_max_request=0;probe_writes=true;p4_files_set_cooperate(write_cooperate);
  P4StorageCommit commit;CHECK(p4_files_gcode_write_result("write-chunk.nc",text,lengths[i],&commit,&error));
  CHECK(commit.committed&&!commit.cleanup_required&&!commit.message.id&&write_max_request<=4096);
  CHECK(write_calls==(lengths[i]+4095)/4096&&write_yields==(lengths[i]?2*((lengths[i]-1)/4096):0));
  probe_writes=false;p4_files_set_cooperate(NULL);char *actual=NULL;size_t length=0;
  CHECK(p4_files_gcode_read("write-chunk.nc",&actual,&length,&error)&&length==lengths[i]&&!memcmp(actual,text,length));free(actual);
 }
 CHECK(p4_files_gcode_write("write-chunk.nc","OLD",3,&error));
 write_calls=write_yields=0;write_max_request=0;write_fail_at=2;probe_writes=true;p4_files_set_cooperate(write_cooperate);
 P4StorageCommit commit;CHECK(!p4_files_gcode_write_result("write-chunk.nc",text,9000,&commit,&error));
 CHECK(!commit.committed&&!commit.cleanup_required&&write_calls==2&&write_yields==1);
 probe_writes=false;p4_files_set_cooperate(NULL);assert_content("write-chunk.nc","OLD");remove_file("GCODE/write-chunk.nc");free(text);
}
static void cooperative_reads(void){
 const size_t lengths[]={0,1,4095,4096,4097,8192,9000,P4_FILES_SOURCE_MAX};
 unsigned char *value=malloc(P4_FILES_SOURCE_MAX+1);CHECK(value);
 for(size_t i=0;i<P4_FILES_SOURCE_MAX+1;i++)value[i]=(unsigned char)(1+(i*37)%255);
 for(unsigned i=0;i<sizeof(lengths)/sizeof(*lengths);i++){
  raw_write("GCODE/chunked.nc",value,lengths[i]);read_probe_begin();
  char *text=NULL;size_t length=99;CHECK(p4_files_gcode_read("chunked.nc",&text,&length,&error));
  CHECK(length==lengths[i]&&!memcmp(text,value,length)&&text[length]==0&&read_closes==1);
  CHECK(read_calls==length/4096+1&&read_yields==length/4096&&read_max_request<=4096);
  free(text);read_probe_end();
 }
 /* Offline NULL is valid and still uses bounded reads; it never calls a
  * previously registered hook after that hook has been cleared. */
 raw_write("GCODE/chunked.nc",value,9000);read_probe_begin();p4_files_set_cooperate(NULL);
 char *text=NULL;size_t length=99;CHECK(p4_files_gcode_read("chunked.nc",&text,&length,&error));
 CHECK(length==9000&&!memcmp(text,value,length)&&read_calls==3&&!read_yields&&read_closes==1);free(text);read_probe_end();
 /* Errors do not retry a partial chunk and outrank oversize/NUL failures. */
 for(unsigned call=1;call<=3;call++){
  read_probe_begin();read_fail_at=call;text=(char*)1;length=99;
  CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length);
  CHECK(read_calls==call&&read_closes==1&&read_yields==call-1&&(error.id==PIPNC_DIAG_FILES_FILE_READ));CHECK(error.resource==PIPNC_RESOURCE_GCODE&&error.payload==PIPNC_PAYLOAD_IO&&error.stage==PIPNC_STAGE_READ&&!strcmp(error.token,"chunked.nc"));read_probe_end();
 }
 read_probe_begin();read_fail_at=1;read_full_error=true;
 CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length);
 CHECK(read_calls==1&&read_closes==1&&!read_yields&&(error.id==PIPNC_DIAG_FILES_FILE_READ));read_probe_end();
 value[0]=0;raw_write("GCODE/chunked.nc",value,P4_FILES_SOURCE_MAX+1);
 read_probe_begin();read_close_failure=true;
 CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length&&(error.id==PIPNC_DIAG_FILES_FILE_READ));
 CHECK(read_calls==129&&read_closes==1&&read_yields==128&&read_total_request==P4_FILES_SOURCE_MAX+1);read_probe_end();
 read_probe_begin();
 CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length&&(error.id==PIPNC_DIAG_FILES_FILE_LIMIT));
 CHECK(read_calls==129&&read_closes==1&&read_yields==128);CHECK(error.payload==PIPNC_PAYLOAD_IO&&error.data.io.got==P4_FILES_SOURCE_MAX+1&&error.data.io.want==P4_FILES_SOURCE_MAX);read_probe_end();
 raw_write("GCODE/chunked.nc",value,9000);read_probe_begin();
 CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length&&(error.id==PIPNC_DIAG_FILES_FILE_NUL));
 CHECK(read_calls==3&&read_closes==1&&read_yields==2);read_probe_end();
 remove_file("GCODE/chunked.nc");read_probe_begin();
 CHECK(!p4_files_gcode_read("chunked.nc",&text,&length,&error)&&!text&&!length&&(error.id==PIPNC_DIAG_FILES_GCODE_MISSING));
 CHECK(!read_calls&&!read_closes&&!read_yields);read_probe_end();free(value);
}

static void transactions(void){
 CHECK(p4_files_gcode_write("atomic.nc","OLD",3,&error));reset_faults();
 const int errors[]={0,EIO,EINVAL};
 for(unsigned i=0;i<sizeof(errors)/sizeof(*errors);i++)for(unsigned side=0;side<2;side++){
  failed_stat_suffix=side?".bak":".tmp";failed_stat_errno=errors[i];tmp_stat_calls=bak_stat_calls=0;
  CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));CHECK(tmp_stat_calls==1&&bak_stat_calls==1);CHECK((error.id==PIPNC_DIAG_FILES_TRANSACTION_ARTIFACTS)&&(error.data.probes[side].type==PIPNC_PROBE_UNKNOWN));
  CHECK(error.resource==PIPNC_RESOURCE_GCODE&&error.payload==PIPNC_PAYLOAD_PROBES&&error.data.probes[side].result==-1&&error.data.probes[side].error==errors[i]);reset_faults();assert_content("atomic.nc","OLD");
 }
 fail_sync=true;CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));reset_faults();assert_content("atomic.nc","OLD");CHECK(!exists("GCODE/atomic.nc.tmp"));
 corrupt_readback=true;CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));reset_faults();assert_content("atomic.nc","OLD");
 fail_rename_first=1;CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));reset_faults();assert_content("atomic.nc","OLD");
 fail_rename_first=2;CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));CHECK(rename_calls==3);reset_faults();assert_content("atomic.nc","OLD");
 fail_rename_first=2;fail_rename_second=3;CHECK(!p4_files_gcode_write("atomic.nc","NEW",3,&error));reset_faults();CHECK(!exists("GCODE/atomic.nc")&&exists("GCODE/atomic.nc.bak"));
 char *text=NULL;size_t length=0;CHECK(!p4_files_gcode_read("atomic.nc",&text,&length,&error));CHECK(!p4_files_gcode_write("atomic.nc","X",1,&error));
 cJSON *list=NULL;CHECK(p4_files_gcode_list(&list,&error));bool found=false;for(cJSON *e=list->child;e;e=e->next)if(!strcmp(field(e,"name")->valuestring,"atomic.nc")){CHECK(cJSON_IsTrue(field(e,"recovery_required")));found=true;}CHECK(found);cJSON_Delete(list);
 CHECK(p4_files_gcode_recover("atomic.nc",true,&error));assert_content("atomic.nc","OLD");
 fail_backup_unlink=true;P4StorageCommit commit;CHECK(p4_files_gcode_write_result("atomic.nc","NEW",3,&commit,&error));CHECK(commit.committed&&commit.cleanup_required&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED&&commit.message.fields==P4_MSG_PARAM_ACTUAL&&commit.message.actual==EIO&&!error.id&&exists("GCODE/atomic.nc.bak"));reset_faults();CHECK(!p4_files_gcode_read("atomic.nc",&text,&length,&error));
 CHECK(!p4_files_gcode_recover("atomic.nc",true,&error));CHECK(p4_files_gcode_recover("atomic.nc",false,&error));assert_content("atomic.nc","NEW");
 raw_write("GCODE/atomic.nc.tmp","PARTIAL",7);CHECK(!p4_files_gcode_read("atomic.nc",&text,&length,&error));CHECK(p4_files_gcode_recover("atomic.nc",false,&error));assert_content("atomic.nc","NEW");
 raw_write("GCODE/orphan.nc.tmp","PARTIAL",7);CHECK(!p4_files_gcode_recover("orphan.nc",false,&error));CHECK(!p4_files_gcode_recover("orphan.nc",true,&error));CHECK(exists("GCODE/orphan.nc.tmp"));remove_file("GCODE/orphan.nc.tmp");
 fail_backup_unlink=true;CHECK(!p4_files_gcode_delete("atomic.nc",&error));reset_faults();assert_content("atomic.nc","NEW");
 CHECK(p4_files_gcode_delete("atomic.nc",&error));CHECK(!exists("GCODE/atomic.nc")&&!exists("GCODE/atomic.nc.bak"));
}
static void links_and_limits(void){
 char secret[512],link[512];path(secret,sizeof(secret),"Network.ini");path(link,sizeof(link),"GCODE/link.nc");CHECK(!symlink(secret,link));
 char *text=NULL;size_t length=0;cJSON *list=NULL;CHECK(!p4_files_gcode_read("link.nc",&text,&length,&error));CHECK(!p4_files_gcode_write("link.nc","bad",3,&error));CHECK(!p4_files_gcode_delete("link.nc",&error));CHECK(!p4_files_gcode_list(&list,&error));CHECK(!unlink(link));
 char directory[512],saved_dir[512];path(directory,sizeof(directory),"GCODE");path(saved_dir,sizeof(saved_dir),"held-directory");CHECK(!rename(directory,saved_dir));CHECK(!symlink(volume,directory));CHECK(!p4_files_gcode_list(&list,&error));CHECK(!p4_files_gcode_write("fake.nc","",0,&error));CHECK(!unlink(directory));CHECK(!rename(saved_dir,directory));
 path(link,sizeof(link),"GCODE/pipe.nc");CHECK(!mkfifo(link,0600));CHECK(!p4_files_gcode_read("pipe.nc",&text,&length,&error));CHECK(!p4_files_gcode_delete("pipe.nc",&error));CHECK(!unlink(link));
 raw_write("GCODE/nul.nc","a\0b",3);CHECK(!p4_files_gcode_read("nul.nc",&text,&length,&error));remove_file("GCODE/nul.nc");
 char maximum[P4_FILES_NAME_MAX+1];memset(maximum,'n',P4_FILES_NAME_MAX-3);memcpy(maximum+P4_FILES_NAME_MAX-3,".nc",4);CHECK(p4_files_gcode_write(maximum,"X",1,&error));assert_content(maximum,"X");CHECK(p4_files_gcode_delete(maximum,&error));
 for(unsigned i=0;i<256;i++){char name[64];snprintf(name,sizeof(name),"GCODE/budget%03u.nc",i);raw_write(name,"",0);}
 CHECK(!p4_files_gcode_list(&list,&error)&&!list);CHECK((error.id==PIPNC_DIAG_FILES_LIST_LIMIT));
 for(unsigned i=0;i<256;i++){char name[64];snprintf(name,sizeof(name),"GCODE/budget%03u.nc",i);remove_file(name);}
 CHECK(p4_files_gcode_list(&list,&error));cJSON_Delete(list);
 assert_raw("Network.ini","secret-network");assert_raw("Machine.ini","secret-machine");
}
static void host_remove(const char *relative){
 char p[512];path(p,sizeof(p),relative);struct stat st;if(lstat(p,&st)){CHECK(errno==ENOENT);return;}
 if(S_ISDIR(st.st_mode)){DIR *d=opendir(p);CHECK(d);struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,"..")){char child[512];int n=snprintf(child,sizeof(child),"%s/%s",relative,e->d_name);CHECK(n>0&&(size_t)n<sizeof(child));host_remove(child);}CHECK(!closedir(d));CHECK(!rmdir(p));}
 else CHECK(!unlink(p));
}
static void reset_tools(void){reset_faults();const char *names[]={"Tools","Tools.tmp","Tools.bak","Tools.json","Tools.json.tmp","Tools.json.bak"};for(unsigned i=0;i<6;i++)host_remove(names[i]);}
static const char legacy_tools[]="{\n \"version\":1,\"tools\":[{\"number\":2,\"name\":\"Fräser ä\",\"diameter\":3.0000000000000435,\"diameter_correction\":-0.1},{\"number\":1,\"name\":\"Bohrer\",\"diameter\":4,\"diameter_correction\":-0}],\"selected_tool\":2\n}\n";
static cJSON *read_tools(void){cJSON *out=NULL;CHECK(p4_files_tools_read(&out,&error)&&out);return out;}
static cJSON *input_tools(cJSON *record){cJSON *rows=cJSON_Duplicate(field(record,"tools"),true);CHECK(rows);for(cJSON *r=rows->child;r;r=r->next)cJSON_DeleteItemFromObjectCaseSensitive(r,"effective_diameter");return rows;}
static void fresh_legacy(void){reset_tools();raw_write("Tools.json",legacy_tools,strlen(legacy_tools));}
static cJSON *fresh_tools(void){
 fresh_legacy();cJSON *record=read_tools(),*rows=input_tools(record),*saved=NULL;
 CHECK(p4_files_tools_write(rows,field(record,"selected_tool"),field(record,"revision")->valuestring,&saved,&error)&&saved);
 cJSON_Delete(rows);cJSON_Delete(record);reset_faults();return saved;
}
static void assert_tool_snapshot(cJSON *expected){cJSON *actual=read_tools();char *a=cJSON_PrintUnformatted(actual),*b=cJSON_PrintUnformatted(expected);CHECK(a&&b&&!strcmp(a,b));cJSON_free(a);cJSON_free(b);cJSON_Delete(actual);}
#ifdef P4_FILES_TEST_COMPILER
static char *compile_tools(cJSON *table){
 cJSON *request=cJSON_CreateObject(),*profile=cJSON_CreateObject();CHECK(request&&profile);
 CHECK(cJSON_AddStringToObject(request,"source","G21 G90 G17 G94 G40\nT1\nG41 D1\nG1 X10 Y0 F120\nG3 I-10 J0\nG0 Z2\nG40\nG0 X20 Y0\nM2\n"));
 CHECK(cJSON_AddNumberToObject(request,"tool_number",1)&&cJSON_AddStringToObject(request,"tool_revision",field(table,"revision")->valuestring));
 CHECK(cJSON_AddNumberToObject(profile,"max_speed",100)&&cJSON_AddNumberToObject(profile,"acceleration",20));
 cJSON *doc=native_program_request_diagnostic("program_compile",request,table,profile,&error);CHECK(doc);
 CHECK(strlen(field(field(doc,"preview"),"document_key")->valuestring)==64);char *raw=native_program_json_print(doc);CHECK(raw);
 cJSON_ReplaceItemInObjectCaseSensitive(request,"tool_revision",cJSON_CreateString("stale"));CHECK(!native_program_request_diagnostic("program_compile",request,table,profile,&error));
 cJSON_Delete(doc);cJSON_Delete(request);cJSON_Delete(profile);return raw;
}
#endif
static void tools_table(void){
 reset_tools();cJSON *empty=read_tools();CHECK(!cJSON_GetArraySize(field(empty,"tools"))&&cJSON_IsNull(field(empty,"selected_tool"))&&strlen(field(empty,"revision")->valuestring)==64);cJSON_Delete(empty);
 const char *bad_json[]={"{}","{\"version\":2,\"tools\":[],\"selected_tool\":null}","{\"version\":1,\"version\":1,\"tools\":[],\"selected_tool\":null}","{\"version\":1,\"tools\":[],\"selected_tool\":null} trailing","{\"version\":1,\"tools\":[{\"number\":1,\"name\":\"a\\u0000b\",\"diameter\":1,\"diameter_correction\":0}],\"selected_tool\":null}"};
 for(unsigned i=0;i<sizeof(bad_json)/sizeof(*bad_json);i++){raw_write("Tools.json",bad_json[i],strlen(bad_json[i]));cJSON *out=NULL;CHECK(!p4_files_tools_read(&out,&error)&&!out&&!exists("Tools"));}
 char nested[4096];memset(nested,'[',2048);memset(nested+2048,']',2048);raw_write("Tools.json",nested,sizeof(nested));cJSON *out=NULL;CHECK(!p4_files_tools_read(&out,&error)&&!out&&(error.id==PIPNC_DIAG_FILES_TOOL_DEPTH));
 fresh_legacy();cJSON *before=read_tools();CHECK(exists("Tools.json")&&!exists("Tools")&&!rename_calls);char *before_json=cJSON_PrintUnformatted(before);CHECK(before_json);
 CHECK(cJSON_GetArraySize(field(before,"tools"))==2&&field(cJSON_GetArrayItem(field(before,"tools"),0),"number")->valueint==1&&field(before,"selected_tool")->valueint==2);
 CHECK(field(cJSON_GetArrayItem(field(before,"tools"),1),"diameter")->valuedouble==3.0000000000000435);
 CHECK(signbit(field(cJSON_GetArrayItem(field(before,"tools"),0),"diameter_correction")->valuedouble));
#ifdef P4_FILES_TEST_COMPILER
 char *compiled_before=compile_tools(before);
#endif
 cJSON *rows=input_tools(before),*saved=NULL;
 CHECK(p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&saved,&error)&&saved);
 char *saved_json=cJSON_PrintUnformatted(saved);CHECK(saved_json&&!strcmp(before_json,saved_json));cJSON_free(before_json);cJSON_free(saved_json);
 CHECK(!exists("Tools.json")&&exists("Tools/index.json")&&exists("Tools/T0001.json")&&exists("Tools/T0002.json")&&!exists("Tools.tmp")&&!exists("Tools.bak"));
 char file[512],*raw=NULL;size_t length=0;bool missing;path(file,sizeof(file),"Tools/index.json");CHECK(read_raw(file,TOOL_INDEX_MAX,&raw,&length,&missing,&error)&&!missing);
 cJSON *index=cJSON_Parse(raw);free(raw);CHECK(index&&cJSON_GetArraySize(index)==4&&!field(index,"tools")&&!field(index,"diameter")&&field(index,"selected_tool")->valueint==2);cJSON_Delete(index);
 assert_tool_snapshot(before);
#ifdef P4_FILES_TEST_COMPILER
 char *compiled_after=compile_tools(saved);CHECK(!strcmp(compiled_before,compiled_after));cJSON_free(compiled_before);cJSON_free(compiled_after);
#endif
 for(unsigned i=0;i<9;i++){
  cJSON *bad=cJSON_Duplicate(rows,true),*first=cJSON_GetArrayItem(bad,0),*selected=cJSON_Duplicate(field(saved,"selected_tool"),true);CHECK(bad&&selected);
  switch(i){case 0:cJSON_SetNumberValue(field(first,"number"),2);break;case 1:field(first,"diameter")->valuedouble=NAN;break;case 2:cJSON_SetNumberValue(field(first,"diameter_correction"),-4);break;case 3:cJSON_SetNumberValue(field(first,"diameter_correction"),11);break;case 4:cJSON_SetNumberValue(selected,9999);break;case 5:cJSON_AddBoolToObject(first,"extra",true);break;case 6:cJSON_ReplaceItemInObjectCaseSensitive(first,"name",cJSON_CreateString("\n"));break;case 7:cJSON_AddNumberToObject(first,"number",2);break;case 8:cJSON_ReplaceItemInObjectCaseSensitive(first,"diameter",cJSON_CreateBool(true));break;}
  cJSON *rejected=NULL;CHECK(!p4_files_tools_write(bad,selected,field(saved,"revision")->valuestring,&rejected,&error)&&!rejected);cJSON_Delete(bad);cJSON_Delete(selected);assert_tool_snapshot(saved);
 }
 CHECK(!p4_files_tools_write(rows,field(saved,"selected_tool"),"0000000000000000000000000000000000000000000000000000000000000000",&out,&error)&&!out);
 const char *edited="{\"number\":2,\"name\":\"Manuell\",\"diameter\":3.000000000000045,\"diameter_correction\":-0.1}";raw_write("Tools/T0002.json",edited,strlen(edited));cJSON *changed=read_tools();
 CHECK(strcmp(field(changed,"revision")->valuestring,field(saved,"revision")->valuestring));CHECK(!strcmp(field(cJSON_GetArrayItem(field(changed,"tools"),1),"name")->valuestring,"Manuell")&&field(changed,"selected_tool")->valueint==2);
 CHECK(!p4_files_tools_write(rows,field(saved,"selected_tool"),field(saved,"revision")->valuestring,&out,&error)&&!out);
 cJSON *changed_rows=input_tools(changed);CHECK(p4_files_tools_write(changed_rows,field(changed,"selected_tool"),field(changed,"revision")->valuestring,&out,&error));assert_tool_snapshot(changed);
 cJSON_Delete(out);cJSON_Delete(changed_rows);cJSON_Delete(changed);cJSON_Delete(rows);cJSON_Delete(saved);cJSON_Delete(before);
}
static void tools_transactions(void){
 for(unsigned which=0;which<10;which++){
  cJSON *before=fresh_tools(),*rows=input_tools(before),*saved=NULL;cJSON_SetNumberValue(field(cJSON_GetArrayItem(rows,0),"diameter"),5);
  switch(which){case 0:fail_sync=true;break;case 1:corrupt_readback=true;break;case 2:fail_rename_first=1;break;case 3:fail_rename_first=2;break;case 4:fail_rename_first=2;fail_rename_second=3;break;case 5:fail_backup_unlink=true;break;case 6:corrupt_committed=true;break;case 7:fail_sync_at=2;break;case 8:fail_sync_at=3;break;case 9:corrupt_stage_aggregate=true;break;}
  P4StorageCommit commit;bool written=p4_files_tools_write_result(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&saved,&commit,&error);
  CHECK(written==(which==5)&&commit.committed==(which==5)&&commit.cleanup_required==(which==5));
  if(which==5){CHECK(saved&&!error.id&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED);cJSON_Delete(saved);saved=NULL;}else CHECK(!saved);
  reset_faults();
  if(which==4){CHECK(!exists("Tools")&&exists("Tools.bak"));CHECK(p4_files_tools_recover(true,&error));}
  else if(which==5){CHECK(exists("Tools.bak"));CHECK(!p4_files_tools_read(&saved,&error)&&!saved);CHECK(p4_files_tools_recover(false,&error));cJSON *actual=read_tools();CHECK(field(cJSON_GetArrayItem(field(actual,"tools"),0),"diameter")->valuedouble==5);cJSON_Delete(actual);}
  if(which!=5)assert_tool_snapshot(before);
  CHECK(!exists("Tools.tmp")&&!exists("Tools.bak"));cJSON_Delete(rows);cJSON_Delete(before);
 }
 for(unsigned which=0;which<3;which++){
  fresh_legacy();cJSON *before=read_tools(),*rows=input_tools(before),*saved=NULL;
  if(which==0)corrupt_committed=true;else if(which==1)fail_legacy_unlink=true;else fail_sync=true;
  P4StorageCommit commit;bool written=p4_files_tools_write_result(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&saved,&commit,&error);
  CHECK(written==(which==1)&&commit.committed==(which==1)&&commit.cleanup_required==(which==1));
  if(which==1){CHECK(saved&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED&&!error.id);cJSON_Delete(saved);saved=NULL;}else CHECK(!saved);
  reset_faults();CHECK(exists("Tools.json"));
  if(which==1){CHECK(exists("Tools"));CHECK(!p4_files_tools_read(&saved,&error)&&!saved);CHECK(!p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&saved,&error));CHECK(p4_files_tools_recover(false,&error)&&!exists("Tools.json"));}
  else CHECK(!exists("Tools"));assert_tool_snapshot(before);cJSON_Delete(rows);cJSON_Delete(before);
 }
 cJSON *before=fresh_tools();char current[512],backup[512];path(current,sizeof(current),"Tools");path(backup,sizeof(backup),"Tools.bak");CHECK(!rename(current,backup));cJSON *out=NULL;CHECK(!p4_files_tools_read(&out,&error)&&!out);CHECK(p4_files_tools_recover(true,&error));assert_tool_snapshot(before);
 char temporary[512];path(temporary,sizeof(temporary),"Tools.tmp");CHECK(!mkdir(temporary,0700));raw_write("Tools.tmp/T0001.json","BAD",3);CHECK(!p4_files_tools_read(&out,&error));CHECK(p4_files_tools_recover(false,&error));assert_tool_snapshot(before);cJSON_Delete(before);
 reset_tools();CHECK(!mkdir(temporary,0700));raw_write("Tools.tmp/T0001.json","BAD",3);CHECK(!p4_files_tools_recover(false,&error)&&!p4_files_tools_recover(true,&error)&&exists("Tools.tmp/T0001.json"));reset_tools();
 raw_write("Tools.json.bak",legacy_tools,strlen(legacy_tools));CHECK(p4_files_tools_recover(true,&error)&&exists("Tools.json")&&!exists("Tools.json.bak"));
}
static void tools_directory_validation(void){
 cJSON *before=fresh_tools(),*out=NULL;char secret[512],link[512];path(secret,sizeof(secret),"Network.ini");path(link,sizeof(link),"Tools/T0003.json");CHECK(!symlink(secret,link));CHECK(!p4_files_tools_read(&out,&error)&&!out);CHECK(!unlink(link));assert_tool_snapshot(before);
 const char *duplicate="{\"number\":1,\"name\":\"Duplicate\",\"diameter\":1,\"diameter_correction\":0}";raw_write("Tools/T0003.json",duplicate,strlen(duplicate));CHECK(!p4_files_tools_read(&out,&error)&&!out);remove_file("Tools/T0003.json");
 raw_write("Tools/notes.txt","UNRELATED",9);CHECK(!p4_files_tools_read(&out,&error)&&!out);CHECK(!p4_files_tools_recover(false,&error)&&exists("Tools/notes.txt"));remove_file("Tools/notes.txt");assert_tool_snapshot(before);
 char *large=malloc(TOOL_FILE_MAX+1);CHECK(large);memset(large,'x',TOOL_FILE_MAX+1);raw_write("Tools/T0003.json",large,TOOL_FILE_MAX+1);CHECK(!p4_files_tools_read(&out,&error)&&!out);free(large);remove_file("Tools/T0003.json");
 const char *bad[]={"{}","{\"version\":1,\"selected_tool\":null,\"revision\":\"bad\",\"content_sha256\":\"bad\"}","{\"version\":1,\"selected_tool\":null,\"revision\":\"a\",\"revision\":\"a\",\"content_sha256\":\"a\"}"};
 char *index=NULL;size_t length;bool missing;path(link,sizeof(link),"Tools/index.json");CHECK(read_raw(link,TOOL_INDEX_MAX,&index,&length,&missing,&error)&&!missing);
 for(unsigned i=0;i<3;i++){raw_write("Tools/index.json",bad[i],strlen(bad[i]));CHECK(!p4_files_tools_read(&out,&error)&&!out);}
 raw_write("Tools/index.json",index,length);free(index);assert_tool_snapshot(before);
 const char *newtool="{\"number\":3,\"name\":\"Neu\",\"diameter\":1,\"diameter_correction\":0}";raw_write("Tools/T0003.json",newtool,strlen(newtool));out=read_tools();CHECK(cJSON_GetArraySize(field(out,"tools"))==3&&field(cJSON_GetArrayItem(field(out,"tools"),2),"number")->valueint==3&&strcmp(field(out,"revision")->valuestring,field(before,"revision")->valuestring));cJSON_Delete(out);remove_file("Tools/T0003.json");
 for(unsigned i=3;i<=200;i++){char relative[32],text[128];snprintf(relative,sizeof(relative),"Tools/T%04u.json",i);int n=snprintf(text,sizeof(text),"{\"number\":%u,\"name\":\"T\",\"diameter\":1,\"diameter_correction\":0}",i);raw_write(relative,text,(size_t)n);}
 out=read_tools();CHECK(cJSON_GetArraySize(field(out,"tools"))==200);cJSON_Delete(out);const char *extra="{\"number\":201,\"name\":\"T\",\"diameter\":1,\"diameter_correction\":0}";raw_write("Tools/T0201.json",extra,strlen(extra));CHECK(!p4_files_tools_read(&out,&error)&&!out);for(unsigned i=3;i<=201;i++){char relative[32];snprintf(relative,sizeof(relative),"Tools/T%04u.json",i);remove_file(relative);}assert_tool_snapshot(before);cJSON_Delete(before);
 assert_raw("Network.ini","secret-network");assert_raw("Machine.ini","secret-machine");
}
static void tools_unknown_stat(void){
 cJSON *before=fresh_tools(),*rows=input_tools(before),*out=NULL;const char *suffixes[]={"Tools.tmp","Tools.bak","Tools.json.tmp","Tools.json.bak"};const int errors[]={0,EIO,EINVAL};
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<3;j++){
  reset_faults();failed_stat_suffix=suffixes[i];failed_stat_errno=errors[j];
  CHECK(!p4_files_tools_read(&out,&error)&&!out&&(error.payload==PIPNC_PAYLOAD_PROBES));
  CHECK(!p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&out,&error)&&!out&&!rename_calls);
  CHECK(!p4_files_tools_recover(false,&error)&&!rename_calls);reset_faults();assert_tool_snapshot(before);
 }
 cJSON_Delete(rows);cJSON_Delete(before);
}
static void tools_late_current_probe(void){
 const int errors[]={0,EIO,EINVAL};
 for(unsigned legacy=0;legacy<2;legacy++)for(unsigned which=0;which<4;which++){
  cJSON *before;if(legacy){fresh_legacy();before=read_tools();}else before=fresh_tools();
  cJSON *rows=input_tools(before),*out=NULL;reset_faults();fail_current_probe=2;
  if(which<3)late_current_errno=errors[which];else late_current_type=true;
  CHECK(!p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&out,&error)&&!out);
  CHECK(current_probe_calls==2&&!rename_calls&&(error.id==PIPNC_DIAG_FILES_TOOL_PRECOMMIT_PROBE)&&!exists("Tools.tmp")&&!exists("Tools.bak"));
  CHECK(legacy?exists("Tools.json"):exists("Tools/index.json"));reset_faults();assert_tool_snapshot(before);cJSON_Delete(rows);cJSON_Delete(before);
 }
}
static void tools_system_oom(void){
 for(unsigned n=1;n<=5;n++){
  cJSON *before=fresh_tools(),*rows=input_tools(before),*out=NULL;cJSON_SetNumberValue(field(cJSON_GetArrayItem(rows,0),"diameter"),5);
  fail_names_at=n==5?2:n;if(n==5)fail_sync=true;
  P4StorageCommit commit;bool written=p4_files_tools_write_result(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&out,&commit,&error);
  CHECK(written==(n==4)&&commit.committed==(n==4)&&commit.cleanup_required==(n==4));
  if(n==4){CHECK(out&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED);cJSON_Delete(out);out=NULL;}else CHECK(!out);
  reset_faults();
  if(n==4){CHECK(exists("Tools.bak"));CHECK(!p4_files_tools_read(&out,&error)&&!out);CHECK(p4_files_tools_recover(false,&error));out=read_tools();CHECK(field(cJSON_GetArrayItem(field(out,"tools"),0),"diameter")->valuedouble==5);cJSON_Delete(out);}
  else{if(n==5){CHECK(exists("Tools.tmp"));CHECK(!p4_files_tools_read(&out,&error)&&!out);CHECK(p4_files_tools_recover(false,&error));}assert_tool_snapshot(before);}
  CHECK(!exists("Tools.tmp")&&!exists("Tools.bak"));cJSON_Delete(rows);cJSON_Delete(before);
 }
}
static void tools_examples(void){
 reset_tools();char dir[512];path(dir,sizeof(dir),"Tools");CHECK(!mkdir(dir,0700));const char *names[]={"index.json","T0001.json","T0002.json"};
 for(unsigned i=0;i<3;i++){
  char source[512],relative[64],text[4096];snprintf(source,sizeof(source),"src/firmware/examples/Tools/%s",names[i]);snprintf(relative,sizeof(relative),"Tools/%s",names[i]);
  FILE *f=fopen(source,"rb");CHECK(f);size_t n=fread(text,1,sizeof(text),f);CHECK(!ferror(f)&&!fclose(f)&&n<sizeof(text));raw_write(relative,text,n);
 }
 cJSON *record=read_tools();CHECK(cJSON_GetArraySize(field(record,"tools"))==2&&cJSON_IsNull(field(record,"selected_tool")));
 char child[512],*raw;size_t length;bool missing;path(child,sizeof(child),"Tools/index.json");CHECK(read_raw(child,TOOL_INDEX_MAX,&raw,&length,&missing,&error)&&!missing);
 cJSON *index=cJSON_Parse(raw);free(raw);CHECK(index&&!strcmp(field(index,"revision")->valuestring,field(record,"revision")->valuestring));cJSON_Delete(index);cJSON_Delete(record);
}
static unsigned json_calls,json_live,json_fail_at;
static void *json_malloc(size_t n){json_calls++;if(json_calls==json_fail_at)return NULL;void *p=malloc(n);if(p)json_live++;return p;}
static void json_free(void *p){if(p){CHECK(json_live>0);json_live--;free(p);}}
static void tools_oom(void){
 cJSON *before=fresh_tools(),*rows=input_tools(before),*out=NULL;cJSON_Hooks hooks={json_malloc,json_free};
 cJSON_InitHooks(&hooks);json_calls=json_live=json_fail_at=0;CHECK(p4_files_tools_read(&out,&error)&&out);cJSON_Delete(out);out=NULL;CHECK(!json_live);unsigned reads=json_calls;
 for(unsigned n=1;n<=reads;n++){
  json_calls=json_live=0;json_fail_at=n;CHECK(!p4_files_tools_read(&out,&error)&&!out&&!json_live);
 }
 cJSON_InitHooks(NULL);assert_tool_snapshot(before);
 cJSON_InitHooks(&hooks);json_calls=json_live=json_fail_at=0;
 CHECK(p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&out,&error)&&out);cJSON_Delete(out);out=NULL;CHECK(!json_live);unsigned writes=json_calls;
 for(unsigned n=1;n<=writes;n++){
  cJSON_InitHooks(&hooks);json_calls=json_live=0;json_fail_at=n;
  CHECK(!p4_files_tools_write(rows,field(before,"selected_tool"),field(before,"revision")->valuestring,&out,&error)&&!out&&!json_live);
  cJSON_InitHooks(NULL);CHECK(!exists("Tools.tmp")&&!exists("Tools.bak"));assert_tool_snapshot(before);
 }
 cJSON_InitHooks(NULL);cJSON_Delete(rows);cJSON_Delete(before);printf("tools OOM: %u read + %u save allocation sites\n",reads,writes);
}
static void tools_ram_shadow(void){
 cJSON *before=fresh_tools(),*out=NULL;
 CHECK(p4_files_tools_refresh(&error));
 raw_write("Tools.tmp","interrupted",11);
 CHECK(!p4_files_tools_read(&out,&error)&&!out);
 CHECK(p4_files_tools_snapshot(&out,&error)&&cJSON_Compare(out,before,true));
 cJSON_Delete(out);out=NULL;
 remove_file("Tools.tmp");
 cJSON *rows=input_tools(before);
 for(unsigned i=3;i<=101;i++){
  cJSON *row=cJSON_CreateObject();CHECK(row);
  CHECK(cJSON_AddNumberToObject(row,"number",i)&&cJSON_AddStringToObject(row,"name","Tool")&&
        cJSON_AddNumberToObject(row,"diameter",1)&&cJSON_AddNumberToObject(row,"diameter_correction",0)&&
        cJSON_AddItemToArray(rows,row));
 }
 const cJSON *selection=field(before,"selected_tool");
 const char *revision=field(before,"revision")->valuestring;
 P4StorageCommit commit;
 CHECK(!p4_files_tools_save(rows,selection,revision,&out,&commit,&error));
 CHECK(error.id==PIPNC_DIAG_FILES_TOOL_CAPACITY&&!commit.committed&&!out);
 cJSON_DeleteItemFromArray(rows,100);
 CHECK(p4_files_tools_save(rows,selection,revision,&out,&commit,&error)&&commit.committed);
 CHECK(cJSON_GetArraySize(field(out,"tools"))==100);
 cJSON *copy=NULL;CHECK(p4_files_tools_snapshot(&copy,&error)&&cJSON_Compare(copy,out,true));
 cJSON_DeleteItemFromArray(field(out,"tools"),0);
 CHECK(cJSON_GetArraySize(field(copy,"tools"))==100);
 cJSON_Delete(copy);cJSON_Delete(out);cJSON_Delete(rows);cJSON_Delete(before);
 reset_tools();
 CHECK(p4_files_tools_refresh(NULL));
 cJSON_Delete(tools_shadow);tools_shadow=NULL;
}
static void cleanup(void){
 char dir[512];path(dir,sizeof(dir),"GCODE");DIR *d=opendir(dir);CHECK(d);struct dirent *e;while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,"..")){char p[640];snprintf(p,sizeof(p),"%s/%s",dir,e->d_name);CHECK(!unlink(p));}CHECK(!closedir(d));CHECK(!rmdir(dir));
 reset_tools();remove_file("Network.ini");remove_file("Machine.ini");CHECK(!rmdir(volume));
}
int main(void){char name[]="/tmp/p4-files-XXXXXX";char *dir=mkdtemp(name);assert(dir);snprintf(volume,sizeof(volume),"%s",dir);basics();cooperative_reads();cooperative_writes();transactions();links_and_limits();tools_table();tools_transactions();tools_directory_validation();tools_unknown_stat();tools_late_current_probe();tools_system_oom();tools_oom();tools_examples();tools_ram_shadow();cleanup();printf("p4_files: %u checks passed (temp volume; no device)\n",checks);return 0;}
