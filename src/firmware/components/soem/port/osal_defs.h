#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define EC_PRINT(...) do {} while (0)
#define PACKED_BEGIN
#define PACKED __attribute__((__packed__))
#define PACKED_END
#define OSAL_THREAD_HANDLE TaskHandle_t
#define OSAL_THREAD_FUNC void
#define OSAL_THREAD_FUNC_RT void
