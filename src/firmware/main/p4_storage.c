#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "p4_storage.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_err.h"
#include "esp_spiffs.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

#define P4_SD_PATH "/sdcard/Network.ini"
#define P4_FLASH_PATH "/config/Network.ini"
#define P4_SD_MACHINE_PATH "/sdcard/Machine.ini"
#define P4_FLASH_MACHINE_PATH "/config/Machine.ini"
#define P4_SD_POS_PATH "/sdcard/POS.ini"
#define P4_FLASH_POS_PATH "/config/POS.ini"
#ifdef ESP_PLATFORM
#define machine_file_stat stat
#else
#define machine_file_stat lstat
#endif

static bool attempted;
static bool machine_attempted;
static bool network_missing;
static const char *machine_path;
/* Retained for the lifetime of the mounted card, including invalid settings.
 * No teardown can disturb ESP-Hosted's later use of SDMMC slot 1. */
static sdmmc_card_t *sd_card;
static sd_pwr_ctrl_handle_t sd_power;
const char *p4_storage_sd_root(void)
{
    return sd_card != NULL && machine_path != NULL &&
        strcmp(machine_path, P4_SD_MACHINE_PATH) == 0 ? "/sdcard" : NULL;
}

static void clear_settings(P4Settings *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        out->status = P4_SETTINGS_INVALID;
    }
}

/* Do not leave password/admin-key bytes in the temporary input buffer. */
static void clear_bytes(void *data, size_t size)
{
    volatile unsigned char *p = data;
    while (size-- != 0U) {
        *p++ = 0;
    }
}

static void set_error(PipNcDiagnostic *error,uint32_t id){(void)pipnc_diagnostic_fail(error,id);}
static PipNcDiagnosticResource path_resource(const char *path){
    const char *name=strrchr(path,'/');name=name?name+1:path;
    return !strncmp(name,"Network.",8)?PIPNC_RESOURCE_NETWORK:!strncmp(name,"POS.",4)?PIPNC_RESOURCE_POS:PIPNC_RESOURCE_MACHINE;
}
static void file_error(PipNcDiagnostic *error,const char *path,uint32_t id){
    if(error&&!error->id){*error=pipnc_diagnostic(id);pipnc_diagnostic_resource(error,path_resource(path));pipnc_diagnostic_token(error,strrchr(path,'/')?strrchr(path,'/')+1:path);}
}
static void io_error(PipNcDiagnostic *error,const char *path,uint32_t id,PipNcDiagnosticStage stage,int result,int code,size_t position,size_t got,size_t want){
    if(!error||error->id)return;
    file_error(error,path,id);error->payload=PIPNC_PAYLOAD_IO;error->stage=(uint16_t)stage;
    error->fields|=PIPNC_DIAG_HAS_STAGE|PIPNC_DIAG_HAS_RESULT|PIPNC_DIAG_HAS_ERRNO|PIPNC_DIAG_HAS_POSITION|PIPNC_DIAG_HAS_GOT|PIPNC_DIAG_HAS_WANT;
    error->data.io.result=result;error->data.io.error=code;error->data.io.position=position;error->data.io.got=got;error->data.io.want=want;
}

static bool valid_parameters(const void *out, char *source, size_t source_size,
                             PipNcDiagnostic *error)
{
    if (source != NULL && source_size != 0U) {
        source[0] = '\0';
    }
    pipnc_diagnostic_clear(error);
    if (out == NULL || (source == NULL && source_size != 0U)) {
        if (error != NULL) {
            set_error(error, PIPNC_DIAG_STORAGE_LOAD_ARGUMENTS);
        }
        return false;
    }
    return true;
}

static bool set_source(char *source, size_t source_size, const char *path,
                       PipNcDiagnostic *error)
{
    if (source_size != 0U) {
        const int size = snprintf(source, source_size, "%s", path);
        if (size < 0 || (size_t)size >= source_size) {
            source[0] = '\0';
            set_error(error, PIPNC_DIAG_STORAGE_SOURCE_CAPACITY);
            return false;
        }
    }
    return true;
}

static bool filesystem_unavailable(esp_err_t result)
{
    /* Without a card-detect GPIO, these mount errors cannot distinguish an
     * absent/unformatted volume from an unresponsive one. No credentials or
     * write permission may be inferred from this classification. */
    return result == ESP_FAIL || result == ESP_ERR_TIMEOUT || result == ESP_ERR_NOT_FOUND;
}

