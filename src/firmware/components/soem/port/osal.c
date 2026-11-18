/* Platform glue for SOEM v1.4.0. Monotonic time; no Linux dependency. */
#include "osal.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
static int64_t micros(ec_timet t) { return (int64_t)t.sec*1000000+t.usec; }
ec_timet osal_current_time(void) {
    int64_t us=esp_timer_get_time(); return (ec_timet){us/1000000,us%1000000};
}
void osal_timer_start(osal_timert *t,uint32 us) {
    int64_t end=esp_timer_get_time()+us;t->stop_time=(ec_timet){end/1000000,end%1000000};
}
boolean osal_timer_is_expired(osal_timert *t) { return esp_timer_get_time()>=micros(t->stop_time); }
void osal_time_diff(ec_timet *start,ec_timet *end,ec_timet *diff) {
    int64_t us=micros(*end)-micros(*start);*diff=(ec_timet){us/1000000,us%1000000};
}
int osal_usleep(uint32 us) {
    /* Setup/mailbox calls can sleep; sub-tick waits remain monotonic. */
    TickType_t ticks=us/(portTICK_PERIOD_MS*1000);
    if(ticks) vTaskDelay(ticks);
    if(us%(portTICK_PERIOD_MS*1000))esp_rom_delay_us(us%(portTICK_PERIOD_MS*1000));
    return 0;
}
int osal_thread_create(void *handle,int size,void *fn,void *arg) {
    return xTaskCreate((TaskFunction_t)fn,"soem",size,arg,5,(TaskHandle_t*)handle)==pdPASS;
}
int osal_thread_create_rt(void *handle,int size,void *fn,void *arg) {
    return xTaskCreatePinnedToCore((TaskFunction_t)fn,"soem_rt",size,arg,20,(TaskHandle_t*)handle,1)==pdPASS;
}
