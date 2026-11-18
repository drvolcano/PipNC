/* Real SOEM v1.4 datagram builder + real P4 NIC/OSAL, mocked raw transport only.
 * Run from repository root after tools/esp32-p4/setup.sh:
 * clang -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter
 *   -Itests/esp32-p4/stubs -Isrc/firmware/components/soem/port
 *   -I.local/SOEM/soem -I.local/SOEM/osal tests/esp32-p4/test_nicdrv.c
 *   src/firmware/components/soem/port/{nicdrv,osal}.c
 *   .local/SOEM/soem/ethercatbase.c -o /tmp/pipnc-test-nicdrv
 * /tmp/pipnc-test-nicdrv
 * Also run with -g -fsanitize=address,undefined -fno-omit-frame-pointer.
 * No SDK hardware, sockets, Pi, or machine access occurs.
 */
#include "oshw.h"
#include "ethercatbase.h"
#include "p4_ethernet.h"
#include "esp_timer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Upstream ethercatmain.c normally owns these globals. This unit links only
 * ethercatbase.c, preserving its real EC_VER1 wrappers without the full master. */
#ifdef EC_VER1
ecx_portt ecx_port;
ecx_redportt ecx_redport;
#endif

typedef struct { size_t size; uint8_t data[1518]; } TestFrame;
static TestFrame queue[64],sent[64];
static unsigned head,tail,sends,reads,checks;
static bool link_up=true,send_ok=true,echo;
static int64_t now_us;
static unsigned last_priority,last_bytes;
static int last_core;
#define CHECK(x) do { checks++; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;} } while(0)