static esp_err_t mount_sd(bool *unavailable)
{
    *unavailable = false;
    /* Q1 is a P-channel high-side switch. GPIO45 LOW supplies the card;
     * GPIO45 must never be used as SDMMC D4 or card detect on this board. */
    esp_err_t result = gpio_set_level(GPIO_NUM_45, 0);
    if (result != ESP_OK) {
        return result;
    }
    const gpio_config_t power_pin = {
        .pin_bit_mask = UINT64_C(1) << 45,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    result = gpio_config(&power_pin);
    if (result != ESP_OK) {
        return result;
    }

    const sd_pwr_ctrl_ldo_config_t power_config = {.ldo_chan_id = 4};
    result = sd_pwr_ctrl_new_on_chip_ldo(&power_config, &sd_power);
    if (result != ESP_OK) {
        return result;
    }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = 5000; /* Conservative write timing; no UHS/voltage switch. */
    host.flags &= ~(SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR);
    host.pwr_ctrl_handle = sd_power;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = GPIO_NUM_43;
    slot.cmd = GPIO_NUM_44;
    slot.d0 = GPIO_NUM_39;
    slot.d1 = GPIO_NUM_40;
    slot.d2 = GPIO_NUM_41;
    slot.d3 = GPIO_NUM_42;
    slot.d4 = GPIO_NUM_NC;
    slot.d5 = GPIO_NUM_NC;
    slot.d6 = GPIO_NUM_NC;
    slot.d7 = GPIO_NUM_NC;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    slot.flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    const esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 0,
        .disk_status_check_enable = true,
        .use_one_fat = false,
    };
    result = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mount, &sd_card);
    if (result != ESP_OK) {
        *unavailable = filesystem_unavailable(result);
        /* The mount helper owns slot-local error cleanup. Never call the
         * global sdmmc_host_deinit(), which would also affect C6 Wi-Fi. */
        sd_card = NULL;
        (void)sd_pwr_ctrl_del_on_chip_ldo(sd_power);
        sd_power = NULL;
    }
    return result;
}

static esp_err_t mount_flash(void)
{
    const esp_vfs_spiffs_conf_t config = {
        .base_path = "/config",
        .partition_label = "reserved",
        .max_files = 2,
        .format_if_mount_failed = false,
    };
    return esp_vfs_spiffs_register(&config);
}

static bool read_configuration(void *out, const char *path, bool machine, bool *split,
                                PipNcDiagnostic *error)
{
    errno = 0;
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        if (!machine && errno == ENOENT) {
            network_missing = true;
        }
        io_error(error,path,PIPNC_DIAG_STORAGE_FILE_OPEN,PIPNC_STAGE_OPEN,-1,errno,0,0,0);
        return false;
    }

    const size_t capacity = P4_SETTINGS_MAX_BYTES + 1U;
    unsigned char *input = malloc(capacity);
    if (input == NULL) {
        (void)fclose(file);
        file_error(error, path, PIPNC_DIAG_STORAGE_READ_MEMORY);
        return false;
    }
    errno=0;const size_t length = fread(input, 1, capacity, file);
    const int read_code=errno;const bool read_failed = ferror(file) != 0;
    errno=0;const int close_result = fclose(file),close_code=errno;
    bool valid = false;
    if (read_failed || close_result != 0) {
        io_error(error,path,PIPNC_DIAG_STORAGE_FILE_READ,read_failed?PIPNC_STAGE_READ:PIPNC_STAGE_CLOSE,read_failed?-1:close_result,read_failed?read_code:close_code,length,0,capacity);
    } else if (length > P4_SETTINGS_MAX_BYTES) {
        io_error(error,path,PIPNC_DIAG_STORAGE_FILE_LIMIT,PIPNC_STAGE_READ,0,0,0,length,P4_SETTINGS_MAX_BYTES);
    } else {
        valid = machine ? p4_machine_settings_parse_file(out, split, input, length, error)
                        : p4_settings_parse(out, input, length, error);
    }
    clear_bytes(input, capacity);
    free(input);
    return valid;
}

bool p4_storage_load(P4Settings *out, char *source, size_t source_size,
                     PipNcDiagnostic *error)
{
    network_missing = false;
    clear_settings(out);
    if (!valid_parameters(out, source, source_size, error)) {
        return false;
    }
    if (attempted) {
        set_error(error, PIPNC_DIAG_STORAGE_NETWORK_ALREADY_LOADED);
        return false;
    }
    attempted = true;

    bool sd_unavailable = false;
    const esp_err_t sd_result = mount_sd(&sd_unavailable);
    const char *path = P4_SD_PATH;
    if (sd_result != ESP_OK) {
        const esp_err_t flash_result = mount_flash();
        if (flash_result != ESP_OK) {
            network_missing = sd_unavailable && filesystem_unavailable(flash_result);
            if(error){*error=pipnc_diagnostic(PIPNC_DIAG_STORAGE_VOLUMES_UNAVAILABLE);error->payload=PIPNC_PAYLOAD_INTEGER;error->fields=PIPNC_DIAG_HAS_ACTUAL|PIPNC_DIAG_HAS_EXPECTED;error->data.integer.actual=sd_result;error->data.integer.expected=flash_result;}
            return false;
        }
        path = P4_FLASH_PATH;
        machine_path = P4_FLASH_MACHINE_PATH;
    } else {
        machine_path = P4_SD_MACHINE_PATH;
    }
    if (!set_source(source, source_size, path, error)) {
        return false;
    }
    if (!read_configuration(out, path, false, NULL, error)) {
        clear_settings(out);
        return false;
    }
    return true;
}

