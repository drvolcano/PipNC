#ifndef P4_MOCK_SDK_H
#define P4_MOCK_SDK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT 10
#define ESP_ERR_NOT_FOUND 11
#define ESP_ERR_NO_MEM 12
#define GPIO_NUM_39 39
#define GPIO_NUM_40 40
#define GPIO_NUM_41 41
#define GPIO_NUM_42 42
#define GPIO_NUM_43 43
#define GPIO_NUM_44 44
#define GPIO_NUM_45 45
#define GPIO_NUM_NC -1
#define GPIO_MODE_OUTPUT 1
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_INTR_DISABLE 0
#define SDMMC_HOST_SLOT_0 0
#define SDMMC_SLOT_NO_CD -1
#define SDMMC_SLOT_NO_WP -1
#define SDMMC_SLOT_FLAG_INTERNAL_PULLUP 1
#define SDMMC_FREQ_DEFAULT 20000
#define SDMMC_HOST_FLAG_8BIT 8U
#define SDMMC_HOST_FLAG_DDR 16U
#define SDMMC_HOST_FLAG_DEINIT_ARG 32U
#define SDMMC_HOST_DEFAULT() {.slot=1,.flags=8U|16U|32U}
#define SDMMC_SLOT_CONFIG_DEFAULT() {.width=0}
typedef struct {uint64_t pin_bit_mask;int mode,pull_up_en,pull_down_en,intr_type;} gpio_config_t;
typedef void *sd_pwr_ctrl_handle_t;
typedef struct {int ldo_chan_id;} sd_pwr_ctrl_ldo_config_t;
typedef struct {int slot,max_freq_khz;unsigned flags;sd_pwr_ctrl_handle_t pwr_ctrl_handle;} sdmmc_host_t;
typedef struct {int width,clk,cmd,d0,d1,d2,d3,d4,d5,d6,d7,cd,wp;unsigned flags;} sdmmc_slot_config_t;
typedef struct {bool format_if_mount_failed;int max_files;size_t allocation_unit_size;bool disk_status_check_enable,use_one_fat;} esp_vfs_fat_sdmmc_mount_config_t;
typedef struct {int unused;} sdmmc_card_t;
typedef struct {const char *base_path,*partition_label;int max_files;bool format_if_mount_failed;} esp_vfs_spiffs_conf_t;
esp_err_t gpio_set_level(int,int);
esp_err_t gpio_config(const gpio_config_t*);
esp_err_t sd_pwr_ctrl_new_on_chip_ldo(const sd_pwr_ctrl_ldo_config_t*,sd_pwr_ctrl_handle_t*);
esp_err_t sd_pwr_ctrl_del_on_chip_ldo(sd_pwr_ctrl_handle_t);
esp_err_t esp_vfs_fat_sdmmc_mount(const char*,const sdmmc_host_t*,const sdmmc_slot_config_t*,const esp_vfs_fat_sdmmc_mount_config_t*,sdmmc_card_t**);
esp_err_t esp_vfs_spiffs_register(const esp_vfs_spiffs_conf_t*);
const char *esp_err_to_name(esp_err_t);
#endif
