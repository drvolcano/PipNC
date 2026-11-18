#pragma once

#include "p4_file_service.h"
#include "cJSON.h"
#include <math.h>
#include <string.h>

/* Valid only while the request JSON is alive. Password omission retains it. */
typedef struct {
    const char *ssid,*hostname,*password;
    P4SettingsMode mode;
    uint32_t revision;
} P4NetworkEdit;

static inline bool p4_network_json_edit(const cJSON *data,P4NetworkEdit *edit){
    const cJSON *ssid=cJSON_GetObjectItemCaseSensitive(data,"ssid");
    const cJSON *hostname=cJSON_GetObjectItemCaseSensitive(data,"hostname");
    const cJSON *mode=cJSON_GetObjectItemCaseSensitive(data,"mode");
    const cJSON *password=cJSON_GetObjectItemCaseSensitive(data,"password");
    const cJSON *revision=cJSON_GetObjectItemCaseSensitive(data,"revision");
    if(!cJSON_IsString(ssid)||strlen(ssid->valuestring)>32||
       !cJSON_IsString(hostname)||strlen(hostname->valuestring)>63||
       !cJSON_IsString(mode)||(password&&(!cJSON_IsString(password)||strlen(password->valuestring)>64))||
       !cJSON_IsNumber(revision))return false;
    const double n=revision->valuedouble;
    if(!isfinite(n)||n<0.||n>UINT32_MAX||floor(n)!=n)return false;
    P4SettingsMode wifi_mode=!strcmp(mode->valuestring,"station")?P4_SETTINGS_STATION:
        !strcmp(mode->valuestring,"ap")?P4_SETTINGS_AP:P4_SETTINGS_MODE_UNSET;
    if(!wifi_mode)return false;
    *edit=(P4NetworkEdit){.ssid=ssid->valuestring,.hostname=hostname->valuestring,
        .password=password?password->valuestring:NULL,.mode=wifi_mode,.revision=(uint32_t)n};
    return true;
}

static inline cJSON *p4_network_json_view(const P4NetworkView *view){
    cJSON *out=cJSON_CreateObject();
    if(!out||!cJSON_AddStringToObject(out,"mode",view->mode==P4_SETTINGS_STATION?"station":"ap")||
       !cJSON_AddStringToObject(out,"hostname",view->hostname)||!cJSON_AddStringToObject(out,"ssid",view->ssid)||
       !cJSON_AddNumberToObject(out,"revision",view->revision)||
       !cJSON_AddBoolToObject(out,"password_set",view->password_set)||!cJSON_AddBoolToObject(out,"editable",view->editable)||
       !cJSON_AddBoolToObject(out,"restart_required",view->restart_required)){
        cJSON_Delete(out);
        return NULL;
    }
    return out;
}