bool p4_storage_network_missing(void)
{
    return network_missing;
}

/* Compare operator source values, not floating-point tolerances or re-rounded
 * counts. Serialization uses %.17g, preserving each binary double incl. -0. */
static bool same_pos(const P4MachineSettings *a,const P4MachineSettings *b){
    if(a->workspace.present!=b->workspace.present||a->workspace.present_keys!=b->workspace.present_keys||
       a->workspace.limits_enabled!=b->workspace.limits_enabled||a->workspace.z_guard!=b->workspace.z_guard||
       memcmp(a->workspace.selected,b->workspace.selected,3)||memcmp(a->workspace.min_slot,b->workspace.min_slot,3)||
       memcmp(a->workspace.max_slot,b->workspace.max_slot,3))return false;
    for(unsigned p=0;p<6;p++)if(a->position[p].present!=b->position[p].present||
        a->position[p].present_keys!=b->position[p].present_keys||
        memcmp(a->position[p].requested_mm,b->position[p].requested_mm,sizeof(a->position[p].requested_mm)))return false;
    return true;
}
static const char *pos_path(void){return machine_path&&!strcmp(machine_path,P4_SD_MACHINE_PATH)?P4_SD_POS_PATH:P4_FLASH_POS_PATH;}
typedef struct {P4MachineSettings candidate;unsigned char text[P4_SETTINGS_MAX_BYTES+1U];} PosRead;
static bool merge_pos(P4MachineSettings *base,bool required,bool compare_legacy,bool *present,PipNcDiagnostic *error){
    *present=false;errno=0;FILE *f=fopen(pos_path(),"r");
    if(!f){const int code=errno;if(code==ENOENT&&!required)return true;
        io_error(error,pos_path(),code==ENOENT?PIPNC_DIAG_STORAGE_POS_MISSING:PIPNC_DIAG_STORAGE_POS_OPEN,PIPNC_STAGE_OPEN,-1,code,0,0,0);return false;}
    PosRead *read=malloc(sizeof(*read));
    if(!read){(void)fclose(f);file_error(error,pos_path(),PIPNC_DIAG_STORAGE_MEMORY);return false;}
    errno=0;const size_t n=fread(read->text,1,sizeof(read->text),f);int read_code=errno;bool read_ok=ferror(f)==0;
    errno=0;int closed=fclose(f),close_code=errno;bool ok=read_ok&&!closed;
    if(!ok)io_error(error,pos_path(),PIPNC_DIAG_STORAGE_FILE_READ_CLOSE,read_ok?PIPNC_STAGE_CLOSE:PIPNC_STAGE_READ,read_ok?closed:-1,read_ok?close_code:read_code,n,0,0);
    else if(n>P4_SETTINGS_MAX_BYTES){ok=false;file_error(error,pos_path(),PIPNC_DIAG_STORAGE_POS_LIMIT);}
    else ok=p4_pos_settings_parse(&read->candidate,base,read->text,n,error);
    if(ok&&compare_legacy&&!same_pos(base,&read->candidate)){ok=false;file_error(error,pos_path(),PIPNC_DIAG_STORAGE_POS_LEGACY_CONFLICT);}
    if(ok){*base=read->candidate;*present=true;}
    clear_bytes(read,sizeof(*read));free(read);return ok;
}
static bool read_machine_pair(P4MachineSettings *out,bool *split,bool *present,PipNcDiagnostic *error){
    return read_configuration(out,machine_path,true,split,error)&&merge_pos(out,*split,!*split,present,error);
}

bool p4_storage_load_machine(P4MachineSettings *out, char *source, size_t source_size,
                             PipNcDiagnostic *error)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
        out->status = P4_SETTINGS_INVALID;
    }
    if (!valid_parameters(out, source, source_size, error)) {
        return false;
    }
    if (!attempted || machine_path == NULL) {
        set_error(error, PIPNC_DIAG_STORAGE_VOLUME_MISSING);
        return false;
    }
    if (machine_attempted) {
        set_error(error, PIPNC_DIAG_STORAGE_MACHINE_ALREADY_LOADED);
        return false;
    }
    machine_attempted = true;
    if (!set_source(source, source_size, machine_path, error)) {
        return false;
    }
    bool split=false,present=false;
    if (!read_configuration(out, machine_path, true, &split, error)||
        !merge_pos(out,split,!split,&present,error)) {
        memset(out, 0, sizeof(*out));
        out->status = P4_SETTINGS_INVALID;
        return false;
    }
    return true;
}