int64_t esp_timer_get_time(void){return now_us++;}
bool p4_network_link_up(void){return link_up;}
void p4_raw_drain(void){head=tail=0;}
uint32_t p4_raw_drops(void){return 0;}
static void enqueue(const void *data,size_t size){
    assert(tail-head<64 && size<=sizeof(queue[0].data));
    TestFrame *f=&queue[tail++%64];f->size=size;memcpy(f->data,data,size);
}
bool p4_raw_send(const void *data,size_t size){
    assert(size<=sizeof(sent[0].data) && sends<64);
    TestFrame *f=&sent[sends++];f->size=size;memcpy(f->data,data,size);
    if(echo && send_ok){
        unsigned length=f->data[14]+((f->data[15]&15U)<<8);
        TestFrame reply=*f;reply.data[14+length]=3;reply.data[15+length]=0;
        enqueue(reply.data,reply.size);
    }
    return send_ok;
}
size_t p4_raw_receive(void *data,size_t capacity){
    reads++;now_us++;
    if(head==tail)return 0;
    TestFrame *f=&queue[head++%64];assert(f->size<=capacity);
    memcpy(data,f->data,f->size);return f->size;
}
void vTaskDelay(TickType_t ticks){now_us+=(int64_t)ticks*1000;}
void esp_rom_delay_us(uint32_t us){now_us+=us;}
int xTaskCreate(TaskFunction_t fn,const char *name,uint32_t bytes,void *arg,
                unsigned priority,TaskHandle_t *handle){
    (void)fn;(void)name;(void)arg;last_bytes=bytes;last_priority=priority;
    last_core=-1;*handle=(void*)1;return pdPASS;
}
int xTaskCreatePinnedToCore(TaskFunction_t fn,const char *name,uint32_t bytes,
                            void *arg,unsigned priority,TaskHandle_t *handle,int core){
    int r=xTaskCreate(fn,name,bytes,arg,priority,handle);last_core=core;return r;
}
static void reset_transport(void){
    head=tail=sends=reads=0;link_up=send_ok=true;echo=false;now_us=0;
}
static int transmit(ecx_portt *p,unsigned size){
    uint8_t data[32]={0};assert(size<=sizeof(data));
    int index=ecx_getindex(p);assert(index>=0 && index<EC_MAXBUF);
    ecx_setupdatagram(p,p->txbuf[index],EC_CMD_LRW,(uint8)index,0,0,(uint16)size,data);
    assert(ecx_outframe(p,index,0)==p->txbuflength[index]);return index;
}
static TestFrame response(unsigned slot,unsigned wkc){
    assert(slot<sends);TestFrame f=sent[slot];
    unsigned length=f.data[14]+((f.data[15]&15U)<<8);
    f.data[14+length]=(uint8_t)wkc;f.data[15+length]=(uint8_t)(wkc>>8);
    return f;
}
static int setup_tests(void){
    ecx_portt p;reset_transport();
    CHECK(!ecx_setupnic(&p,"eth0",0));CHECK(!ecx_setupnic(&p,NULL,0));
    CHECK(!ecx_setupnic(&p,"p4",1));link_up=false;
    CHECK(!ecx_setupnic(&p,"p4",0));link_up=true;
    CHECK(ecx_setupnic(&p,"p4",0));
    for(int i=0;i<EC_MAXBUF;i++){
        CHECK(p.rxbufstat[i]==EC_BUF_EMPTY);
        CHECK(p.txbuf[i][0]==255 && p.txbuf[i][6]==2 && p.txbuf[i][12]==0x88 && p.txbuf[i][13]==0xa4);
    }
    CHECK(ecx_outframe(&p,-1,0)<0);CHECK(ecx_outframe(&p,EC_MAXBUF,0)<0);
    CHECK(ecx_outframe(&p,0,1)<0);CHECK(ecx_outframe(&p,0,0)<0);
    CHECK(ecx_inframe(&p,-1,0)==EC_NOFRAME);CHECK(ecx_inframe(&p,EC_MAXBUF,0)==EC_NOFRAME);
    CHECK(ecx_inframe(&p,0,1)==EC_NOFRAME);
    ecx_setbufstat(&p,-1,EC_BUF_TX);ecx_setbufstat(&p,EC_MAXBUF,EC_BUF_TX);
    CHECK(ecx_closenic(&p)==0);return 0;
}
static int valid_and_reordered_tests(void){
    ecx_portt p;reset_transport();CHECK(ecx_setupnic(&p,"p4",0));
    int a=transmit(&p,8),b=transmit(&p,4);
    TestFrame ra=response(0,0x1234),rb=response(1,7);
    ra.data[ETH_HEADERSIZE+EC_HEADERSIZE]=0x5a;
    enqueue(rb.data,rb.size);enqueue(ra.data,ra.size);
    CHECK(ecx_inframe(&p,a,0)==EC_OTHERFRAME);CHECK(p.rxbufstat[b]==EC_BUF_RCVD);
    CHECK(ecx_inframe(&p,a,0)==0x1234);CHECK(p.rxbufstat[a]==EC_BUF_COMPLETE);
    CHECK(p.rxbuf[a][EC_HEADERSIZE]==0x5a);
    unsigned previous_reads=reads;CHECK(ecx_inframe(&p,b,0)==7);CHECK(reads==previous_reads);
    CHECK(p.rxbufstat[b]==EC_BUF_COMPLETE);
    ecx_setbufstat(&p,a,EC_BUF_EMPTY);a=transmit(&p,0);
    TestFrame padded=response(2,0);memset(padded.data+padded.size,0xa5,60-padded.size);padded.size=60;
    enqueue(padded.data,padded.size);CHECK(ecx_waitinframe(&p,a,100)==0);
    return 0;
}
static int chained_and_maximum_tests(void){
    ecx_portt p;reset_transport();CHECK(ecx_setupnic(&p,"p4",0));
    int index=ecx_getindex(&p);uint8_t data[EC_BUFSIZE]={0};
    ecx_setupdatagram(&p,p.txbuf[index],EC_CMD_LRW,(uint8)index,0,0,8,data);
    int offset=ecx_adddatagram(&p,p.txbuf[index],EC_CMD_BRD,(uint8)index,0,0,0,4,data);
    CHECK(offset>(int)EC_HEADERSIZE);CHECK(ecx_outframe_red(&p,index)>0);
    TestFrame f=response(0,5);f.data[ETH_HEADERSIZE+offset]=0x42;
    enqueue(f.data,f.size);CHECK(ecx_inframe(&p,index,0)==5);
    CHECK(p.rxbuf[index][offset]==0x42);
    ecx_setbufstat(&p,index,EC_BUF_EMPTY);index=ecx_getindex(&p);
    unsigned size=EC_BUFSIZE-ETH_HEADERSIZE-EC_HEADERSIZE-EC_WKCSIZE;
    ecx_setupdatagram(&p,p.txbuf[index],EC_CMD_LRW,(uint8)index,0,0,(uint16)size,data);
    CHECK(p.txbuflength[index]==EC_BUFSIZE);CHECK(ecx_outframe(&p,index,0)==EC_BUFSIZE);
    f=response(1,0xffff);enqueue(f.data,f.size);CHECK(ecx_inframe(&p,index,0)==0xffff);
    unsigned before=sends;p.txbuflength[index]=EC_BUFSIZE+1;
    CHECK(ecx_outframe(&p,index,0)<0);CHECK(sends==before);
#ifdef EC_VER1
    CHECK(ecx_setupnic(&ecx_port,"p4",0));echo=true;
    CHECK(ec_BRD(0,0,1,data,100)==3);
#endif
    return 0;
}
static int rejected_frame_tests(void){
    /* Every malformed response leaves the outstanding slot TX, then a valid
     * response proves the reject did not overwrite payload or retire its ID. */
    for(unsigned kind=0;kind<14;kind++){
        ecx_portt p;reset_transport();CHECK(ecx_setupnic(&p,"p4",0));
        int index=transmit(&p,8);TestFrame good=response(0,11),bad=good;
        switch(kind){
        case 0:bad.size=13;break;
        case 1:bad.size=ETH_HEADERSIZE+EC_HEADERSIZE-1;break;
        case 2:bad.data[12]=0x08;bad.data[13]=0;break;
        case 3:bad.size--;break;
        case 4:bad.data[14]=0;bad.data[15]=0x10;break; /* formerly false WKC4096 */
        case 5:bad.data[14]--;break; /* smaller than original ECAT length */
        case 6:bad.data[14]++;break;
        case 7:bad.data[14]=0xff;bad.data[15]=0x1f;break;
        case 8:bad.data[15]=0x20;break; /* wrong EtherCAT protocol type */
        case 9:bad.data[17]=EC_MAXBUF;break;
        case 10:bad.data[6]^=1;break;
        case 11:bad.data[11]^=1;break;
        case 12:bad.data[16]=EC_CMD_BRD;break;
        case 13:bad.data[17]=(uint8_t)((index+1)%EC_MAXBUF);break;
        }
        memset(p.rxbuf[index],0xcc,EC_BUFSIZE);enqueue(bad.data,bad.size);
        CHECK(ecx_inframe(&p,index,0)<0);CHECK(p.rxbufstat[index]==EC_BUF_TX);
        CHECK(p.rxbuf[index][0]==0xcc);enqueue(good.data,good.size);
        CHECK(ecx_inframe(&p,index,0)==11);CHECK(p.rxbufstat[index]==EC_BUF_COMPLETE);
    }
    return 0;
}
static int stale_and_inactive_tests(void){
    ecx_portt p;reset_transport();CHECK(ecx_setupnic(&p,"p4",0));
    int index=transmit(&p,8);TestFrame old=response(0,99);
    /* A retransmission renews the source-MAC cookie, so old same-index frames
     * cannot masquerade as a reply to the newly transmitted packet. */
    CHECK(ecx_outframe(&p,index,0)>0);TestFrame current=response(1,11);
    CHECK(memcmp(old.data+6,current.data+6,6));enqueue(old.data,old.size);
    CHECK(ecx_inframe(&p,index,0)<0);CHECK(p.rxbufstat[index]==EC_BUF_TX);
    enqueue(current.data,current.size);CHECK(ecx_inframe(&p,index,0)==11);
    ecx_setbufstat(&p,index,EC_BUF_EMPTY);p.lastidx=(index+EC_MAXBUF-1)%EC_MAXBUF;
    CHECK(transmit(&p,8)==index);TestFrame reused=response(2,12);
    enqueue(current.data,current.size);CHECK(ecx_inframe(&p,index,0)<0);
    enqueue(reused.data,reused.size);CHECK(ecx_inframe(&p,index,0)==12);
    for(int state=EC_BUF_EMPTY;state<=EC_BUF_ALLOC;state++){
        ecx_setbufstat(&p,index,state);enqueue(reused.data,reused.size);
        CHECK(ecx_inframe(&p,index,0)<0);CHECK(p.rxbufstat[index]==state);
    }
    CHECK(ecx_setupnic(&p,"p4",0));index=transmit(&p,8);
    enqueue(reused.data,reused.size);CHECK(ecx_inframe(&p,index,0)<0);
    TestFrame latest=response(3,13);enqueue(latest.data,latest.size);
    CHECK(ecx_inframe(&p,index,0)==13);return 0;
}
static int timeout_and_saturation_tests(void){
    ecx_portt p;reset_transport();CHECK(ecx_setupnic(&p,"p4",0));
    int index=transmit(&p,8);int64_t begin=now_us;
    CHECK(ecx_waitinframe(&p,index,10)==EC_NOFRAME);CHECK(now_us-begin>=10 && now_us-begin<20);
    CHECK(ecx_waitinframe(&p,index,0)==EC_NOFRAME);
    CHECK(ecx_waitinframe(&p,index,-1)==EC_NOFRAME);
    echo=true;CHECK(ecx_srconfirm(&p,index,100)==3);
    ecx_setbufstat(&p,index,EC_BUF_EMPTY);echo=false;send_ok=false;
    index=ecx_getindex(&p);uint8 data=0;
    ecx_setupdatagram(&p,p.txbuf[index],EC_CMD_BRD,(uint8)index,0,0,1,&data);
    CHECK(ecx_outframe(&p,index,0)<0);CHECK(p.rxbufstat[index]==EC_BUF_EMPTY);
    CHECK(ecx_setupnic(&p,"p4",0));send_ok=true;
    for(int i=0;i<EC_MAXBUF;i++){
        int n=ecx_getindex(&p);CHECK(n>=0 && n<EC_MAXBUF);CHECK(!p.failed);
    }
    unsigned before=sends;index=ecx_getindex(&p);
    CHECK(index>=0 && index<EC_MAXBUF);CHECK(p.failed);
    /* Exercise the actual upstream helper, whose uint8 index has no failure
     * branch. Saturation must give safe storage but no TX and no stale RX. */
    CHECK(ecx_BRD(&p,0,0,1,&data,10)==EC_NOFRAME);CHECK(sends==before);
    CHECK(ecx_outframe(&p,index,0)<0);CHECK(ecx_inframe(&p,index,0)==EC_NOFRAME);
    CHECK(ecx_setupnic(&p,"p4",0));CHECK(!p.failed);
    echo=true;CHECK(ecx_BRD(&p,0,0,1,&data,100)==3);return 0;
}
static void dummy(void *p){(void)p;}
static int osal_tests(void){
    reset_transport();now_us=1234567;
    ec_timet t=osal_current_time();CHECK(t.sec==1 && t.usec==234567);
    osal_timert timer;osal_timer_start(&timer,20);CHECK(!osal_timer_is_expired(&timer));
    now_us+=20;CHECK(osal_timer_is_expired(&timer));
    ec_timet a={1,999990},b={2,25},d;osal_time_diff(&a,&b,&d);CHECK(d.sec==0 && d.usec==35);
    int64_t before=now_us;CHECK(osal_usleep(1234)==0);CHECK(now_us-before==1234);
    TaskHandle_t h=NULL;CHECK(osal_thread_create(&h,4096,(void*)dummy,NULL));
    CHECK(h && last_priority==5 && last_bytes==4096 && last_core==-1);
    CHECK(osal_thread_create_rt(&h,8192,(void*)dummy,NULL));
    CHECK(h && last_priority==20 && last_bytes==8192 && last_core==1);
    return 0;
}
int main(void){
    if(setup_tests()||valid_and_reordered_tests()||chained_and_maximum_tests()||rejected_frame_tests()||
       stale_and_inactive_tests()||timeout_and_saturation_tests()||osal_tests())return 1;
    printf("P4 real NIC/OSAL + SOEM v1.4 transport-mock: %u checks passed\n",checks);
    return 0;
}
