#pragma once
#include "ethercattype.h"
#include "nicdrv.h"
#include "ethercatmain.h"
uint16 oshw_htons(uint16);
uint16 oshw_ntohs(uint16);
ec_adaptert *oshw_find_adapters(void);
void oshw_free_adapters(ec_adaptert*);