typedef struct {
    PipNcDiagnosticStage stage;
    int result,error;
    size_t position,got,want;
} MachineSaveFailure;
static void save_failure(MachineSaveFailure *d,PipNcDiagnosticStage stage,int result,int code,size_t position,size_t got,size_t want)
{
    if(d->stage)return;
    *d=(MachineSaveFailure){stage,result,code,position,got,want};
}
static bool saved_file_matches(const char *path,const char *text,size_t length,MachineSaveFailure *d)
{
    errno=0;
    FILE *f=fopen(path,"rb");
    if(f==NULL){save_failure(d,PIPNC_STAGE_READBACK_OPEN,-1,errno,0,0,length);return false;}
    unsigned char block[128];size_t offset=0;bool ok=true;
    while(offset<length){
        size_t take=length-offset;
        if(take>sizeof(block))take=sizeof(block);
        errno=0;
        const size_t got=fread(block,1,take,f);
        const int code=errno;
        if(got!=take){save_failure(d,ferror(f)?PIPNC_STAGE_READBACK_READ:PIPNC_STAGE_READBACK_SHORT,ferror(f)?-1:0,code,offset,got,take);ok=false;break;}
        if(memcmp(block,text+offset,take)){save_failure(d,PIPNC_STAGE_READBACK_MISMATCH,0,code,offset,got,take);ok=false;break;}
        offset+=got;
    }
    if(ok){errno=0;const size_t extra=fread(block,1,1,f);const int code=errno;
        if(extra){save_failure(d,PIPNC_STAGE_READBACK_LONG,0,code,offset,extra,0);ok=false;}
        else if(ferror(f)){save_failure(d,PIPNC_STAGE_READBACK_READ,-1,code,offset,0,1);ok=false;}}
    errno=0;const int close_result=fclose(f),close_errno=errno;
    if(close_result!=0){save_failure(d,PIPNC_STAGE_READBACK_CLOSE,close_result,close_errno,offset,0,0);ok=false;}
    return ok;
}

static bool save_ini(const char *path,const char *temporary,const char *backup,const char *canonical,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    struct stat info;
    errno=0;
    const int backup_stat_result=stat(backup,&info),backup_stat_errno=errno;
    if(backup_stat_result==0||backup_stat_errno!=ENOENT){
        if(backup_stat_result==0)file_error(error,backup,PIPNC_DIAG_STORAGE_BACKUP_PRESENT);
        else io_error(error,backup,PIPNC_DIAG_STORAGE_BACKUP_STAT,PIPNC_STAGE_STAT,backup_stat_result,backup_stat_errno,0,0,0);
        return false;
    }
    const int fd=open(temporary,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0){io_error(error,temporary,PIPNC_DIAG_STORAGE_TEMP_CREATE,PIPNC_STAGE_OPEN,fd,errno,0,0,0);return false;}
    FILE *file=fdopen(fd,"wb");
    if(file==NULL){
        (void)close(fd);(void)unlink(temporary);
        file_error(error,temporary,PIPNC_DIAG_STORAGE_TEMP_OPEN);return false;
    }
    const size_t bytes=strlen(canonical);
    MachineSaveFailure failure={0};
    errno=0;const size_t written=fwrite(canonical,1,bytes,file);const int write_errno=errno;
    if(written!=bytes)save_failure(&failure,PIPNC_STAGE_WRITE,-1,write_errno,0,written,bytes);
    if(!failure.stage){errno=0;const int result=fflush(file),code=errno;if(result)save_failure(&failure,PIPNC_STAGE_FLUSH,result,code,0,written,bytes);}
    if(!failure.stage){errno=0;const int sync_fd=fileno(file),fd_errno=errno;
        if(sync_fd<0)save_failure(&failure,PIPNC_STAGE_FILENO,sync_fd,fd_errno,0,0,0);
        else{errno=0;const int result=fsync(sync_fd),code=errno;if(result)save_failure(&failure,PIPNC_STAGE_SYNC,result,code,0,0,0);}}
    errno=0;const int close_result=fclose(file),close_errno=errno;
    if(close_result)save_failure(&failure,PIPNC_STAGE_CLOSE,close_result,close_errno,0,0,0);
    if(failure.stage||!saved_file_matches(temporary,canonical,bytes,&failure)){
        (void)unlink(temporary);
        io_error(error,temporary,PIPNC_DIAG_STORAGE_WRITE_READBACK,failure.stage,failure.result,failure.error,failure.position,failure.got,failure.want);
        return false;
    }
    errno=0;
    const bool existed=stat(path,&info)==0;
    if((!existed&&errno!=ENOENT)||(existed&&!S_ISREG(info.st_mode))){
        (void)unlink(temporary);file_error(error,path,PIPNC_DIAG_STORAGE_PRECOMMIT_PROBE);return false;
    }
    if(existed&&rename(path,backup)!=0){
        (void)unlink(temporary);file_error(error,path,PIPNC_DIAG_STORAGE_BACKUP_RENAME);return false;
    }
    if(rename(temporary,path)!=0){
        const bool restored=!existed||rename(backup,path)==0;
        (void)unlink(temporary);
        if(restored)file_error(error,path,PIPNC_DIAG_STORAGE_EXCHANGE_ROLLED_BACK);
        else file_error(error,path,PIPNC_DIAG_STORAGE_EXCHANGE_ROLLBACK_FAILED);
        return false;
    }
    if(commit)commit->committed=true;
    if(existed){errno=0;const int result=unlink(backup),code=errno;
        if(result){p4_storage_commit_cleanup(commit,true,code);
            if(!commit)file_error(error,path,PIPNC_DIAG_STORAGE_CLEANUP_REQUIRED);}}
    return true;
}

