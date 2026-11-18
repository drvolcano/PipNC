#pragma once
#include "FreeRTOS.h"
void vTaskDelay(TickType_t ticks);
int xTaskCreate(TaskFunction_t fn,const char *name,uint32_t bytes,void *arg,
                unsigned priority,TaskHandle_t *handle);
int xTaskCreatePinnedToCore(TaskFunction_t fn,const char *name,uint32_t bytes,
                            void *arg,unsigned priority,TaskHandle_t *handle,int core);
