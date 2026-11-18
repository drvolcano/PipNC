#include "p4_wifi_retry.h"
#include <assert.h>
#include <stdio.h>

static void retry_beyond_ten_attempts(void){
    const uint32_t expected_delay_ms[]={1000,2000,4000,8000,16000,30000,30000,30000,30000,30000,30000,30000};
    P4WifiRetry retry={0};
    uint64_t now=1000000;
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_NO_ACTION);
    assert(p4_wifi_retry_wait_ms(&retry,now)==UINT32_MAX);
    assert(!p4_wifi_retry_got_ip(&retry));
    p4_wifi_retry_start(&retry,now);

    for(size_t i=0;i<sizeof(expected_delay_ms)/sizeof(expected_delay_ms[0]);++i){
        assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_CONNECT);
        assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_NO_ACTION);
        now+=10000;
        /* Both a failed RPC and a disconnect event feed this transition. */
        p4_wifi_retry_later(&retry,now);
        assert(p4_wifi_retry_wait_ms(&retry,now)==expected_delay_ms[i]);
        const uint64_t due=now+UINT64_C(1000)*expected_delay_ms[i];
        p4_wifi_retry_later(&retry,due-1);
        assert(p4_wifi_retry_action(&retry,due-1)==P4_WIFI_NO_ACTION);
        assert(p4_wifi_retry_wait_ms(&retry,due-1)==1);
        now=due;
    }

    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_CONNECT);
    p4_wifi_retry_associated(&retry,now+1000);
    assert(p4_wifi_retry_got_ip(&retry));
    assert(p4_wifi_retry_wait_ms(&retry,now)==UINT32_MAX);
    p4_wifi_retry_later(&retry,now);
    assert(p4_wifi_retry_wait_ms(&retry,now)==1000);
}

static void retry_when_events_or_ip_are_missing(void){
    P4WifiRetry retry={0};
    uint64_t now=1000000;
    p4_wifi_retry_start(&retry,now);
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_CONNECT);
    now+=20000000;
    assert(p4_wifi_retry_action(&retry,now-1)==P4_WIFI_NO_ACTION);
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_DISCONNECT);
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_NO_ACTION);
    assert(!p4_wifi_retry_got_ip(&retry));
    now+=1000000;
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_CONNECT);

    now+=5000000;
    p4_wifi_retry_associated(&retry,now);
    now+=20000000;
    assert(p4_wifi_retry_action(&retry,now-1)==P4_WIFI_NO_ACTION);
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_DISCONNECT);
    now+=2000000;
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_CONNECT);
    p4_wifi_retry_associated(&retry,now);
    assert(p4_wifi_retry_got_ip(&retry));

    p4_wifi_retry_lost_ip(&retry,now);
    now+=20000000;
    p4_wifi_retry_lost_ip(&retry,now-1);
    assert(p4_wifi_retry_action(&retry,now)==P4_WIFI_DISCONNECT);
    assert(p4_wifi_retry_wait_ms(&retry,now)==1000);
}

int main(void){
    retry_beyond_ten_attempts();
    retry_when_events_or_ip_are_missing();
    puts("p4 wifi retry: PASS");
    return 0;
}
