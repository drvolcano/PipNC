#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
esp_err_t p4_raw_init(void);
bool p4_network_link_up(void);
bool p4_raw_send(const void *data,size_t size);
size_t p4_raw_receive(void *data,size_t capacity);
void p4_raw_drain(void);
uint32_t p4_raw_drops(void);
