#include "p4_hosted_cpu0.h"
#include <stddef.h>
#include <stdlib.h>
#include "sdkconfig.h"
#include "esp_idf_version.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if !defined(CONFIG_IDF_TARGET_ESP32P4) || !CONFIG_IDF_TARGET_ESP32P4
#error "Hosted CPU0 adapter is validated only for ESP32-P4"
#endif
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(5, 5, 4)
#error "Review the Hosted CPU0 adapter before changing ESP-IDF"
#endif
#if !defined(P4_HOSTED_CPU0_ABI_VERIFIED) || P4_HOSTED_CPU0_ABI_VERIFIED != 21211
#error "Run the version/hash guard for ESP-Hosted 2.12.11 before compiling"
#endif
#if !defined(CONFIG_ESP_HOSTED_USE_MEMPOOL) || !CONFIG_ESP_HOSTED_USE_MEMPOOL
#error "The validated ESP-Hosted OS table includes mempool members"
#endif
#if defined(CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM) && CONFIG_ESP_HOSTED_DFLT_TASK_FROM_SPIRAM
#error "PSRAM-stack Hosted tasks need a separately reviewed StaticPinned adapter"
#endif
#if defined(CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE) && CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE
#error "Disable ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE to preserve CORE and EtherCAT"
#endif
#if configNUM_CORES != 2
#error "The Hosted CPU0 adapter requires the validated dual-core configuration"
#endif
#if !defined(CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0) || !CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0 || CONFIG_LWIP_TCPIP_TASK_AFFINITY != 0
#error "Configure the lwIP TCP/IP task explicitly on CPU0"
#endif
/* This public OS-abstraction header conditionally declares table members.
 * Match the pinned component's port_esp_hosted_host_config.h BEFORE including
 * it, even though only the earlier thread-create member is replaced. */
#if defined(H_USE_MEMPOOL) && H_USE_MEMPOOL != 1
#error "ESP-Hosted OS table configuration does not match the validated ABI"
#endif
#ifndef H_USE_MEMPOOL
#define H_USE_MEMPOOL 1
#endif
#include "esp_hosted_os_abstraction.h"

typedef struct {
    /* Original hosted_thread_cancel casts its argument to TaskHandle_t*,
     * deletes that task and frees this exact allocation through _h_free. */
    TaskHandle_t task;
    void (*entry)(void const *);
    void *argument;
    uint32_t record_index;
} HostedCpu0Thread;
_Static_assert(offsetof(HostedCpu0Thread,task)==0,"Keep original Hosted cancel ABI");
_Static_assert(sizeof(((HostedCpu0Thread*)0)->task)==sizeof(TaskHandle_t),"Task handle ABI");

static portMUX_TYPE diagnostics_lock=portMUX_INITIALIZER_UNLOCKED;
static P4HostedCpu0Snapshot diagnostics;
static void increment(uint32_t *value){if(*value<UINT32_MAX)(*value)++;}
static void failure(void){
    portENTER_CRITICAL(&diagnostics_lock);increment(&diagnostics.create_failures);portEXIT_CRITICAL(&diagnostics_lock);
}
static uint32_t reserve_record(const char *name,uint32_t priority,uint32_t stack){
    uint32_t index=UINT32_MAX;
    portENTER_CRITICAL(&diagnostics_lock);
    if(diagnostics.record_count<P4_HOSTED_CPU0_TASK_RECORDS){
        index=diagnostics.record_count++;
        P4HostedCpu0Task *record=&diagnostics.tasks[index];
        size_t i=0;while(i+1<P4_HOSTED_CPU0_TASK_NAME&&name&&name[i]){record->name[i]=name[i];i++;}
        record->name[i]=0;record->priority=priority;record->stack_bytes=stack;
        record->affinity_core=record->observed_core=-1;
    }else increment(&diagnostics.records_dropped);
    portEXIT_CRITICAL(&diagnostics_lock);return index;
}
static void hosted_cpu0_entry(void *argument){
    /* No wrapper reads after copying: original cancel may delete the task
     * and free its single wrapper, including before this entry ever runs. */
    const HostedCpu0Thread *thread=argument;
    void (*entry)(void const *)=thread->entry;void *context=thread->argument;
    const uint32_t index=thread->record_index;
    const int32_t affinity=(int32_t)xTaskGetCoreID(NULL),core=(int32_t)xPortGetCoreID();
    portENTER_CRITICAL(&diagnostics_lock);
    increment(&diagnostics.started);
    if(affinity!=0||core!=0)increment(&diagnostics.affinity_failures);
    if(index<P4_HOSTED_CPU0_TASK_RECORDS){
        diagnostics.tasks[index].started=true;diagnostics.tasks[index].affinity_core=affinity;diagnostics.tasks[index].observed_core=core;
    }
    portEXIT_CRITICAL(&diagnostics_lock);
    /* Unexpected affinity is a broken boot contract, never run Hosted there.
     * As for the original SDK task entry, returning is a FreeRTOS fatal error. */
    configASSERT(affinity==0&&core==0);
    if(affinity!=0||core!=0)return;
    entry(context);
}
static void *hosted_cpu0_create(const char *name,uint32_t priority,uint32_t stack,
                               void (*entry)(void const *),void *argument){
    if(!entry||g_h.funcs!=&g_hosted_osi_funcs||!g_hosted_osi_funcs._h_malloc||!g_hosted_osi_funcs._h_free){failure();return NULL;}
    HostedCpu0Thread *thread=g_hosted_osi_funcs._h_malloc(sizeof(*thread));
    if(!thread){failure();return NULL;}
    *thread=(HostedCpu0Thread){.entry=entry,.argument=argument,.record_index=reserve_record(name,priority,stack)};
    if(xTaskCreatePinnedToCore(hosted_cpu0_entry,name,stack,thread,priority,&thread->task,0)!=pdPASS){
        g_hosted_osi_funcs._h_free(thread);failure();return NULL;
    }
    portENTER_CRITICAL(&diagnostics_lock);
    increment(&diagnostics.created);
    if(thread->record_index<P4_HOSTED_CPU0_TASK_RECORDS)diagnostics.tasks[thread->record_index].created=true;
    portEXIT_CRITICAL(&diagnostics_lock);return thread;
}
/* IDF 5.5.4 RISC-V runs init_priority_array before ordinary init_array.
 * ESP-Hosted's own default constructor starts its tasks before app_main.
 * Only a function pointer and a POD flag are changed here, no RTOS calls. */
static void __attribute__((constructor(101))) install_hosted_cpu0(void){
    if(g_h.funcs!=&g_hosted_osi_funcs||!g_hosted_osi_funcs._h_thread_create||
       !g_hosted_osi_funcs._h_malloc||!g_hosted_osi_funcs._h_free)abort();
    g_hosted_osi_funcs._h_thread_create=hosted_cpu0_create;diagnostics.installed=true;
}
void p4_hosted_cpu0_snapshot(P4HostedCpu0Snapshot *out){
    if(!out)return;
    portENTER_CRITICAL(&diagnostics_lock);*out=diagnostics;portEXIT_CRITICAL(&diagnostics_lock);
}
