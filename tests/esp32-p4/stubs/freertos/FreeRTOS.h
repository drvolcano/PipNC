#pragma once
#include <stdint.h>
typedef uint32_t TickType_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
#define portTICK_PERIOD_MS 1U
#define pdPASS 1