typedef struct {P4MachineSettings next,prior;char text[P4_SETTINGS_MAX_BYTES+1U],other[P4_SETTINGS_MAX_BYTES+1U];} StorageEdit;
static void edit_free(StorageEdit *edit){if(edit){clear_bytes(edit,sizeof(*edit));free(edit);}}
static bool write_arguments(const void *out,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!out){if(error)set_error(error,PIPNC_DIAG_STORAGE_WRITE_ARGUMENTS);return false;}
    if(!attempted||!p4_storage_sd_root()){set_error(error,PIPNC_DIAG_STORAGE_SD_REQUIRED);return false;}
    return true;
}
/* Write quoted INI fields using the parser's double-quote escaping. Refuse
 * line breaks before wrapping a value into a new configuration document. */
static bool quote_network_value(char *out,size_t capacity,const char *value,size_t max_length){
    if(!value||strlen(value)>max_length)return false;
    size_t n=0;
    for(const char *p=value;*p;p++){
        if(*p=='\r'||*p=='\n'||n+(*p=='"'?2U:1U)>=capacity)return false;
        if(*p=='"')out[n++]='"';
        out[n++]=*p;
    }
    out[n]=0;
    return true;
}

bool p4_storage_save_network(P4Settings *expected,P4SettingsMode mode,const char *ssid,
                             const char *hostname,const char *password,
                             P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    if(!write_arguments(expected,error))return false;
    if(expected->status!=P4_SETTINGS_VALID||(mode!=P4_SETTINGS_STATION&&mode!=P4_SETTINGS_AP))
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_NETWORK_UNAVAILABLE);
    P4Settings current={0},next={0};
    char text[600],quoted_ssid[65],quoted_hostname[127],quoted_password[129];
    const char *secret=password?password:expected->password;
    bool ok=quote_network_value(quoted_ssid,sizeof(quoted_ssid),ssid,sizeof(next.ssid)-1)&&
        quote_network_value(quoted_hostname,sizeof(quoted_hostname),hostname,sizeof(next.hostname)-1)&&
        quote_network_value(quoted_password,sizeof(quoted_password),secret,sizeof(next.password)-1);
    if(!ok)set_error(error,PIPNC_DIAG_STORAGE_WRITE_ARGUMENTS);
    if(ok){
        int length=snprintf(text,sizeof(text),"[wifi]\nmode=%s\nssid=\"%s\"\npassword=\"%s\"\n"
                            "[web]\nadmin_key=%s\n[network]\nhostname=\"%s\"\n",
                            mode==P4_SETTINGS_STATION?"station":"ap",quoted_ssid,quoted_password,
                            expected->admin_key,quoted_hostname);
        ok=length>0&&(size_t)length<sizeof(text)&&p4_settings_parse(&next,text,(size_t)length,error);
    }
    if(ok)ok=read_configuration(&current,P4_SD_PATH,false,NULL,error);
    if(ok&&(current.mode!=expected->mode||strcmp(current.hostname,expected->hostname)||
            strcmp(current.ssid,expected->ssid)||strcmp(current.password,expected->password)||
            strcmp(current.admin_key,expected->admin_key)))
        ok=pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_NETWORK_REVISION);
    if(ok)ok=save_ini(P4_SD_PATH,"/sdcard/Network.tmp","/sdcard/Network.bak",text,commit,error);
    if(ok)*expected=next;
    clear_bytes(&current,sizeof(current));clear_bytes(&next,sizeof(next));
    clear_bytes(text,sizeof(text));clear_bytes(quoted_password,sizeof(quoted_password));
    return ok;
}

