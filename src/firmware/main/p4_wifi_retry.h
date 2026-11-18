#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    P4_WIFI_STOPPED, P4_WIFI_RETRY, P4_WIFI_CONNECTING, P4_WIFI_WAIT_IP, P4_WIFI_ONLINE
} P4WifiPhase;
typedef enum {
    P4_WIFI_NO_ACTION, P4_WIFI_CONNECT, P4_WIFI_DISCONNECT
} P4WifiAction;
typedef struct {
    P4WifiPhase phase;
    uint32_t delay_ms;
    uint64_t due_us;
} P4WifiRetry;

/* Time is monotonic and supplied by the caller. No SDK calls, resets or waits
 * belong in this policy. The CPU0 worker alone executes the returned action. */
static inline void p4_wifi_retry_start(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_STOPPED)
        *retry=(P4WifiRetry){.phase=P4_WIFI_RETRY,.delay_ms=1000,.due_us=now};
}
static inline void p4_wifi_retry_later(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_STOPPED||retry->phase==P4_WIFI_RETRY)return;
    retry->phase=P4_WIFI_RETRY;
    retry->due_us=now+UINT64_C(1000)*retry->delay_ms;
    retry->delay_ms=retry->delay_ms>=15000?30000:retry->delay_ms*2;
}
static inline void p4_wifi_retry_associated(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_CONNECTING||retry->phase==P4_WIFI_RETRY){
        retry->phase=P4_WIFI_WAIT_IP;
        retry->due_us=now+UINT64_C(20000000);
    }
}
static inline bool p4_wifi_retry_got_ip(P4WifiRetry *retry){
    if(retry->phase!=P4_WIFI_WAIT_IP&&retry->phase!=P4_WIFI_CONNECTING&&retry->phase!=P4_WIFI_ONLINE)return false;
    *retry=(P4WifiRetry){.phase=P4_WIFI_ONLINE,.delay_ms=1000};
    return true;
}
static inline void p4_wifi_retry_lost_ip(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_ONLINE){
        retry->phase=P4_WIFI_WAIT_IP;
        retry->due_us=now+UINT64_C(20000000);
    }
}
static inline P4WifiAction p4_wifi_retry_action(P4WifiRetry *retry,uint64_t now){
    if(retry->due_us>now)return P4_WIFI_NO_ACTION;
    if(retry->phase==P4_WIFI_RETRY){
        retry->phase=P4_WIFI_CONNECTING;
        retry->due_us=now+UINT64_C(20000000);
        return P4_WIFI_CONNECT;
    }
    if(retry->phase==P4_WIFI_CONNECTING||retry->phase==P4_WIFI_WAIT_IP){
        p4_wifi_retry_later(retry,now);
        return P4_WIFI_DISCONNECT;
    }
    return P4_WIFI_NO_ACTION;
}
static inline uint32_t p4_wifi_retry_wait_ms(const P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_ONLINE||retry->phase==P4_WIFI_STOPPED)return UINT32_MAX;
    if(retry->due_us<=now)return 0;
    return (uint32_t)((retry->due_us-now+999)/1000);
}
