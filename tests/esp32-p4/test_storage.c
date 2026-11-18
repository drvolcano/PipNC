/* Host-only real storage/parser, SDK + fixed-volume paths mocked.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -Itests/esp32-p4/storage_stubs \
 * tests/esp32-p4/test_storage.c src/firmware/main/p4_settings.c -lm -o /tmp/p4-test-storage
 * No device, Pi, network, credentials, or external filesystem paths are used.
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "p4_mock_sdk.h"
static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { fprintf(stderr,"check failed line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static const char valid[]="[wifi]\nmode=station\nssid=storage-test\npassword=\n[web]\nadmin_key=\n[network]\nhostname=PLACEHOLDER-HOST\n";
static unsigned char content[5000];
static size_t content_size;
static bool pos_missing=true;static unsigned pos_opens;static unsigned char pos_content[4097];static size_t pos_size;
static FILE *pos_file;
static struct {void *pointer;size_t size;} allocated[16];
static int sd_result, flash_result, pin_result, ldo_result, missing_errno;
static unsigned sd_calls, flash_calls, opens, closes, deletes, allocations,alloc_fail_at;
static bool missing, read_error, close_error, alloc_error, loading_machine;
static const char machine_valid[]="[drive]\nrun_current_ma=4200\nhold_current_ma=2100\nsupply_voltage_mv=48000\nfull_steps_per_rev=200\n";
static const char machine_split[]="[machine]\nversion=2\n\n[drive]\nrun_current_ma=4200\nhold_current_ma=2100\nsupply_voltage_mv=48000\nfull_steps_per_rev=200\n";
static const char pos_empty[]="[pos]\nversion=1\nsections=0\n";
static sdmmc_card_t fake_card;
static bool save_mode,save_write_error,save_flush_error,save_sync_error,save_open_error,save_fdopen_error,save_corrupt_read,save_backup_unlink_error,save_pos_backup_unlink_error;
static unsigned save_close_count,save_close_fail_at,save_stat_count,save_stat_fail_at,rename_calls,rename_fail_mask,mutations;
static int save_stat_failure_errno;
static char save_root[256];
static const char *mapped(const char *path) {
 static char target[512];
 CHECK(!strncmp(path,"/sdcard/",8)&&(!strncmp(path+8,"Machine.",8)||!strncmp(path+8,"POS.",4)||!strncmp(path+8,"Network.",8)));
 int n=snprintf(target,sizeof(target),"%s/%s",save_root,strrchr(path,'/')+1);CHECK(n>0&&(size_t)n<sizeof(target));return target;
}
static int test_open_fd(const char *path,int flags,...) {
 CHECK(save_mode);CHECK((flags&(O_WRONLY|O_CREAT|O_EXCL))==(O_WRONLY|O_CREAT|O_EXCL));
 if(save_open_error){errno=EIO;return -1;}
 va_list ap;va_start(ap,flags);int mode=va_arg(ap,int);va_end(ap);mutations++;return open(mapped(path),flags,mode);
}
static FILE *test_fdopen(int fd,const char *mode){CHECK(save_mode&&!strcmp(mode,"wb"));return save_fdopen_error?NULL:fdopen(fd,mode);}
static size_t test_write(const void *data,size_t size,size_t count,FILE *f){CHECK(save_mode&&size==1);mutations++;return fwrite(data,size,save_write_error?count/2:count,f);}
static int test_flush(FILE *f){CHECK(save_mode);return save_flush_error?-1:fflush(f);}
static int test_sync(int fd){CHECK(save_mode);return save_sync_error?-1:fsync(fd);}
static int test_stat(const char *path,struct stat *info){CHECK(save_mode);save_stat_count++;if(save_stat_count==save_stat_fail_at){errno=save_stat_failure_errno;return -1;}return stat(mapped(path),info);}
static int test_lstat(const char *path,struct stat *info){CHECK(save_mode);save_stat_count++;if(save_stat_count==save_stat_fail_at){errno=save_stat_failure_errno;return -1;}return lstat(mapped(path),info);}
static int test_unlink(const char *path){CHECK(save_mode);if((save_backup_unlink_error&&!strcmp(path,"/sdcard/Machine.bak"))||(save_pos_backup_unlink_error&&!strcmp(path,"/sdcard/POS.bak"))){errno=EIO;return -1;}mutations++;return unlink(mapped(path));}
static int test_rename(const char *from,const char *to){
 CHECK(save_mode);rename_calls++;if(rename_fail_mask&(1U<<rename_calls)){errno=EIO;return -1;}
 char a[512],b[512];snprintf(a,sizeof(a),"%s",mapped(from));snprintf(b,sizeof(b),"%s",mapped(to));
 struct stat info; /* FatFS deliberately lacks POSIX overwrite-by-rename. */
 if(stat(b,&info)==0){errno=EEXIST;return -1;}mutations++;return rename(a,b);
}
static FILE *test_open(const char *path,const char *mode) {
 if(save_mode){CHECK(!strcmp(mode,"rb")||!strcmp(mode,"r"));if(save_open_error){errno=EIO;return NULL;}FILE *f=fopen(mapped(path),mode);if(!strcmp(path,"/sdcard/POS.ini"))pos_file=f;return f;}
 if(!strcmp(path,"/sdcard/POS.ini")||!strcmp(path,"/config/POS.ini")){
  CHECK(loading_machine&&!strcmp(mode,"r"));pos_opens++;if(pos_missing){errno=ENOENT;return NULL;}
  FILE *f=tmpfile();CHECK(f);CHECK(fwrite(pos_content,1,pos_size,f)==pos_size);rewind(f);return f;
 }
 CHECK(!strcmp(mode,"r")); CHECK(!strcmp(path, loading_machine ? (sd_result||pin_result||ldo_result?"/config/Machine.ini":"/sdcard/Machine.ini") : (sd_result||pin_result||ldo_result?"/config/Network.ini":"/sdcard/Network.ini"))); opens++;
 if(missing){errno=missing_errno;return NULL;}
 FILE *f=tmpfile();CHECK(f!=NULL); CHECK(fwrite(content,1,content_size,f)==content_size); rewind(f);return f;
}
static size_t test_read(void *p,size_t size,size_t count,FILE *f){
 CHECK(size==1);if(!save_mode)CHECK(count==4097);size_t got=fread(p,size,count,f);
 if(save_mode&&save_corrupt_read&&count<4097&&got){((unsigned char*)p)[0]^=1;save_corrupt_read=false;}return got;
}
static int test_error(FILE *f){return read_error?1:ferror(f);}
static int test_close(FILE *f){closes++;bool pos=f==pos_file;if(pos)pos_file=NULL;int r=fclose(f);if(save_mode){if(pos)return r;save_close_count++;return save_close_count==save_close_fail_at?-1:r;}return close_error?-1:r;}
static void *test_malloc(size_t n){CHECK(n&&n<=16384);allocations++;if(alloc_error||allocations==alloc_fail_at)return NULL;void *p=malloc(n);if(p){unsigned i;for(i=0;i<16&&allocated[i].pointer;i++){}CHECK(i<16);allocated[i].pointer=p;allocated[i].size=n;}return p;}
static void test_free(void *p){unsigned i;for(i=0;i<16&&allocated[i].pointer!=p;i++){}CHECK(i<16);const unsigned char *a=p;for(size_t j=0;j<allocated[i].size;j++)CHECK(a[j]==0);allocated[i].pointer=NULL;free(p);}
#define open test_open_fd
#define fdopen test_fdopen
#define fwrite test_write
#define fflush test_flush
#define fsync test_sync
#define stat(path,info) test_stat(path,info)
#define lstat(path,info) test_lstat(path,info)
#define unlink test_unlink
#define rename test_rename
#define fopen test_open
#define fread test_read
#define ferror test_error
#define fclose test_close
#define malloc test_malloc
#define free test_free
#include "../../src/firmware/main/p4_storage.c"
#undef open
#undef fdopen
#undef fwrite
#undef fflush
#undef fsync
#undef stat
#undef lstat
#undef unlink
#undef rename
#undef fopen
#undef fread
#undef ferror
#undef fclose
#undef malloc
#undef free
esp_err_t gpio_set_level(int pin,int level){CHECK(pin==45&&level==0);return pin_result;}
esp_err_t gpio_config(const gpio_config_t *p){CHECK(p->pin_bit_mask==(UINT64_C(1)<<45));CHECK(p->mode==GPIO_MODE_OUTPUT);return pin_result;}
esp_err_t sd_pwr_ctrl_new_on_chip_ldo(const sd_pwr_ctrl_ldo_config_t *p,sd_pwr_ctrl_handle_t *out){CHECK(p->ldo_chan_id==4);if(ldo_result)return ldo_result;*out=(void*)1;return 0;}
esp_err_t sd_pwr_ctrl_del_on_chip_ldo(sd_pwr_ctrl_handle_t p){CHECK(p==(void*)1);deletes++;return 0;}
esp_err_t esp_vfs_fat_sdmmc_mount(const char *path,const sdmmc_host_t *h,const sdmmc_slot_config_t *s,const esp_vfs_fat_sdmmc_mount_config_t *m,sdmmc_card_t **card){
 sd_calls++;CHECK(!strcmp(path,"/sdcard"));CHECK(h->slot==0&&h->max_freq_khz==5000&&h->pwr_ctrl_handle==(void*)1);CHECK(!(h->flags&(8U|16U))&&(h->flags&32U));
 CHECK(s->width==4&&s->clk==43&&s->cmd==44&&s->d0==39&&s->d1==40&&s->d2==41&&s->d3==42);CHECK(s->d4==-1&&s->d5==-1&&s->d6==-1&&s->d7==-1&&s->cd==-1&&s->wp==-1);CHECK(s->flags==1);
 CHECK(!m->format_if_mount_failed&&m->max_files==4&&m->allocation_unit_size==0&&m->disk_status_check_enable&&!m->use_one_fat);if(!sd_result)*card=&fake_card;return sd_result;
}
esp_err_t esp_vfs_spiffs_register(const esp_vfs_spiffs_conf_t *p){flash_calls++;CHECK(!strcmp(p->partition_label,"reserved")&&!strcmp(p->base_path,"/config"));CHECK(!p->format_if_mount_failed&&p->max_files==2);return flash_result;}
const char *esp_err_to_name(esp_err_t x){return x?"ESP_FAIL":"ESP_OK";}
static void reset(void){pos_file=NULL;pos_missing=true;pos_opens=0;pos_size=0;alloc_fail_at=0;save_mode=false;attempted=false;network_missing=false;machine_attempted=false;machine_path=NULL;sd_card=NULL;sd_power=NULL;sd_result=flash_result=pin_result=ldo_result=0;missing_errno=ENOENT;sd_calls=flash_calls=opens=closes=deletes=allocations=0;missing=read_error=close_error=alloc_error=loading_machine=false;memcpy(content,valid,sizeof(valid)-1);content_size=sizeof(valid)-1;}
static void machine_cleared(const P4MachineSettings *s){CHECK(s->status==P4_SETTINGS_INVALID);CHECK(!s->present_keys&&!s->run_current_ma&&!s->hold_current_ma&&!s->supply_voltage_mv&&!s->full_steps_per_rev);}
static void machine_content(void){loading_machine=true;memcpy(content,machine_valid,sizeof(machine_valid)-1);content_size=sizeof(machine_valid)-1;}
static void cleared(const P4Settings *s){CHECK(s->status==P4_SETTINGS_INVALID);CHECK(!s->mode&&!s->present_keys);for(size_t i=0;i<sizeof(s->ssid);i++)CHECK(!s->ssid[i]);for(size_t i=0;i<sizeof(s->password);i++)CHECK(!s->password[i]);for(size_t i=0;i<sizeof(s->admin_key);i++)CHECK(!s->admin_key[i]);}
static void load_tests(void){P4Settings out;char source[64];PipNcDiagnostic error={0};
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!strcmp(source,P4_SD_PATH)&&!error.id);CHECK(out.status==P4_SETTINGS_VALID&&!strcmp(out.ssid,"storage-test"));CHECK(sd_calls==1&&!flash_calls&&opens==1&&closes==1&&sd_card==&fake_card&&sd_power==(void*)1&&!deletes);
 CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(sd_calls==1&&opens==1&&source[0]==0);
 reset();missing=true;memset(&out,0xff,sizeof(out));CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls&&!strcmp(source,P4_SD_PATH)&&!closes);
 reset();content[0]='?';CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls);
 reset();content[10]=0;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls);
 reset();content_size=4097;memset(content,'#',content_size);CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(error.id==PIPNC_DIAG_STORAGE_FILE_LIMIT&&!flash_calls);
 reset();content[content_size++]='#';memset(content+content_size,'x',4096-content_size);content_size=4096;CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!flash_calls);
 reset();sd_result=ESP_FAIL;CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!strcmp(source,P4_FLASH_PATH)&&flash_calls==1&&deletes==1&&sd_card==NULL&&sd_power==NULL);
 reset();sd_result=flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!opens&&!source[0]&&flash_calls==1&&deletes==1);
 reset();pin_result=ESP_FAIL;CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!sd_calls&&flash_calls==1&&!deletes);
 reset();ldo_result=ESP_FAIL;CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!sd_calls&&flash_calls==1&&!deletes);
 reset();read_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls&&closes==1);
 reset();close_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls&&closes==1);
 reset();alloc_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));cleared(&out);CHECK(!flash_calls&&closes==1&&allocations==1);
 reset();CHECK(!p4_storage_load(&out,source,2,&error));cleared(&out);CHECK(!opens&&!source[0]&&!flash_calls);
 reset();CHECK(!p4_storage_load(NULL,source,sizeof(source),&error));CHECK(!attempted&&!sd_calls);CHECK(!p4_storage_load(&out,NULL,1,&error));cleared(&out);CHECK(!attempted&&!sd_calls);
 reset();CHECK(p4_storage_load(&out,NULL,0,NULL));CHECK(out.status==P4_SETTINGS_VALID);

 P4MachineSettings machine;P4Settings preserved;
 reset();CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(!machine_attempted&&!sd_calls&&!flash_calls&&!opens);
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();CHECK(p4_storage_load_machine(&machine,source,sizeof(source),&error));CHECK(!strcmp(source,P4_SD_MACHINE_PATH));CHECK(machine.status==P4_SETTINGS_VALID&&machine.run_current_ma==4200&&machine.hold_current_ma==2100&&machine.supply_voltage_mv==48000&&machine.full_steps_per_rev==200);CHECK(!memcmp(&out,&preserved,sizeof(out))&&sd_calls==1&&!flash_calls&&opens==2);
 CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(opens==2&&!memcmp(&out,&preserved,sizeof(out)));
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();missing=true;CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(!strcmp(source,P4_SD_MACHINE_PATH)&&sd_calls==1&&!flash_calls&&!memcmp(&out,&preserved,sizeof(out)));
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();content[0]='?';CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(sd_calls==1&&!flash_calls&&!memcmp(&out,&preserved,sizeof(out)));
 reset();sd_result=ESP_FAIL;CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();CHECK(p4_storage_load_machine(&machine,source,sizeof(source),&error));CHECK(!strcmp(source,P4_FLASH_MACHINE_PATH)&&sd_calls==1&&flash_calls==1&&opens==2&&!memcmp(&out,&preserved,sizeof(out)));
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();content_size=4097;memset(content,'#',content_size);CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(!flash_calls&&!memcmp(&out,&preserved,sizeof(out)));
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));preserved=out;machine_content();content[content_size++]='#';memset(content+content_size,'x',4096-content_size);content_size=4096;CHECK(p4_storage_load_machine(&machine,source,sizeof(source),&error));CHECK(!flash_calls&&!memcmp(&out,&preserved,sizeof(out)));
 reset();sd_result=flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));machine_cleared(&machine);CHECK(sd_calls==1&&flash_calls==1&&!opens);

 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();missing=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(p4_storage_network_missing()&&!flash_calls);
 reset();missing=true;missing_errno=EIO;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing()&&!flash_calls);
 reset();content[0]='?';CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing()&&!flash_calls);
 reset();read_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();close_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();alloc_error=true;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++){const int unavailable[]={ESP_FAIL,ESP_ERR_TIMEOUT,ESP_ERR_NOT_FOUND};reset();sd_result=unavailable[a];flash_result=unavailable[b];CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(p4_storage_network_missing()&&!opens);}
 reset();sd_result=ESP_ERR_NO_MEM;flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();sd_result=ESP_FAIL;flash_result=ESP_ERR_NO_MEM;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();pin_result=ESP_FAIL;flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();ldo_result=ESP_FAIL;flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();sd_result=42;flash_result=ESP_FAIL;CHECK(!p4_storage_load(&out,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 reset();CHECK(p4_storage_load(&out,source,sizeof(source),&error));machine_content();missing=true;CHECK(!p4_storage_load_machine(&machine,source,sizeof(source),&error));CHECK(!p4_storage_network_missing());
 return;
}

static void remove_known_files(void){
 const char *names[]={"Machine.ini","Machine.tmp","Machine.bak","POS.ini","POS.tmp","POS.bak","Network.ini","Network.tmp","Network.bak"};char path[512];
 for(unsigned i=0;i<sizeof(names)/sizeof(*names);i++){snprintf(path,sizeof(path),"%s/%s",save_root,names[i]);unlink(path);}
}
static void save_setup(void){
 reset();remove_known_files();save_mode=true;attempted=true;sd_card=&fake_card;machine_path=P4_SD_MACHINE_PATH;
 save_write_error=save_flush_error=save_sync_error=save_open_error=save_fdopen_error=save_corrupt_read=save_backup_unlink_error=save_pos_backup_unlink_error=false;
 save_close_count=save_close_fail_at=save_stat_count=save_stat_fail_at=rename_calls=rename_fail_mask=mutations=0;
 save_stat_failure_errno=EIO;
 FILE *f=fopen(mapped(P4_SD_MACHINE_PATH),"wb");CHECK(f);CHECK(fwrite(machine_split,1,strlen(machine_split),f)==strlen(machine_split));CHECK(fclose(f)==0);
 f=fopen(mapped(P4_SD_POS_PATH),"wb");CHECK(f);CHECK(fwrite(pos_empty,1,strlen(pos_empty),f)==strlen(pos_empty));CHECK(!fclose(f));
}
static bool file_equals(const char *name,const char *expected){
 char path[512],data[4097];snprintf(path,sizeof(path),"%s/%s",save_root,name);FILE *f=fopen(path,"rb");if(!f)return false;
 size_t n=fread(data,1,sizeof(data),f);CHECK(!ferror(f)&&!fclose(f));return n==strlen(expected)&&!memcmp(data,expected,n);
}
static bool file_exists(const char *name){char p[512];snprintf(p,sizeof(p),"%s/%s",save_root,name);struct stat info;return stat(p,&info)==0;}
static void save_tests(void){
 const char updated[]="[machine]\nversion=2\n\n[drive]\nrun_current_ma=4000\nhold_current_ma=1000\nsupply_voltage_mv=48000\nfull_steps_per_rev=200\n";
 PipNcDiagnostic error={0};P4MachineSettings out,before;memset(&before,0x5a,sizeof(before));
 char pattern[]="/tmp/pipnc-p4-storage-XXXXXX";char *dir=mkdtemp(pattern);CHECK(dir);snprintf(save_root,sizeof(save_root),"%s",dir);
 save_setup();out=before;CHECK(p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(!error.id&&out.run_current_ma==4000&&out.hold_current_ma==1000&&!out.motion_config_valid);
 CHECK(file_equals("Machine.ini",updated)&&!file_exists("Machine.tmp")&&!file_exists("Machine.bak"));CHECK(rename_calls==2);
 for(unsigned failure=0;failure<13;failure++){
  save_setup();out=before;
  switch(failure){case 0:save_open_error=true;break;case 1:save_fdopen_error=true;break;case 2:save_write_error=true;break;case 3:save_flush_error=true;break;case 4:save_sync_error=true;break;case 5:save_close_fail_at=1;break;case 6:save_close_fail_at=2;break;case 7:save_corrupt_read=true;break;case 8:save_stat_fail_at=1;break;case 9:save_stat_fail_at=2;break;case 10:rename_fail_mask=1U<<1;break;case 11:rename_fail_mask=1U<<2;break;case 12:machine_path=P4_FLASH_MACHINE_PATH;break;}
  CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(error.id&&!memcmp(&out,&before,sizeof(out)));
  if(failure>=2&&failure<=7){const unsigned stages[]={PIPNC_STAGE_WRITE,PIPNC_STAGE_FLUSH,PIPNC_STAGE_SYNC,PIPNC_STAGE_CLOSE,PIPNC_STAGE_READBACK_CLOSE,PIPNC_STAGE_READBACK_MISMATCH};CHECK(error.id==PIPNC_DIAG_STORAGE_WRITE_READBACK&&error.stage==stages[failure-2]);CHECK((error.fields&PIPNC_DIAG_HAS_ERRNO)&&error.data.io.error==0);}
  CHECK(file_equals("Machine.ini",machine_split)&&!file_exists("Machine.tmp")&&!file_exists("Machine.bak"));
 }
 save_setup();out=before;rename_fail_mask=(1U<<2)|(1U<<3);
 CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK((error.id==PIPNC_DIAG_STORAGE_EXCHANGE_ROLLBACK_FAILED)&&!memcmp(&out,&before,sizeof(out)));
 CHECK(!file_exists("Machine.ini")&&file_equals("Machine.bak",machine_split)&&!file_exists("Machine.tmp"));
 unsigned prior=mutations;CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(mutations==prior&&file_equals("Machine.bak",machine_split));
 save_setup();out=before;save_backup_unlink_error=true;P4StorageCommit commit;
 CHECK(p4_storage_save_machine_result(updated,sizeof(updated)-1,&out,&commit,&error));CHECK(commit.committed&&commit.cleanup_required&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED&&commit.message.fields==P4_MSG_PARAM_ACTUAL&&commit.message.actual==EIO&&!error.id&&out.run_current_ma==4000);
 CHECK(file_equals("Machine.ini",updated)&&file_equals("Machine.bak",machine_split));
 prior=mutations;CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(mutations==prior);
 save_setup();out=before;CHECK(!p4_storage_save_machine("[drive]\nrun_current_ma=9999",26,&out,&error));CHECK(!mutations&&!memcmp(&out,&before,sizeof(out)));CHECK(file_equals("Machine.ini",machine_split));
 save_setup();out=before;CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,NULL,&error));CHECK(!mutations);
 save_setup();out=before;CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,NULL,NULL));CHECK(!mutations);
 save_setup();CHECK(unlink(mapped(P4_SD_MACHINE_PATH))==0);out=before;
 CHECK(p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(out.run_current_ma==4000&&rename_calls==1&&file_equals("Machine.ini",updated));
 save_setup();FILE *f=fopen(mapped("/sdcard/Machine.tmp"),"wb");CHECK(f);CHECK(fwrite("stale",1,5,f)==5&&!fclose(f));out=before;
 CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(file_equals("Machine.tmp","stale")&&file_equals("Machine.ini",machine_split));
 save_setup();f=fopen(mapped("/sdcard/Machine.bak"),"wb");CHECK(f);CHECK(fwrite("saved",1,5,f)==5&&!fclose(f));out=before;
 CHECK(!p4_storage_save_machine(updated,sizeof(updated)-1,&out,&error));CHECK(!mutations&&file_equals("Machine.bak","saved"));
 remove_known_files();CHECK(rmdir(save_root)==0);save_mode=false;
}
static void write_artifact(const char *path,const char *text){FILE *f=fopen(mapped(path),"wb");CHECK(f);CHECK(fwrite(text,1,strlen(text),f)==strlen(text));CHECK(!fclose(f));}
static void network_save_tests(void){
 char pattern[]="/tmp/pipnc-p4-network-XXXXXX";char *dir=mkdtemp(pattern);CHECK(dir);
 snprintf(save_root,sizeof(save_root),"%s",dir);
 const char ini[]="[wifi]\nmode=station\nssid=old\npassword=synthetic-password\n"
                  "[web]\nadmin_key=0123456789abcdef0123456789abcdef0123456789abcdef\n"
                  "[network]\nhostname=espnc\n";
 P4Settings expected,after;PipNcDiagnostic error={0};P4StorageCommit commit;
 save_setup();write_artifact(P4_SD_PATH,ini);
 CHECK(p4_settings_parse(&expected,ini,sizeof(ini)-1,&error));
 CHECK(!p4_storage_save_network(&expected,P4_SETTINGS_STATION,"old","pipnc.local",NULL,&commit,&error));
 CHECK(!mutations&&!commit.committed&&!strcmp(expected.hostname,"espnc"));
 CHECK(!p4_storage_save_network(&expected,P4_SETTINGS_STATION,"a\nb","pipnc",NULL,&commit,&error));
 CHECK(!mutations&&!commit.committed&&file_equals("Network.ini",ini));
 rename_fail_mask=1U<<2;
 CHECK(!p4_storage_save_network(&expected,P4_SETTINGS_AP,"test","pipnc",NULL,&commit,&error));
 CHECK(!commit.committed&&file_equals("Network.ini",ini)&&!strcmp(expected.hostname,"espnc"));
 rename_fail_mask=0;
 CHECK(p4_storage_save_network(&expected,P4_SETTINGS_STATION," spaced \"name\" ","pipnc",NULL,&commit,&error));
 CHECK(commit.committed&&!commit.cleanup_required&&!strcmp(expected.hostname,"pipnc")&&
       !strcmp(expected.ssid," spaced \"name\" ")&&!strcmp(expected.password,"synthetic-password")&&
       !strcmp(expected.admin_key,"0123456789abcdef0123456789abcdef0123456789abcdef"));
 CHECK(read_configuration(&after,P4_SD_PATH,false,NULL,&error)&&!memcmp(&expected,&after,sizeof(expected)));
 CHECK(p4_storage_save_network(&expected,P4_SETTINGS_AP,"Hotspot","pipnc","",&commit,&error));
 CHECK(commit.committed&&expected.mode==P4_SETTINGS_AP&&!expected.password[0]);
 unsigned prior=mutations;
 CHECK(!p4_storage_save_network(&after,P4_SETTINGS_AP,"Other","pipnc",NULL,&commit,&error));
 CHECK(error.id==PIPNC_DIAG_STORAGE_NETWORK_REVISION&&!commit.committed&&mutations==prior);
 CHECK(file_equals("Machine.ini",machine_split)&&file_equals("POS.ini",pos_empty));
 remove_known_files();CHECK(!rmdir(save_root));save_mode=false;
}
static void status_recovery_tests(void){
 char pattern[]="/tmp/pipnc-p4-status-XXXXXX";char *dir=mkdtemp(pattern);CHECK(dir);snprintf(save_root,sizeof(save_root),"%s",dir);
 PipNcDiagnostic error={0};P4StorageMachineStatus status;P4MachineSettings out,before;memset(&before,0x5a,sizeof(before));
 save_setup();unsigned prior=mutations;
 CHECK(p4_storage_machine_status(&status,&error));CHECK(status.selected_sd&&!status.recovery_required&&status.can_keep_current&&!status.can_restore_backup);
 CHECK(status.ini.exists&&status.ini.regular&&status.ini.read_ok&&status.ini.valid&&status.ini.stat_result==0&&!status.ini.stat_errno&&!status.ini.io_errno);
 CHECK(status.ini.size_bytes==strlen(machine_split)&&!status.ini.error.id);CHECK(!status.tmp.exists&&status.tmp.stat_result==-1&&status.tmp.stat_errno==ENOENT);
 CHECK(!status.bak.exists&&status.bak.stat_errno==ENOENT&&mutations==prior);
 out=before;CHECK(p4_storage_machine_recover(false,&out,&error));CHECK(out.status==P4_SETTINGS_VALID&&out.run_current_ma==4200&&mutations==prior);
 save_setup();write_artifact("/sdcard/Machine.tmp","incomplete");write_artifact("/sdcard/Machine.bak","invalid");
 CHECK(p4_storage_machine_status(&status,&error));CHECK(status.ini.valid&&status.tmp.exists&&!status.tmp.valid&&status.bak.exists&&!status.bak.valid&&status.can_keep_current&&status.recovery_required);
 out=before;CHECK(p4_storage_machine_recover(false,&out,&error));CHECK(out.run_current_ma==4200&&file_equals("Machine.ini",machine_split)&&!file_exists("Machine.tmp")&&!file_exists("Machine.bak"));
 save_setup();CHECK(!unlink(mapped(P4_SD_MACHINE_PATH)));write_artifact("/sdcard/Machine.bak",machine_split);write_artifact("/sdcard/Machine.tmp","partial");
 CHECK(p4_storage_machine_status(&status,&error));CHECK(status.ini.stat_errno==ENOENT&&status.bak.valid&&status.can_restore_backup&&!status.can_keep_current);
 out=before;CHECK(p4_storage_machine_recover(true,&out,&error));CHECK(out.run_current_ma==4200&&file_equals("Machine.ini",machine_split)&&!file_exists("Machine.tmp")&&!file_exists("Machine.bak"));
 save_setup();CHECK(!unlink(mapped(P4_SD_MACHINE_PATH)));write_artifact("/sdcard/Machine.tmp",machine_split);
 CHECK(p4_storage_machine_status(&status,&error));CHECK(status.tmp.valid&&!status.can_restore_backup&&!status.can_keep_current);prior=mutations;
 out=before;CHECK(!p4_storage_machine_recover(false,&out,&error));CHECK(!p4_storage_machine_recover(true,&out,&error));CHECK(!memcmp(&out,&before,sizeof(out))&&mutations==prior&&file_equals("Machine.tmp",machine_split)&&!file_exists("Machine.ini"));
 save_setup();write_artifact(P4_SD_MACHINE_PATH,"invalid");write_artifact("/sdcard/Machine.bak",machine_split);prior=mutations;
 CHECK(p4_storage_machine_status(&status,&error));CHECK(!status.ini.valid&&status.bak.valid&&!status.can_keep_current&&!status.can_restore_backup);
 out=before;CHECK(!p4_storage_machine_recover(false,&out,&error));CHECK(!p4_storage_machine_recover(true,&out,&error));CHECK(mutations==prior&&file_equals("Machine.ini","invalid")&&file_equals("Machine.bak",machine_split));
 /* Missing is ONLY a failed stat with ENOENT. Retain exact diagnostic errno0. */
 const int failures[]={0,EIO,EINVAL,ENOMEM};
 for(unsigned i=0;i<sizeof(failures)/sizeof(*failures);i++){
  save_setup();save_stat_fail_at=3;save_stat_failure_errno=failures[i];prior=mutations;
  CHECK(p4_storage_machine_status(&status,&error));CHECK(status.ini.valid&&status.bak.stat_result==-1&&status.bak.stat_errno==failures[i]&&!status.bak.exists&&status.bak.error.id);
  CHECK(!status.can_keep_current&&!status.can_restore_backup&&status.recovery_required&&mutations==prior);
  save_stat_count=0;out=before;CHECK(!p4_storage_machine_recover(false,&out,&error));CHECK(mutations==prior&&!memcmp(&out,&before,sizeof(out)));
  save_stat_count=0;out=before;CHECK(!p4_storage_machine_recover(true,&out,&error));CHECK(mutations==prior&&!memcmp(&out,&before,sizeof(out)));
 }
 save_setup();save_open_error=true;CHECK(p4_storage_machine_status(&status,&error));CHECK(status.ini.exists&&!status.ini.valid&&!status.ini.read_ok&&status.ini.io_errno==EIO&&!status.can_keep_current);
 save_setup();save_close_fail_at=1;CHECK(p4_storage_machine_status(&status,&error));CHECK(!status.ini.valid&&!status.ini.read_ok&&!status.can_keep_current);
 save_setup();alloc_error=true;CHECK(p4_storage_machine_status(&status,&error));CHECK(status.ini.io_errno==ENOMEM&&!status.ini.valid&&!status.can_keep_current);alloc_error=false;
 save_setup();CHECK(!unlink(mapped(P4_SD_MACHINE_PATH)));write_artifact("/sdcard/Machine.bak",machine_split);rename_fail_mask=1U<<1;out=before;
 CHECK(!p4_storage_machine_recover(true,&out,&error));CHECK(file_equals("Machine.bak",machine_split)&&!file_exists("Machine.ini")&&!memcmp(&out,&before,sizeof(out)));
 save_setup();write_artifact("/sdcard/Machine.bak",machine_split);save_backup_unlink_error=true;out=before;
 CHECK(!p4_storage_machine_recover(false,&out,&error));CHECK(file_equals("Machine.ini",machine_split)&&file_equals("Machine.bak",machine_split)&&!memcmp(&out,&before,sizeof(out)));
 save_setup();CHECK(!unlink(mapped("/sdcard/Machine.bak"))||errno==ENOENT);char target[512];snprintf(target,sizeof(target),"%s/foreign",save_root);CHECK(!symlink(target,mapped("/sdcard/Machine.bak")));
 CHECK(p4_storage_machine_status(&status,&error));CHECK(status.bak.exists&&!status.bak.regular&&!status.can_keep_current&&!status.can_restore_backup);
 save_setup();machine_path=P4_FLASH_MACHINE_PATH;prior=mutations;CHECK(!p4_storage_machine_status(&status,&error));out=before;CHECK(!p4_storage_machine_recover(false,&out,&error));CHECK(!mutations&&!memcmp(&out,&before,sizeof(out)));
 CHECK(!p4_storage_machine_status(NULL,&error));CHECK(!p4_storage_machine_status(&status,NULL));CHECK(!p4_storage_machine_recover(false,NULL,&error));CHECK(!p4_storage_machine_recover(false,NULL,NULL));
 remove_known_files();CHECK(!rmdir(save_root));save_mode=false;
}
static P4MachineSettings full_pos_fixture(void){
 FILE *f=fopen("src/firmware/Machine.example.ini","rb");CHECK(f);char text[4097];PipNcDiagnostic error={0};size_t n=fread(text,1,sizeof(text),f);CHECK(n<=4096&&!ferror(f)&&!fclose(f));
 P4MachineSettings m;CHECK(p4_machine_settings_parse(&m,text,n,&error)&&m.motion_config_valid);
 for(unsigned p=0;p<6;p++){m.position[p].present=true;m.position[p].present_keys=7;
  for(unsigned a=0;a<3;a++)m.position[p].requested_mm[a]=10.*(p+1)+a+0.000123456789;
 }
 m.position[0].requested_mm[1]=-0.;m.workspace.present=true;m.workspace.present_keys=2047;
 m.workspace.selected[0]=1;m.workspace.selected[1]=2;m.workspace.selected[2]=3;
 m.workspace.min_slot[0]=1;m.workspace.max_slot[1]=6;m.workspace.z_guard=true;m.workspace.limits_enabled=true;
 CHECK(p4_machine_settings_rederive(&m,&error));return m;
}
static void pair_matches(const P4MachineSettings *expected){
 P4MachineSettings loaded;PipNcDiagnostic error={0};bool split=false,present=false;unsigned prior=mutations;
 CHECK(read_machine_pair(&loaded,&split,&present,&error)&&split&&present);
 CHECK(same_pos(expected,&loaded));CHECK(!memcmp(expected->position,loaded.position,sizeof(loaded.position)));
 CHECK(!memcmp(&expected->workspace,&loaded.workspace,sizeof(loaded.workspace))&&mutations==prior);
}
static void pos_split_tests(void){
 char pattern[]="/tmp/pipnc-p4-pos-XXXXXX";char *dir=mkdtemp(pattern);CHECK(dir);snprintf(save_root,sizeof(save_root),"%s",dir);
 char legacy[4097],core[4097],pos[4097],payload[4097],changed[4097];PipNcDiagnostic error={0};P4MachineSettings before,out,m=full_pos_fixture();
 CHECK(p4_machine_settings_serialize(&m,legacy,sizeof(legacy),&error));
 CHECK(p4_machine_settings_serialize_core(&m,core,sizeof(core),&error));
 CHECK(p4_pos_settings_serialize(&m,pos,sizeof(pos),&error));
 /* The read path must remain mutation-free, including a fully empty legacy. */
 save_setup();write_artifact(P4_SD_MACHINE_PATH,machine_valid);CHECK(!unlink(mapped(P4_SD_POS_PATH)));unsigned prior=mutations;
 bool split=false,present=true;CHECK(read_machine_pair(&out,&split,&present,&error)&&!split&&!present);
 CHECK(!out.workspace.present&&!out.position[0].present&&mutations==prior);before=out;
 CHECK(p4_storage_migrate_pos(&out,&error));CHECK(file_equals("POS.ini",pos_empty)&&file_equals("Machine.ini",machine_split));
 CHECK(same_pos(&before,&out)&&!memcmp(&before.workspace,&out.workspace,sizeof(out.workspace)));pair_matches(&out);
 /* Preserve all requested mm (not count reconstructions), selectors, bounds. */
 save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);CHECK(!unlink(mapped(P4_SD_POS_PATH)));prior=mutations;
 CHECK(read_machine_pair(&out,&split,&present,&error)&&!split&&!present&&same_pos(&m,&out)&&mutations==prior);
 CHECK(p4_storage_migrate_pos(&out,&error));CHECK(file_equals("POS.ini",pos)&&file_equals("Machine.ini",core));pair_matches(&m);
 prior=mutations;CHECK(p4_storage_migrate_pos(&out,&error)&&mutations==prior);
 /* Each normal action commits exactly its own file. */
 out.position[3].requested_mm[0]=41.23456789012345;CHECK(p4_machine_settings_rederive(&out,&error));
 CHECK(p4_storage_save_pos(&out,&out,&error));CHECK(file_equals("Machine.ini",core));
 CHECK(p4_pos_settings_serialize(&out,changed,sizeof(changed),&error)&&file_equals("POS.ini",changed));pair_matches(&out);
 out.axis[0].kv=6.;CHECK(p4_machine_settings_rederive(&out,&error));
 CHECK(p4_machine_settings_serialize(&out,payload,sizeof(payload),&error));
 CHECK(p4_storage_save_machine(payload,strlen(payload),&out,&error));CHECK(file_equals("POS.ini",changed)&&out.axis[0].kv==6.);pair_matches(&out);
 out.axis[0].mm_per_rev=20.;CHECK(p4_machine_settings_rederive(&out,&error));
 CHECK(p4_machine_settings_serialize(&out,payload,sizeof(payload),&error));
 CHECK(p4_storage_save_machine(payload,strlen(payload),&out,&error));CHECK(file_equals("POS.ini",changed)&&out.axis[0].counts_per_mm==640);pair_matches(&out);
 CHECK(p4_machine_settings_serialize_core(&out,core,sizeof(core),&error));
 before=out;out.position[0].requested_mm[0]=12.;CHECK(p4_machine_settings_rederive(&out,&error));
 CHECK(p4_machine_settings_serialize(&out,payload,sizeof(payload),&error));prior=mutations;
 CHECK(!p4_storage_save_machine(payload,strlen(payload),&out,&error)&&mutations==prior&&file_equals("POS.ini",changed)&&file_equals("Machine.ini",core));
 out=before;out.axis[0].kv=7.;CHECK(p4_machine_settings_rederive(&out,&error));prior=mutations;
 CHECK(!p4_storage_save_pos(&out,&out,&error)&&mutations==prior&&file_equals("Machine.ini",core));
 /* Missing/corrupt/conflicting POS is never a request to erase old values. */
 const char *invalid[]={"bad","[pos]\nversion=2\n","[pos]\nversion=1\n[position.A]\nx_mm=1\ny_mm=2\n"};
 for(unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++){
  save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);write_artifact(P4_SD_POS_PATH,invalid[i]);prior=mutations;out=m;
  CHECK(!read_machine_pair(&out,&split,&present,&error));out=m;
  CHECK(!p4_storage_migrate_pos(&out,&error)&&mutations==prior&&same_pos(&out,&m)&&file_equals("Machine.ini",legacy)&&file_equals("POS.ini",invalid[i]));
 }
 save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);prior=mutations;out=m;
 CHECK(!p4_storage_migrate_pos(&out,&error)&&(error.id==PIPNC_DIAG_STORAGE_POS_LEGACY_CONFLICT)&&mutations==prior&&file_equals("Machine.ini",legacy));
 save_setup();CHECK(!unlink(mapped(P4_SD_POS_PATH)));prior=mutations;CHECK(!read_machine_pair(&out,&split,&present,&error));CHECK(!p4_storage_migrate_pos(&out,&error)&&mutations==prior);
 save_setup();write_artifact(P4_SD_MACHINE_PATH,core);strcpy(payload,pos);char *tail=strstr(payload,"\n[position.F]");CHECK(tail);*tail=0;write_artifact(P4_SD_POS_PATH,payload);prior=mutations;
 CHECK(!p4_storage_migrate_pos(&out,&error)&&(error.resource==PIPNC_RESOURCE_POS)&&mutations==prior&&file_equals("POS.ini",payload));
 /* A power cut after POS commit and before Machine cleanup is recoverable,
  * but no missing Machine file or temporary is promoted automatically. */
 for(unsigned failure=1;failure<=3;failure++){
  save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);CHECK(!unlink(mapped(P4_SD_POS_PATH)));out=m;rename_calls=0;rename_fail_mask=1U<<failure;
  CHECK(!p4_storage_migrate_pos(&out,&error)&&same_pos(&out,&m)&&file_equals("Machine.ini",legacy));
  CHECK(failure==1?!file_exists("POS.ini"):file_equals("POS.ini",pos));
  rename_fail_mask=0;CHECK(p4_storage_migrate_pos(&out,&error));pair_matches(&m);
 }
 save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);write_artifact(P4_SD_POS_PATH,pos);rename_calls=0;
 CHECK(p4_storage_migrate_pos(&out,&error)&&rename_calls==2);pair_matches(&m);
 save_setup();write_artifact(P4_SD_POS_PATH,pos);CHECK(!unlink(mapped(P4_SD_MACHINE_PATH)));write_artifact("/sdcard/Machine.bak",legacy);prior=mutations;
 CHECK(!p4_storage_migrate_pos(&out,&error)&&mutations==prior&&file_equals("Machine.bak",legacy)&&!file_exists("Machine.ini"));
 CHECK(p4_storage_machine_recover(true,&out,&error));CHECK(p4_storage_migrate_pos(&out,&error));pair_matches(&m);
 const char *artifacts[]={"/sdcard/POS.tmp","/sdcard/POS.bak","/sdcard/Machine.tmp","/sdcard/Machine.bak"};
 for(unsigned i=0;i<4;i++){save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);CHECK(!unlink(mapped(P4_SD_POS_PATH)));write_artifact(artifacts[i],"interrupted");prior=mutations;out=m;
  CHECK(!p4_storage_migrate_pos(&out,&error)&&mutations==prior&&file_equals("Machine.ini",legacy)&&!file_exists("POS.ini"));}
 /* Already-split layouts also block every known POS artifact; Machine
  * recovery cannot substitute empty values for missing/invalid POS. */
 for(unsigned i=0;i<2;i++){
  save_setup();write_artifact(artifacts[i],"interrupted");prior=mutations;before=m;out=m;
  CHECK(!p4_storage_migrate_pos(&out,&error)&&(error.resource==PIPNC_RESOURCE_POS)&&mutations==prior&&!memcmp(&out,&before,sizeof(out)));
  CHECK(!p4_storage_save_pos(&m,&out,&error)&&mutations==prior);
  CHECK(!p4_storage_save_machine(machine_split,strlen(machine_split),&out,&error)&&mutations==prior);
 }
 save_setup();write_artifact(P4_SD_POS_PATH,"invalid");prior=mutations;out=m;before=out;
 CHECK(!p4_storage_machine_recover(false,&out,&error)&&(error.resource==PIPNC_RESOURCE_POS)&&mutations==prior&&!memcmp(&out,&before,sizeof(out)));
 save_setup();CHECK(!unlink(mapped(P4_SD_POS_PATH)));prior=mutations;out=m;
 CHECK(!p4_storage_machine_recover(false,&out,&error)&&(error.resource==PIPNC_RESOURCE_POS)&&mutations==prior&&same_pos(&out,&m));
 /* Fail each allocation in migration and POS save, keeping both durable
  * documents and caller-owned aggregates unchanged. */
 save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);write_artifact(P4_SD_POS_PATH,pos);allocations=0;
 CHECK(p4_storage_migrate_pos(&out,&error));unsigned migration_allocs=allocations;
 for(unsigned failure=1;failure<=migration_allocs;failure++){
  save_setup();write_artifact(P4_SD_MACHINE_PATH,legacy);write_artifact(P4_SD_POS_PATH,pos);allocations=0;alloc_fail_at=failure;prior=mutations;before=m;out=m;
  CHECK(!p4_storage_migrate_pos(&out,&error)&&mutations==prior&&!memcmp(&before,&out,sizeof(out))&&file_equals("Machine.ini",legacy)&&file_equals("POS.ini",pos));
 }
 save_setup();write_artifact(P4_SD_MACHINE_PATH,core);write_artifact(P4_SD_POS_PATH,changed);
 CHECK(p4_machine_settings_parse(&out,core,strlen(core),&error));CHECK(p4_pos_settings_parse(&out,&out,changed,strlen(changed),&error));
 allocations=0;CHECK(p4_storage_save_pos(&out,&out,&error));unsigned pos_allocs=allocations;
 for(unsigned failure=1;failure<=pos_allocs;failure++){
  save_setup();write_artifact(P4_SD_MACHINE_PATH,core);write_artifact(P4_SD_POS_PATH,changed);allocations=0;alloc_fail_at=failure;prior=mutations;before=out;
  CHECK(!p4_storage_save_pos(&out,&out,&error)&&mutations==prior&&!memcmp(&before,&out,sizeof(out))&&file_equals("Machine.ini",core)&&file_equals("POS.ini",changed));
 }
 /* POS rollback on all I/O stages; Machine bytes and caller aggregate survive. */
 for(unsigned failure=0;failure<10;failure++){
  save_setup();write_artifact(P4_SD_MACHINE_PATH,core);write_artifact(P4_SD_POS_PATH,changed);before=m;out=m;prior=mutations;
  switch(failure){case 0:save_open_error=true;break;case 1:save_fdopen_error=true;break;case 2:save_write_error=true;break;case 3:save_flush_error=true;break;case 4:save_sync_error=true;break;case 5:save_close_fail_at=2;break;case 6:save_close_fail_at=3;break;case 7:save_corrupt_read=true;break;case 8:rename_fail_mask=1U<<1;break;case 9:rename_fail_mask=1U<<2;break;}
  /* use current core calibration with a valid new POS candidate */
  CHECK(p4_machine_settings_parse(&out,core,strlen(core),&error));
  CHECK(p4_pos_settings_parse(&out,&out,changed,strlen(changed),&error));before=out;
  out.position[4].requested_mm[2]=55.123456789;CHECK(p4_machine_settings_rederive(&out,&error));before=out;
  CHECK(!p4_storage_save_pos(&out,&out,&error)&&error.id&&!memcmp(&out,&before,sizeof(out)));
  CHECK(file_equals("Machine.ini",core)&&file_equals("POS.ini",changed)&&!file_exists("POS.tmp")&&!file_exists("POS.bak"));(void)prior;
 }
 /* A committed POS with retained backup is a successful factual receipt,
  * never an invitation to retry or replace the active RAM configuration. */
 save_setup();write_artifact(P4_SD_MACHINE_PATH,core);write_artifact(P4_SD_POS_PATH,changed);
 CHECK(p4_machine_settings_parse(&out,core,strlen(core),&error));
 CHECK(p4_pos_settings_parse(&out,&out,changed,strlen(changed),&error));
 out.position[4].requested_mm[2]=55.123456789;CHECK(p4_machine_settings_rederive(&out,&error));
 save_pos_backup_unlink_error=true;P4StorageCommit commit;
 CHECK(p4_storage_save_pos_result(&out,&out,&commit,&error));
 CHECK(commit.committed&&commit.cleanup_required&&commit.message.id==P4_MSG_STORAGE_CLEANUP_REQUIRED&&commit.message.actual==EIO&&!error.id);
 CHECK(file_exists("POS.bak")&&file_equals("Machine.ini",core));
 prior=mutations;CHECK(!p4_storage_save_pos_result(&out,&out,&commit,&error)&&!commit.committed&&mutations==prior);
 /* An explicit completely fresh configuration commits POS before Machine. */
 save_setup();CHECK(!unlink(mapped(P4_SD_MACHINE_PATH))&&!unlink(mapped(P4_SD_POS_PATH)));rename_calls=0;
 CHECK(p4_storage_save_machine(legacy,strlen(legacy),&out,&error)&&rename_calls==2&&file_equals("POS.ini",pos));pair_matches(&m);
 save_setup();CHECK(!unlink(mapped(P4_SD_MACHINE_PATH))&&!unlink(mapped(P4_SD_POS_PATH)));write_artifact("/sdcard/POS.bak","interrupted");prior=mutations;
 CHECK(!p4_storage_save_machine(legacy,strlen(legacy),&out,&error)&&mutations==prior&&!file_exists("Machine.ini")&&!file_exists("POS.ini"));
 remove_known_files();CHECK(!rmdir(save_root));save_mode=false;
}
int main(void){load_tests();save_tests();network_save_tests();status_recovery_tests();pos_split_tests();for(unsigned i=0;i<16;i++)CHECK(!allocated[i].pointer);printf("p4_storage: %u checks passed (host SDK/volume mocks; no devices)\n",checks);return 0;}