/* Known artifacts are never deleted/promoted implicitly, including at boot. */
static bool clean_artifacts(const char *a,const char *b,PipNcDiagnostic *error){
    const char *paths[2]={a,b};struct stat info;
    for(unsigned i=0;i<2;i++){errno=0;const int result=machine_file_stat(paths[i],&info),code=errno;
        if(result==0||code!=ENOENT){io_error(error,paths[i],PIPNC_DIAG_STORAGE_POS_ARTIFACT,PIPNC_STAGE_STAT,result,code,0,0,0);return false;}}
    return true;
}
static bool save_pos_text(const char *text,PipNcDiagnostic *error){return save_ini(P4_SD_POS_PATH,"/sdcard/POS.tmp","/sdcard/POS.bak",text,NULL,error);}
static bool save_machine_text(const char *text,PipNcDiagnostic *error){return save_ini(P4_SD_MACHINE_PATH,"/sdcard/Machine.tmp","/sdcard/Machine.bak",text,NULL,error);}

bool p4_storage_migrate_pos(P4MachineSettings *out,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!out){if(error)set_error(error,PIPNC_DIAG_STORAGE_MIGRATE_ARGUMENTS);return false;}
    StorageEdit *edit=malloc(sizeof(*edit));if(!edit){set_error(error,PIPNC_DIAG_STORAGE_MIGRATE_MEMORY);return false;}
    bool split=false,present=false;
    bool ok=machine_path&&read_machine_pair(&edit->next,&split,&present,error);
    if(!machine_path)set_error(error,PIPNC_DIAG_STORAGE_MIGRATE_VOLUME);
    if(ok&&p4_storage_sd_root())ok=clean_artifacts("/sdcard/POS.tmp","/sdcard/POS.bak",error)&&
        clean_artifacts("/sdcard/Machine.tmp","/sdcard/Machine.bak",error);
    if(ok&&!split){
        ok=write_arguments(out,error)&&
            p4_pos_settings_serialize(&edit->next,edit->other,sizeof(edit->other),error)&&
            p4_machine_settings_serialize_core(&edit->next,edit->text,sizeof(edit->text),error);
        /* Commit verified POS first; a failure of Machine cleanup leaves the
         * untouched legacy source plus the identical verified POS copy. */
        if(ok&&!present)ok=save_pos_text(edit->other,error);
        if(ok)ok=save_machine_text(edit->text,error);
    }
    if(ok)*out=edit->next;
    edit_free(edit);return ok;
}

bool p4_storage_save_pos_result(const P4MachineSettings *candidate,P4MachineSettings *out,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    if(!write_arguments(out,error))return false;
    if(!candidate||!p4_machine_settings_valid(candidate)){set_error(error,PIPNC_DIAG_STORAGE_POS_CONFIG);return false;}
    StorageEdit *edit=malloc(sizeof(*edit));if(!edit){set_error(error,PIPNC_DIAG_STORAGE_POS_MEMORY);return false;}
    edit->next=*candidate;bool split=false,present=false;
    bool ok=clean_artifacts("/sdcard/POS.tmp","/sdcard/POS.bak",error)&&
        read_machine_pair(&edit->prior,&split,&present,error);
    if(ok&&(!split||!present)){set_error(error,PIPNC_DIAG_STORAGE_POS_MIGRATION_REQUIRED);ok=false;}
    if(ok)ok=p4_machine_settings_serialize_core(&edit->prior,edit->text,sizeof(edit->text),error)&&
        p4_machine_settings_serialize_core(&edit->next,edit->other,sizeof(edit->other),error);
    if(ok&&strcmp(edit->text,edit->other)){set_error(error,PIPNC_DIAG_STORAGE_POS_MACHINE_CHANGED);ok=false;}
    if(ok)ok=p4_pos_settings_serialize(&edit->next,edit->text,sizeof(edit->text),error)&&save_ini(P4_SD_POS_PATH,"/sdcard/POS.tmp","/sdcard/POS.bak",edit->text,commit,error);
    if(ok)*out=edit->next;
    edit_free(edit);return ok;
}

