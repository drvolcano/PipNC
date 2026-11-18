/* Waveshare ESP32-P4-Module-DEV-KIT only: IP101GRI, external 50 MHz on GPIO50.
 * The physical RJ45 is raw EtherCAT. It is NEVER attached to esp_netif/lwIP. */
#include "p4_ethernet.h"
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_eth_phy.h"
#include "esp_event.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
typedef struct { uint16_t length;uint8_t data[1518]; } RawFrame;
static esp_eth_handle_t eth;
static StaticQueue_t queue_storage;
static uint8_t queue_bytes[16*sizeof(RawFrame)];
static QueueHandle_t rx_queue;
static atomic_bool link_up;
static atomic_uint drops;
static esp_err_t receive_frame(esp_eth_handle_t h,uint8_t *buffer,uint32_t size,void *arg) {
    (void)h;(void)arg;
    if(size>=14 && size<=1518 && buffer[12]==0x88 && buffer[13]==0xa4) {
        RawFrame frame;frame.length=size;memcpy(frame.data,buffer,size);
        if(xQueueSend(rx_queue,&frame,0)!=pdTRUE)atomic_fetch_add(&drops,1);
    }
    free(buffer);return ESP_OK;
}
static void ethernet_event(void *arg,esp_event_base_t base,int32_t id,void *data) {
    (void)arg;(void)base;(void)data;
    if(id==ETHERNET_EVENT_CONNECTED) {
        eth_speed_t speed;eth_duplex_t duplex;
        bool ready=esp_eth_ioctl(eth,ETH_CMD_G_SPEED,&speed)==ESP_OK &&
            esp_eth_ioctl(eth,ETH_CMD_G_DUPLEX_MODE,&duplex)==ESP_OK &&
            speed==ETH_SPEED_100M && duplex==ETH_DUPLEX_FULL;
        atomic_store(&link_up,ready);
        ESP_LOGI("P4-EtherCAT","PHY link: %s",ready?"100 Mbit/s full duplex":"unsupported speed/duplex; commissioning blocked");
    }
    if(id==ETHERNET_EVENT_DISCONNECTED||id==ETHERNET_EVENT_STOP)atomic_store(&link_up,false);
}
esp_err_t p4_raw_init(void) {
    if(eth)return ESP_OK;
    rx_queue=xQueueCreateStatic(16,sizeof(RawFrame),queue_bytes,&queue_storage);
    eth_mac_config_t mac=ETH_MAC_DEFAULT_CONFIG();
    mac.rx_task_stack_size=4096;mac.rx_task_prio=23;mac.flags|=ETH_MAC_FLAG_PIN_TO_CORE;
    eth_esp32_emac_config_t cfg=ETH_ESP32_EMAC_DEFAULT_CONFIG();
    cfg.smi_gpio.mdc_num=31;cfg.smi_gpio.mdio_num=52;
    cfg.clock_config.rmii.clock_mode=EMAC_CLK_EXT_IN;cfg.clock_config.rmii.clock_gpio=50;
    cfg.emac_dataif_gpio.rmii=(eth_mac_rmii_gpio_config_t){.tx_en_num=49,.txd0_num=34,.txd1_num=35,.crs_dv_num=28,.rxd0_num=29,.rxd1_num=30};
    esp_eth_mac_t *emac=esp_eth_mac_new_esp32(&cfg,&mac);
    eth_phy_config_t phy_cfg=ETH_PHY_DEFAULT_CONFIG();phy_cfg.phy_addr=1;phy_cfg.reset_gpio_num=51;
    esp_eth_phy_t *phy=esp_eth_phy_new_ip101(&phy_cfg);
    if(!emac||!phy)return ESP_ERR_NO_MEM;
    esp_eth_config_t driver=ETH_DEFAULT_CONFIG(emac,phy);
    esp_err_t err=esp_eth_driver_install(&driver,&eth);if(err!=ESP_OK)return err;
    err=esp_eth_update_input_path(eth,receive_frame,NULL);if(err!=ESP_OK)return err;
    err=esp_event_handler_register(ETH_EVENT,ESP_EVENT_ANY_ID,ethernet_event,NULL);if(err!=ESP_OK)return err;
    bool promiscuous=true;err=esp_eth_ioctl(eth,ETH_CMD_S_PROMISCUOUS,&promiscuous);if(err!=ESP_OK)return err;
    return esp_eth_start(eth);
}
bool p4_network_link_up(void){return atomic_load(&link_up);}
bool p4_raw_send(const void *data,size_t size) {
    return eth && p4_network_link_up() && size>=14 && size<=1518 && esp_eth_transmit(eth,(void*)data,size)==ESP_OK;
}
size_t p4_raw_receive(void *data,size_t capacity) {
    RawFrame frame;
    if(!rx_queue||xQueueReceive(rx_queue,&frame,0)!=pdTRUE)return 0;
    if(frame.length>capacity){atomic_fetch_add(&drops,1);return 0;}
    memcpy(data,frame.data,frame.length);return frame.length;
}
void p4_raw_drain(void){if(rx_queue)xQueueReset(rx_queue);}
uint32_t p4_raw_drops(void){return atomic_load(&drops);}
