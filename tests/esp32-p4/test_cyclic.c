/* Actual fixed templates + actual NIC + upstream SOEM datagram-builder byte
 * oracle. Raw transport only is mocked; no SDK/device/network/heap is used.
 * Link p4_cyclic.c, port/nicdrv.c,port/osal.c,SOEM/ethercatbase.c, -lm, with
 * the same include paths as test_nicdrv.c plus src/firmware/main.
 */
#define main nic_regression_main
#define p4_raw_send nic_test_raw_send
#define p4_raw_receive nic_test_raw_receive
#include "test_nicdrv.c"
#undef p4_raw_send
#undef p4_raw_receive
#undef main
#include "../../src/firmware/main/p4_cyclic.h"

static bool reply_al;
static uint64_t send_delay,receive_delay;
size_t p4_raw_receive(void *data,size_t capacity){now_us+=(int64_t)receive_delay;receive_delay=0;return nic_test_raw_receive(data,capacity);}
static unsigned al_wkc=6,al_value=8;
bool p4_raw_send(const void *data,size_t size){
    bool ok=nic_test_raw_send(data,size);now_us+=(int64_t)send_delay;
    if(ok&&reply_al){
        TestFrame f=response(sends-1,al_wkc);
        f.data[18]=6; /* Broadcast ADP legitimately changes on the return. */
        f.data[26]=(uint8_t)al_value;f.data[27]=(uint8_t)(al_value>>8);
        enqueue(f.data,f.size);
    }
    return ok;
}
typedef struct {
    ecx_portt port;ec_slavet slaves[7];ec_groupt group[1];ec_idxstackT stack;
    ecx_contextt context;P4Cyclic cyclic;uint8_t map[50];int count;
} Fixture;
static void setup(Fixture *f){
    memset(f,0,sizeof(*f));reset_transport();send_delay=receive_delay=0;reply_al=false;al_wkc=6;al_value=8;
    assert(ecx_setupnic(&f->port,"p4",0));f->count=6;
    f->context=(ecx_contextt){.port=&f->port,.slavelist=f->slaves,.slavecount=&f->count,.grouplist=f->group,.idxstack=&f->stack};
    f->slaves[0].Obytes=f->slaves[0].Ibytes=25;f->slaves[0].outputs=f->map;f->slaves[0].inputs=f->map+25;
    f->group[0]=(ec_groupt){.Obytes=25,.Ibytes=25,.outputs=f->map,.inputs=f->map+25,.nsegments=1,.outputsWKC=4,.inputsWKC=4};
    f->group[0].IOsegment[0]=50;f->group[0].logstartaddr=0xa1b2c3d4U;
    for(unsigned i=0;i<50;i++)f->map[i]=(uint8_t)(i*3+1);
}
static int mapping_and_pool(void){
    Fixture f;
    for(unsigned bad=0;bad<15;bad++){
        setup(&f);
        switch(bad){
        case 0:f.count=5;break;case 1:f.group[0].Obytes=24;break;case 2:f.group[0].Ibytes=24;break;
        case 3:f.group[0].inputs=f.map+24;break;case 4:f.group[0].nsegments=2;break;
        case 5:f.group[0].IOsegment[0]=49;break;case 6:f.group[0].hasdc=1;break;
        case 7:f.group[0].blockLRW=1;break;case 8:f.group[0].outputsWKC=3;break;
        case 9:f.group[0].inputsWKC=3;break;case 10:f.stack.pushed=1;break;
        case 11:f.stack.pulled=1;break;case 12:f.port.failed=1;break;
        case 13:f.slaves[0].outputs=f.map+1;break;case 14:f.port.redport=(ecx_redportt*)&f;break;
        }
        CHECK(!p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50)&&!f.cyclic.prepared&&!sends);
        CHECK(p4_cyclic_send(&f.cyclic)<0&&!sends);
    }
    setup(&f);CHECK(!p4_cyclic_prepare(&f.cyclic,&f.context,f.map,49));
    CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));
    for(int i=0;i<EC_MAXBUF;i++)ecx_getindex(&f.port);
    CHECK(p4_cyclic_send(&f.cyclic)<0&&f.port.failed&&!f.cyclic.pending&&!sends);
    CHECK(p4_cyclic_send(&f.cyclic)<0&&!sends);p4_cyclic_reset(&f.cyclic);CHECK(f.port.failed);
    return 0;
}
static int byte_oracle_and_copy(void){
    Fixture f;setup(&f);CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));
    ec_bufT expected;memset(expected,0,sizeof(expected));ec_setupheader(expected);
    const int index=(f.port.lastidx+1)%EC_MAXBUF;
    ecx_setupdatagram(&f.port,expected,EC_CMD_LRW,(uint8)index,0xc3d4,0xa1b2,50,f.map);
    CHECK(p4_cyclic_send(&f.cyclic)==78&&sends==1&&f.cyclic.pending);
    memcpy(expected+6,sent[0].data+6,6);CHECK(sent[0].size==78&&!memcmp(expected,sent[0].data,78));
    CHECK(f.stack.pushed==0&&f.stack.pulled==0);
    uint8_t state[2]={8,8};unsigned before=sends;
    CHECK(p4_cyclic_send(&f.cyclic)<0&&p4_cyclic_al(&f.cyclic,now_us+100,state)<0&&sends==before&&state[0]==0&&state[1]==0);
    TestFrame r=response(0,12);for(unsigned i=0;i<50;i++)r.data[26+i]=(uint8_t)(0xf0-i);
    enqueue(r.data,r.size);CHECK(p4_cyclic_receive(&f.cyclic,100)==12&&!f.cyclic.pending);
    CHECK(!memcmp(f.map,r.data+26,50)&&f.port.rxbufstat[index]==EC_BUF_EMPTY);
    CHECK(f.stack.pushed==0&&f.stack.pulled==0);
    /* The input AND returned output region are copied even for WKC0. The
     * master rejects non12; transport must not hide a syntactically valid0. */
    CHECK(p4_cyclic_send(&f.cyclic)==78);r=response(1,0);memset(r.data+26,0x5a,50);enqueue(r.data,r.size);
    CHECK(p4_cyclic_receive(&f.cyclic,100)==0);for(unsigned i=0;i<50;i++)CHECK(f.map[i]==0x5a);
    const int next=(f.port.lastidx+1)%EC_MAXBUF;uint8_t zero[2]={0};
    ecx_setupdatagram(&f.port,expected,EC_CMD_BRD,(uint8)next,0,ECT_REG_ALSTAT,2,zero);
    reply_al=true;CHECK(p4_cyclic_al(&f.cyclic,now_us+100,state)==6&&state[0]==8&&!state[1]);
    memcpy(expected+6,sent[2].data+6,6);CHECK(sent[2].size==30&&!memcmp(expected,sent[2].data,30));
    CHECK(f.port.rxbufstat[next]==EC_BUF_EMPTY&&!f.cyclic.pending&&!f.stack.pushed&&!f.stack.pulled);
    al_wkc=0;state[0]=state[1]=8;CHECK(p4_cyclic_al(&f.cyclic,now_us+100,state)==0&&state[0]==0&&state[1]==0);
    al_wkc=5;CHECK(p4_cyclic_al(&f.cyclic,now_us+100,state)==5&&state[0]==8); /* Master owns exact6 guard. */
    return 0;
}
static int stale_bounds_timeout(void){
    Fixture f;setup(&f);CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));
    CHECK(p4_cyclic_send(&f.cyclic)>0);unsigned first=f.cyclic.index;TestFrame old=response(0,12);
    p4_cyclic_cancel(&f.cyclic);CHECK(f.port.rxbufstat[first]==EC_BUF_EMPTY);
    f.port.lastidx=(int)((first+EC_MAXBUF-1)%EC_MAXBUF);CHECK(p4_cyclic_send(&f.cyclic)>0&&f.cyclic.index==first);
    TestFrame current=response(1,12);memset(current.data+26,0x4b,50);
    enqueue(old.data,old.size);enqueue(current.data,current.size);
    CHECK(p4_cyclic_receive(&f.cyclic,100)==12&&f.map[0]==0x4b);
    CHECK(memcmp(old.data+6,current.data+6,6));
    for(unsigned malformed=0;malformed<4;malformed++){
        CHECK(p4_cyclic_send(&f.cyclic)>0);TestFrame good=response(sends-1,12),bad=good;
        if(malformed==0)bad.size--;if(malformed==1)bad.data[16]=EC_CMD_BRD;
        if(malformed==2)bad.data[11]^=1;if(malformed==3)bad.data[14]--;
        enqueue(bad.data,bad.size);enqueue(good.data,good.size);CHECK(p4_cyclic_receive(&f.cyclic,100)==12);
    }
    CHECK(p4_cyclic_send(&f.cyclic)>0);unsigned slot=f.cyclic.index;int64_t began=now_us;
    CHECK(p4_cyclic_receive(&f.cyclic,20)==EC_NOFRAME&&now_us-began>=20&&!f.cyclic.pending&&f.port.rxbufstat[slot]==EC_BUF_EMPTY);
    CHECK(p4_cyclic_send(&f.cyclic)>0);slot=f.cyclic.index;unsigned previous_reads=reads;
    CHECK(p4_cyclic_receive(&f.cyclic,0)==EC_NOFRAME&&reads==previous_reads&&f.port.rxbufstat[slot]==EC_BUF_EMPTY);
    uint8_t state[2]={8,8};unsigned previous_sends=sends;
    CHECK(p4_cyclic_al(&f.cyclic,now_us-1,state)==EC_NOFRAME&&sends==previous_sends&&state[0]==0&&state[1]==0);
    began=now_us;CHECK(p4_cyclic_al(&f.cyclic,began+20,state)==EC_NOFRAME&&sends==previous_sends+1&&now_us-began<25&&!f.cyclic.pending);
    send_ok=false;CHECK(p4_cyclic_send(&f.cyclic)<0&&!f.cyclic.pending);send_ok=true;
    CHECK(p4_cyclic_send(&f.cyclic)>0);slot=f.cyclic.index;p4_cyclic_reset(&f.cyclic);
    CHECK(!f.cyclic.prepared&&!f.cyclic.pending&&f.port.rxbufstat[slot]==EC_BUF_EMPTY);
    CHECK(p4_cyclic_send(&f.cyclic)<0);
    return 0;
}
static int wrap_and_out_of_order(void){
    Fixture f;setup(&f);CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));
    TestFrame old={0};
    for(unsigned n=0;n<2*EC_MAXBUF+1U;n++){
        CHECK(p4_cyclic_send(&f.cyclic)>0&&f.cyclic.index==(n+1)%EC_MAXBUF);
        TestFrame good=response(sends-1,12);good.data[26]=(uint8_t)n;
        if(!n)old=good;
        if(n==EC_MAXBUF){CHECK(memcmp(old.data+6,good.data+6,6));enqueue(old.data,old.size);}
        enqueue(good.data,good.size);CHECK(p4_cyclic_receive(&f.cyclic,100)==12&&f.map[0]==(uint8_t)n);
    }
    /* An unrelated outstanding normal-pool reply may arrive first. The NIC
     * caches it; the fixed exchange releases only its own slot. */
    setup(&f);CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));CHECK(p4_cyclic_send(&f.cyclic)>0);
    unsigned own=f.cyclic.index;int other=transmit(&f.port,8);TestFrame unrelated=response(1,7),good=response(0,12);
    enqueue(unrelated.data,unrelated.size);enqueue(good.data,good.size);
    CHECK(p4_cyclic_receive(&f.cyclic,100)==12&&f.port.rxbufstat[own]==EC_BUF_EMPTY&&f.port.rxbufstat[other]==EC_BUF_RCVD);
    unsigned before=reads;CHECK(ecx_inframe(&f.port,other,0)==7&&reads==before);ecx_setbufstat(&f.port,other,EC_BUF_EMPTY);
    return 0;
}
static int al_phase_timing(void){
 Fixture f;setup(&f);CHECK(p4_cyclic_prepare(&f.cyclic,&f.context,f.map,50));reply_al=true;
 P4CyclicAlTiming timing={99,99,99};uint8_t state[2]={0};send_delay=20;receive_delay=40;
 CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+100,state,&timing)==6&&state[0]==8&&!f.cyclic.pending);
 CHECK(timing.stage_mask==3&&timing.send_us==21&&timing.wait_us==43);
 unsigned before=sends;CHECK(p4_cyclic_al_timed(&f.cyclic,now_us,state,&timing)==EC_NOFRAME&&timing.stage_mask==0&&timing.send_us==0&&timing.wait_us==0&&sends==before);
 send_delay=0;reply_al=false;CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+20,state,&timing)==EC_NOFRAME&&timing.stage_mask==3&&timing.wait_us>0&&!f.cyclic.pending);
 send_ok=false;CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+100,state,&timing)==EC_NOFRAME&&timing.stage_mask==P4_CYCLIC_AL_SEND&&!timing.wait_us&&!f.cyclic.pending);send_ok=true;
 send_delay=(uint64_t)UINT32_MAX+1;CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+100,state,&timing)==EC_NOFRAME&&timing.stage_mask==P4_CYCLIC_AL_SEND&&timing.send_us==UINT32_MAX&&!timing.wait_us&&!f.cyclic.pending);
 send_delay=0;reply_al=true;receive_delay=(uint64_t)UINT32_MAX+1;
 CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+100,state,&timing)==6&&timing.stage_mask==3&&timing.wait_us==UINT32_MAX&&!f.cyclic.pending);
 /* A positive late reply is still returned by the unchanged NIC; the master
  * retains the outer absolute700us check and records its raw WKC before fail. */
 CHECK(p4_cyclic_al_timed(&f.cyclic,now_us+100,state,NULL)==6);
 return 0;
}
int main(void){
    if(mapping_and_pool()||byte_oracle_and_copy()||stale_bounds_timeout()||wrap_and_out_of_order()||al_phase_timing())return 1;
    printf("P4 fixed cyclic templates + real NIC/SOEM oracle: %u checks passed\n",checks);return 0;
}
