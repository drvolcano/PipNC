#include "p4_cyclic.h"
#include "esp_timer.h"
#include <limits.h>
#include <string.h>

enum { FRAME_BODY=14,HEADER_BYTES=12,FRAME_INDEX=17,FRAME_DATA=26 };
_Static_assert(ETH_HEADERSIZE==FRAME_BODY&&EC_HEADERSIZE==HEADER_BYTES&&EC_WKCSIZE==2,
               "Fixed templates require the pinned SOEM1.4 Ethernet/datagram ABI");
_Static_assert(P4_CYCLIC_PDO_FRAME_BYTES==FRAME_DATA+P4_CYCLIC_PROCESS_BYTES+2,"PDO template size");
_Static_assert(P4_CYCLIC_AL_FRAME_BYTES==FRAME_DATA+2+2,"AL template size");
static void put16(uint8_t *p,uint16_t value){p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8);}
static void template(uint8_t *frame,unsigned command,uint32_t address,unsigned bytes){
    ec_setupheader(frame);
    put16(frame+FRAME_BODY,(uint16_t)(EC_ECATTYPE+HEADER_BYTES+bytes));
    frame[16]=(uint8_t)command;frame[FRAME_INDEX]=0;
    put16(frame+18,(uint16_t)address);put16(frame+20,(uint16_t)(address>>16));
    put16(frame+22,(uint16_t)bytes);put16(frame+24,0);
}
static bool stack_empty(const P4Cyclic *c){
    return c&&c->prepared&&c->context&&c->context->port&&c->context->idxstack&&
        c->context->idxstack->pushed==0&&c->context->idxstack->pulled==0;
}
void p4_cyclic_cancel(P4Cyclic *c){
    if(!c)return;
    if(c->pending&&c->context&&c->context->port)
        ecx_setbufstat(c->context->port,(int)c->index,EC_BUF_EMPTY);
    c->pending=false;
}
void p4_cyclic_reset(P4Cyclic *c){if(c){p4_cyclic_cancel(c);memset(c,0,sizeof(*c));}}
bool p4_cyclic_prepare(P4Cyclic *c,ecx_contextt *context,void *map,size_t bytes){
    if(!c||c->pending)return false;
    p4_cyclic_reset(c);
    if(!context||!context->port||context->port->failed||context->port->redport||
       !context->grouplist||!context->slavelist||!context->slavecount||*context->slavecount!=6||
       !context->idxstack||context->idxstack->pushed||context->idxstack->pulled||
       !map||bytes!=P4_CYCLIC_PROCESS_BYTES)return false;
    const ec_groupt *g=&context->grouplist[0];const ec_slavet *all=&context->slavelist[0];
    if(g->Obytes!=25||g->Ibytes!=25||g->outputs!=map||g->inputs!=(uint8_t*)map+25||
       all->Obytes!=25||all->Ibytes!=25||all->outputs!=g->outputs||all->inputs!=g->inputs||
       g->nsegments!=1||g->IOsegment[0]!=50||g->blockLRW||g->hasdc||
       g->outputsWKC!=4||g->inputsWKC!=4)return false;
    c->context=context;c->process=map;
    template(c->pdo_template,EC_CMD_LRW,g->logstartaddr,50);
    template(c->al_template,EC_CMD_BRD,(uint32_t)ECT_REG_ALSTAT<<16,2);
    c->prepared=true;return true;
}
/* Ethernet headers already belong to normal setupnic pool buffers. Only the
 * constant EtherCAT header is copied: payload is copied once, never twice. */
static int send(P4Cyclic *c,const uint8_t *model,unsigned bytes,const void *data,unsigned length){
    if(!stack_empty(c)||c->pending||c->context->port->failed)return EC_NOFRAME;
    ecx_portt *p=c->context->port;const int index=ecx_getindex(p);
    if(p->failed||index<0||index>=EC_MAXBUF)return EC_NOFRAME;
    uint8_t *frame=p->txbuf[index];
    memcpy(frame+FRAME_BODY,model+FRAME_BODY,HEADER_BYTES);
    frame[FRAME_INDEX]=(uint8_t)index;
    memcpy(frame+FRAME_DATA,data,length);frame[bytes-2]=frame[bytes-1]=0;
    p->txbuflength[index]=(int)bytes;c->index=(unsigned)index;c->pending=true;
    const int sent=ecx_outframe(p,index,0);
    if(sent<=0)p4_cyclic_cancel(c);
    return sent;
}
int p4_cyclic_send(P4Cyclic *c){
    if(!c)return EC_NOFRAME;
    return send(c,c->pdo_template,P4_CYCLIC_PDO_FRAME_BYTES,c->process,50);
}
int p4_cyclic_receive(P4Cyclic *c,int timeout){
    if(!c||!c->pending)return EC_NOFRAME;
    int wkc=EC_NOFRAME;
    if(stack_empty(c)&&!c->context->port->failed&&timeout>0){
        wkc=ecx_waitinframe(c->context->port,(int)c->index,timeout);
        if(wkc>=0)memcpy(c->process,c->context->port->rxbuf[c->index]+EC_HEADERSIZE,50);
    }
    p4_cyclic_cancel(c);return wkc;
}
static uint32_t elapsed_us(int64_t began){
    const int64_t elapsed=esp_timer_get_time()-began;
    return elapsed<0||elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
}
int p4_cyclic_al_timed(P4Cyclic *c,int64_t deadline,uint8_t state[2],P4CyclicAlTiming *timing){
    if(timing)memset(timing,0,sizeof(*timing));
    if(!state)return EC_NOFRAME;
    state[0]=state[1]=0;
    if(!stack_empty(c)||c->pending||c->context->port->failed||esp_timer_get_time()>=deadline)return EC_NOFRAME;
    const uint8_t zero[2]={0};
    int64_t began=timing?esp_timer_get_time():0;
    const int sent=send(c,c->al_template,P4_CYCLIC_AL_FRAME_BYTES,zero,2);
    if(timing){timing->send_us=elapsed_us(began);timing->stage_mask|=P4_CYCLIC_AL_SEND;}
    if(sent<=0)return EC_NOFRAME;
    const int64_t remaining=deadline-esp_timer_get_time();int wkc=EC_NOFRAME;
    if(remaining>0){
        const int timeout=remaining>INT_MAX?INT_MAX:(int)remaining;
        began=timing?esp_timer_get_time():0;
        wkc=ecx_waitinframe(c->context->port,(int)c->index,timeout);
        if(timing){timing->wait_us=elapsed_us(began);timing->stage_mask|=P4_CYCLIC_AL_WAIT;}
        if(wkc>0)memcpy(state,c->context->port->rxbuf[c->index]+EC_HEADERSIZE,2);
    }
    p4_cyclic_cancel(c);return wkc;
}
int p4_cyclic_al(P4Cyclic *c,int64_t deadline,uint8_t state[2]){
    return p4_cyclic_al_timed(c,deadline,state,NULL);
}