bool p4_storage_save_pos(const P4MachineSettings *candidate,P4MachineSettings *out,PipNcDiagnostic *error){
    P4StorageCommit commit;bool ok=p4_storage_save_pos_result(candidate,out,&commit,error);
    if(ok&&commit.cleanup_required)set_error(error,PIPNC_DIAG_STORAGE_POS_CLEANUP);
    return ok;
}
bool p4_storage_save_machine_result(const void *data,size_t length,P4MachineSettings *out,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    if(!write_arguments(out,error))return false;
    StorageEdit *edit=malloc(sizeof(*edit));if(!edit){set_error(error,PIPNC_DIAG_STORAGE_MACHINE_MEMORY);return false;}
    bool present=false;
    bool ok=p4_machine_settings_parse(&edit->next,data,length,error)&&
        clean_artifacts("/sdcard/POS.tmp","/sdcard/POS.bak",error);
    edit->prior=edit->next;
    if(ok)ok=merge_pos(&edit->next,false,false,&present,error);
    const bool input_pos=edit->prior.workspace.present||edit->prior.position[0].present||edit->prior.position[1].present||
        edit->prior.position[2].present||edit->prior.position[3].present||edit->prior.position[4].present||edit->prior.position[5].present;
    if(ok&&present&&input_pos&&!same_pos(&edit->prior,&edit->next)){set_error(error,PIPNC_DIAG_STORAGE_MACHINE_POS_CHANGED);ok=false;}
    if(ok&&!present){
        struct stat info;errno=0;const int result=machine_file_stat(P4_SD_MACHINE_PATH,&info),code=errno;
        if(result==0||code!=ENOENT){set_error(error,PIPNC_DIAG_STORAGE_MACHINE_POS_MISSING);ok=false;}
        else ok=clean_artifacts("/sdcard/POS.tmp","/sdcard/POS.bak",error)&&
            clean_artifacts("/sdcard/Machine.tmp","/sdcard/Machine.bak",error)&&
            p4_pos_settings_serialize(&edit->next,edit->other,sizeof(edit->other),error);
    }
    if(ok)ok=p4_machine_settings_serialize_core(&edit->next,edit->text,sizeof(edit->text),error);
    if(ok&&!present)ok=save_pos_text(edit->other,error);
    if(ok)ok=save_ini(P4_SD_MACHINE_PATH,"/sdcard/Machine.tmp","/sdcard/Machine.bak",edit->text,commit,error);
    if(ok)*out=edit->next;
    edit_free(edit);return ok;
}
bool p4_storage_save_machine(const void *data,size_t length,P4MachineSettings *out,PipNcDiagnostic *error){
    P4StorageCommit commit;bool ok=p4_storage_save_machine_result(data,length,out,&commit,error);
    if(ok&&commit.cleanup_required)set_error(error,PIPNC_DIAG_STORAGE_MACHINE_CLEANUP);
    return ok;
}

static bool machine_status_arguments(const void *out,PipNcDiagnostic *error)
{
    pipnc_diagnostic_clear(error);
    if(out==NULL){
        if(error)set_error(error,PIPNC_DIAG_STORAGE_STATUS_ARGUMENTS);
        return false;
    }
    if(p4_storage_sd_root()==NULL){
        set_error(error,PIPNC_DIAG_STORAGE_STATUS_SD_REQUIRED);
        return false;
    }
    return true;
}

static void machine_probe(const char *path,P4MachineFileStatus *status,P4MachineSettings *parsed)
{
    memset(status,0,sizeof(*status));
    struct stat info;
    errno=0;
    status->stat_result=machine_file_stat(path,&info);
    status->stat_errno=errno;
    if(status->stat_result!=0){
        if(status->stat_errno!=ENOENT)
            io_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_STAT,PIPNC_STAGE_STAT,status->stat_result,status->stat_errno,0,0,0);
        return;
    }
    status->exists=true;status->regular=S_ISREG(info.st_mode);
    if(info.st_size>=0)status->size_bytes=(uint64_t)info.st_size;
    if(!status->regular){file_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_TYPE);return;}
    if(info.st_size<0||status->size_bytes>P4_SETTINGS_MAX_BYTES){io_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_SIZE,PIPNC_STAGE_STAT,status->stat_result,status->stat_errno,0,status->size_bytes,P4_SETTINGS_MAX_BYTES);return;}
    errno=0;FILE *f=fopen(path,"rb");
    if(f==NULL){status->io_errno=errno;io_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_OPEN,PIPNC_STAGE_OPEN,-1,status->io_errno,0,0,0);return;}
    unsigned char *data=malloc(P4_SETTINGS_MAX_BYTES+1U);
    if(data==NULL){status->io_errno=ENOMEM;(void)fclose(f);file_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_MEMORY);return;}
    errno=0;size_t length=fread(data,1,P4_SETTINGS_MAX_BYTES+1U,f);int read_errno=errno;
    bool read_ok=ferror(f)==0;
    if(!read_ok)status->io_errno=read_errno;
    bool input_ok=read_ok;errno=0;int closed=fclose(f);if(closed){if(read_ok)status->io_errno=errno;read_ok=false;}
    status->read_ok=read_ok;
    if(!read_ok)io_error(&status->error,path,PIPNC_DIAG_STORAGE_FILE_READ_CLOSE,input_ok?PIPNC_STAGE_CLOSE:PIPNC_STAGE_READ,input_ok?closed:-1,status->io_errno,length,0,0);
    else if(length>P4_SETTINGS_MAX_BYTES)io_error(&status->error,path,PIPNC_DIAG_STORAGE_STATUS_LIMIT,PIPNC_STAGE_READ,0,0,0,length,P4_SETTINGS_MAX_BYTES);
    else{
        P4MachineSettings next;
        bool split=false,present=false;
        status->valid=p4_machine_settings_parse_file(&next,&split,data,length,&status->error)&&
            merge_pos(&next,split,!split,&present,&status->error);
        if(status->valid&&parsed)*parsed=next;
    }
    clear_bytes(data,P4_SETTINGS_MAX_BYTES+1U);free(data);
}

