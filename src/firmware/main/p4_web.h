#ifndef PIPNC_P4_WEB_H
#define PIPNC_P4_WEB_H
#include "esp_err.h"
/* CPU0-only HTTP UI. Short lease/control calls stay in the server task;
 * one bounded asynchronous worker handles files/program documents/OTA.
 * No master or PDO access is performed by this module. */
esp_err_t p4_web_start(void);
#endif
