#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    P4_WIFI_STOPPED, P4_WIFI_RETRY_START, P4_WIFI_STARTING,
    P4_WIFI_RETRY, P4_WIFI_CONNECTING, P4_WIFI_WAIT_IP, P4_WIFI_ONLINE
} P4WifiPhase;
typedef enum {
    P4_WIFI_NO_ACTION, P4_WIFI_START_STATION, P4_WIFI_CONNECT,
    P4_WIFI_DISCONNECT, P4_WIFI_CHECK_LINK
} P4WifiAction;
typedef struct {
    P4WifiPhase phase;
    uint32_t delay_ms;
    uint64_t due_us;
} P4WifiRetry;

#define P4_WIFI_LINK_CHECK_US UINT64_C(20000000)

/* Time is monotonic and supplied by the caller. No SDK calls, resets or waits
 * belong in this policy. The CPU0 worker alone executes the returned action. */
static inline void p4_wifi_retry_start(P4WifiRetry *retry,uint64_t now){
    if(retry->phase!=P4_WIFI_STOPPED&&retry->phase!=P4_WIFI_RETRY_START&&retry->phase!=P4_WIFI_STARTING)return;
    retry->phase=P4_WIFI_RETRY;
    retry->due_us=now;
    if(!retry->delay_ms)retry->delay_ms=1000;
}
static inline void p4_wifi_retry_schedule(P4WifiRetry *retry,P4WifiPhase phase,uint64_t now){
    if(!retry->delay_ms)retry->delay_ms=1000;
    retry->phase=phase;
    retry->due_us=now+UINT64_C(1000)*retry->delay_ms;
    retry->delay_ms=retry->delay_ms>=15000?30000:retry->delay_ms*2;
}
static inline void p4_wifi_retry_station_stopped(P4WifiRetry *retry,uint64_t now){
    if(retry->phase!=P4_WIFI_RETRY_START)p4_wifi_retry_schedule(retry,P4_WIFI_RETRY_START,now);
}
static inline void p4_wifi_retry_later(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_CONNECTING||retry->phase==P4_WIFI_WAIT_IP||retry->phase==P4_WIFI_ONLINE)
        p4_wifi_retry_schedule(retry,P4_WIFI_RETRY,now);
}
static inline void p4_wifi_retry_associated(P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_CONNECTING||retry->phase==P4_WIFI_RETRY){
        retry->phase=P4_WIFI_WAIT_IP;
        retry->due_us=now+UINT64_C(20000000);
    }
}
static inline bool p4_wifi_retry_got_ip(P4WifiRetry *retry,uint64_t now){
    if(retry->phase!=P4_WIFI_WAIT_IP&&retry->phase!=P4_WIFI_CONNECTING&&retry->phase!=P4_WIFI_ONLINE)return false;
    *retry=(P4WifiRetry){.phase=P4_WIFI_ONLINE,.delay_ms=1000,.due_us=now+P4_WIFI_LINK_CHECK_US};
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
    if(retry->phase==P4_WIFI_RETRY_START){
        retry->phase=P4_WIFI_STARTING;
        return P4_WIFI_START_STATION;
    }
    if(retry->phase==P4_WIFI_RETRY){
        retry->phase=P4_WIFI_CONNECTING;
        retry->due_us=now+UINT64_C(20000000);
        return P4_WIFI_CONNECT;
    }
    if(retry->phase==P4_WIFI_CONNECTING||retry->phase==P4_WIFI_WAIT_IP){
        p4_wifi_retry_later(retry,now);
        return P4_WIFI_DISCONNECT;
    }
    if(retry->phase==P4_WIFI_ONLINE){
        retry->due_us=now+P4_WIFI_LINK_CHECK_US;
        return P4_WIFI_CHECK_LINK;
    }
    return P4_WIFI_NO_ACTION;
}
static inline bool p4_wifi_retry_link_failed(P4WifiRetry *retry,uint64_t checked_at,uint64_t now,bool station_stopped){
    /* A delayed answer cannot invalidate a newer IP event or disconnect. */
    if(retry->phase!=P4_WIFI_ONLINE||retry->due_us!=checked_at+P4_WIFI_LINK_CHECK_US)return false;
    if(station_stopped)p4_wifi_retry_station_stopped(retry,now);
    else p4_wifi_retry_later(retry,now);
    return true;
}
static inline uint32_t p4_wifi_retry_wait_ms(const P4WifiRetry *retry,uint64_t now){
    if(retry->phase==P4_WIFI_STOPPED||retry->phase==P4_WIFI_STARTING)return UINT32_MAX;
    if(retry->due_us<=now)return 0;
    return (uint32_t)((retry->due_us-now+999)/1000);
}