static bool machine_probe_known(const P4MachineFileStatus *status)
{
    return status->stat_result==0?status->regular:status->stat_result<0&&status->stat_errno==ENOENT;
}

bool p4_storage_machine_status(P4StorageMachineStatus *out,PipNcDiagnostic *error)
{
    if(out)memset(out,0,sizeof(*out));
    if(!machine_status_arguments(out,error))return false;
    out->selected_sd=true;
    machine_probe(P4_SD_MACHINE_PATH,&out->ini,NULL);
    machine_probe("/sdcard/Machine.tmp",&out->tmp,NULL);
    machine_probe("/sdcard/Machine.bak",&out->bak,NULL);
    const bool known=machine_probe_known(&out->ini)&&machine_probe_known(&out->tmp)&&machine_probe_known(&out->bak);
    out->recovery_required=out->tmp.exists||out->bak.exists||!known;
    out->can_keep_current=known&&out->ini.valid;
    out->can_restore_backup=known&&out->ini.stat_result!=0&&out->ini.stat_errno==ENOENT&&out->bak.valid;
    return true;
}

bool p4_storage_machine_recover(bool restore_backup,P4MachineSettings *out,PipNcDiagnostic *error)
{
    if(!machine_status_arguments(out,error))return false;
    P4StorageMachineStatus status;
    if(!p4_storage_machine_status(&status,error))return false;
    if(restore_backup?!status.can_restore_backup:!status.can_keep_current){
        PipNcDiagnostic cause=restore_backup?status.bak.error:status.ini.error;
        if((cause.fields&PIPNC_DIAG_HAS_RESOURCE)&&cause.resource==PIPNC_RESOURCE_POS){
            if(error){*error=cause;pipnc_diagnostic_context(error,"machine_recovery");}
            return false;
        }
        uint32_t id=restore_backup?PIPNC_DIAG_STORAGE_RECOVERY_RESTORE_REQUIRED:PIPNC_DIAG_STORAGE_RECOVERY_KEEP_REQUIRED;
        if(error&&cause.id){*error=cause;error->id=id;error->child_id=cause.id;error->fields|=PIPNC_DIAG_HAS_CHILD;pipnc_diagnostic_context(error,"machine_recovery");}
        else set_error(error,id);
        return false;
    }
    P4MachineSettings next;P4MachineFileStatus chosen;
    machine_probe(restore_backup?"/sdcard/Machine.bak":P4_SD_MACHINE_PATH,&chosen,&next);
    if(!chosen.valid){if(error&&chosen.error.id){*error=chosen.error;error->child_id=error->id;error->id=PIPNC_DIAG_STORAGE_RECOVERY_RECHECK;error->fields|=PIPNC_DIAG_HAS_CHILD;}else set_error(error,PIPNC_DIAG_STORAGE_RECOVERY_RECHECK);return false;}
    if(restore_backup&&rename("/sdcard/Machine.bak",P4_SD_MACHINE_PATH)!=0){set_error(error,PIPNC_DIAG_STORAGE_RECOVERY_RENAME);return false;}
    if(status.tmp.exists&&unlink("/sdcard/Machine.tmp")!=0){set_error(error,PIPNC_DIAG_STORAGE_RECOVERY_TMP_UNLINK);return false;}
    if(!restore_backup&&status.bak.exists&&unlink("/sdcard/Machine.bak")!=0){set_error(error,PIPNC_DIAG_STORAGE_RECOVERY_BACKUP_UNLINK);return false;}
    *out=next;return true;
}
