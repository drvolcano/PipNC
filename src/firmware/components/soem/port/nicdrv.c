/* Nonredundant SOEM v1.4.0 hardware adapter. Only the master task calls this.
 * Length, active index and a per-transmission source-MAC cookie are checked
 * before accepting a frame, including responses delayed across index reuse. */
#include "oshw.h"
#include "osal.h"
#include "p4_ethernet.h"
#include "esp_timer.h"
#include <string.h>
#include <stdlib.h>
const uint16 priMAC[3]={0x0200,0x0000,0x0001},secMAC[3]={0x0200,0x0000,0x0002};
static uint32_t transmission;
uint16 oshw_htons(uint16 v){return (uint16)((v<<8)|(v>>8));}
uint16 oshw_ntohs(uint16 v){return oshw_htons(v);}
ec_adaptert *oshw_find_adapters(void){return NULL;}
void oshw_free_adapters(ec_adaptert *p){free(p);}
void ec_setupheader(void *p) {
    uint8_t *b=p;memset(b,0xff,6);memset(b+6,0,6);b[6]=2;b[12]=0x88;b[13]=0xa4;
}
int ecx_setupnic(ecx_portt *p,const char *name,int secondary) {
    if(secondary || !name || strcmp(name,"p4") || !p4_network_link_up())return 0;
    memset(p,0,sizeof(*p));p4_raw_drain();
    for(int i=0;i<EC_MAXBUF;i++)ec_setupheader(p->txbuf[i]);
    ec_setupheader(p->txbuf2);return 1;
}
int ecx_closenic(ecx_portt *p){memset(p,0,sizeof(*p));p4_raw_drain();return 0;}
void ecx_setbufstat(ecx_portt *p,int index,int status){if(index>=0 && index<EC_MAXBUF)p->rxbufstat[index]=status;}
int ecx_getindex(ecx_portt *p) {
    for(int n=0;n<EC_MAXBUF;n++) {
        p->lastidx=(p->lastidx+1)%EC_MAXBUF;
        if(p->rxbufstat[p->lastidx]==EC_BUF_EMPTY){p->rxbufstat[p->lastidx]=EC_BUF_ALLOC;return p->lastidx;}
    }
    /* SOEM callers require an in-range index even on failure. Latch the port
     * closed before returning storage0; no frame from it can be transmitted. */
    p->failed=1;return 0;
}
int ecx_outframe(ecx_portt *p,int index,int secondary) {
    if(p->failed || secondary || index<0 || index>=EC_MAXBUF)return -1;
    int length=p->txbuflength[index];if(length<(int)ETH_HEADERSIZE||length>EC_BUFSIZE)return -1;
    uint32_t tag=++transmission;
    uint8_t *b=p->txbuf[index];b[6]=2;b[7]=0;
    for(int i=0;i<4;i++)b[8+i]=(uint8_t)(tag>>(24-8*i));
    p->rxbufstat[index]=EC_BUF_TX;
    if(!p4_raw_send(b,length)){p->rxbufstat[index]=EC_BUF_EMPTY;return -1;}
    return length;
}
int ecx_outframe_red(ecx_portt *p,int index){return ecx_outframe(p,index,0);}
static int workcounter(ecx_portt *p,int index) {
    uint8_t *b=p->rxbuf[index];unsigned length=b[0]+((b[1]&0xfU)<<8);
    if(length+1>=EC_BUFSIZE)return EC_NOFRAME;
    p->rxbufstat[index]=EC_BUF_COMPLETE;return b[length]+((unsigned)b[length+1]<<8);
}
int ecx_inframe(ecx_portt *p,int wanted,int secondary) {
    if(p->failed || secondary || wanted<0 || wanted>=EC_MAXBUF)return EC_NOFRAME;
    if(p->rxbufstat[wanted]==EC_BUF_RCVD)return workcounter(p,wanted);
    uint8_t frame[1518];size_t count=p4_raw_receive(frame,sizeof(frame));
    if(count<ETH_HEADERSIZE+sizeof(ec_comt)||frame[12]!=0x88||frame[13]!=0xa4)return EC_NOFRAME;
    const uint8_t *body=frame+ETH_HEADERSIZE;
    unsigned length=body[0]+((body[1]&0xfU)<<8),index=body[3];
    if(index>=EC_MAXBUF || length<EC_HEADERSIZE || (body[1]&0xf0U)!=0x10U ||
       length+2>EC_BUFSIZE || length+2>count-ETH_HEADERSIZE ||
       p->rxbufstat[index]!=EC_BUF_TX || memcmp(frame+6,p->txbuf[index]+6,6))return EC_OTHERFRAME;
    const uint8_t *sent=p->txbuf[index]+ETH_HEADERSIZE;
    const unsigned expected=sent[0]+((sent[1]&0xfU)<<8);
    if(length!=expected || body[2]!=sent[2] || p->txbuflength[index]!=(int)(ETH_HEADERSIZE+length+2))return EC_OTHERFRAME;
    memcpy(p->rxbuf[index],body,length+2);p->rxbufstat[index]=EC_BUF_RCVD;
    return index==(unsigned)wanted?workcounter(p,index):EC_OTHERFRAME;
}
int ecx_waitinframe(ecx_portt *p,int index,int timeout) {
    int64_t end=esp_timer_get_time()+(timeout>0?timeout:0);int result;
    do {result=ecx_inframe(p,index,0);if(result>=0)return result;}while(esp_timer_get_time()<end);
    return EC_NOFRAME;
}
int ecx_srconfirm(ecx_portt *p,int index,int timeout) {
    int64_t end=esp_timer_get_time()+(timeout>0?timeout:0);int result=EC_NOFRAME;
    do {
        if(ecx_outframe(p,index,0)<0)return EC_NOFRAME;
        int64_t remaining=end-esp_timer_get_time();if(remaining<0)remaining=0;
        result=ecx_waitinframe(p,index,remaining<EC_TIMEOUTRET?remaining:EC_TIMEOUTRET);
        if(result>=0)return result;
    }while(esp_timer_get_time()<end);
    return result;
}
