/* Real p4_master.c and SOEM v1.4.0 types, deterministic mock transport only.
 * Run from repository root after tools/esp32-p4/setup.sh:
 *
 * cc -std=c11 -O2 -Wall -Wextra -Werror \
 *   -Itests/esp32-p4/stubs -Isrc/firmware/components/soem/port \
 *   -I.local/SOEM/soem -I.local/SOEM/osal \
 *   tests/esp32-p4/test_master.c src/firmware/main/p4_settings.c -lm -o /tmp/pipnc-test-p4-master
 * /tmp/pipnc-test-p4-master
 *
 * cc -std=c11 -O1 -g -Wall -Wextra -Werror \
 *   -fsanitize=address,undefined -fno-sanitize-recover=all \
 *   -fno-omit-frame-pointer \
 *   -Itests/esp32-p4/stubs -Isrc/firmware/components/soem/port \
 *   -I.local/SOEM/soem -I.local/SOEM/osal \
 *   tests/esp32-p4/test_master.c src/firmware/main/p4_settings.c -lm -o /tmp/pipnc-test-p4-master-asan
 * /tmp/pipnc-test-p4-master-asan
 *
 * No SDK execution, network, sockets, Pi or hardware access occurs. This tests
 * commissioning/fault, controller staging and explicit recovery invariants,
 * not real EtherCAT timing or IO. No frame reaches real hardware.
 */
#ifdef NDEBUG
#error "This test requires enabled assertions; do not build with NDEBUG"
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/firmware/main/p4_master.c"
ec_slavet ec_slave[EC_MAXSLAVE];
ec_groupt ec_group[EC_MAXGROUP];
int ec_slavecount;
ecx_portt ecx_port;
static ec_idxstackT cyclic_stack;
ecx_contextt ecx_context={.port=&ecx_port,.slavelist=ec_slave,.slavecount=&ec_slavecount,.grouplist=ec_group,.idxstack=&cyclic_stack};
static int64_t clock_us=1000000;
static bool link_up=true,bad_identity,bad_sdo,bad_pdo,bad_map;
static unsigned writes,sends,op_requests,closes,maps,inits;
static unsigned diagnostic_sends,diagnostic_waits,diagnostic_releases;
static uint16_t diagnostic_address;
static int diagnostic_wkc[P4_MASTER_SLAVES+1];
static bool diagnostic_send_fails;
static P4MachineSettings expected_config;
static int process_wkc=P4_MASTER_EXPECTED_WKC,receive_us=100;
static uint16_t al=EC_STATE_PRE_OP,wd_div[P4_MASTER_SLAVES+1],wd_time[P4_MASTER_SLAVES+1];
static uint32_t object_values[P4_MASTER_SLAVES+1][10];
static unsigned checks;
static bool template_prepare_fails;
static unsigned template_prepares,template_sends,template_receives,template_als;
static bool in_template_send,in_template_receive;
static unsigned transmit_us=25,al_transmit_us=5;
static uint64_t al_receive_us=30;
static int al_reply_wkc=P4_MASTER_SLAVES;
static unsigned discovered_count=P4_MASTER_SLAVES;
static bool drive_error_on_map, sync_error_on_map, reset_clears=true, reset_ready=true;
static bool recovery_bad_wkc, recovery_moves,recovery_sync;
static unsigned recovery_drop_phase;
static unsigned reset_frames, nonzero_frames;
static int64_t first_reset_us, first_low_after_reset_us;
static uint64_t controller_sequence;
static unsigned extra_sleep_us;
#define CHECK(x) do {checks++;assert(x);} while(0)
static const uint32_t map1600[]={0x70000101,0x70000201,0x70000301,0x70000401,0x00000004,0x00000008,0x70001110};
static const uint32_t map1602[]={0x70100101,0x70100201,0x70100301,0x00000005,0x00000008};
static const uint32_t map1604[]={0x70102110};
static const uint32_t map1a00[]={0x60000101,0x60000201,0x60000301,0x60000401,0x60000501,0x00000002,0x60000801,0x60000901,0x60000a01,0x60000b01,0x00000001,0x60000d01,0x1c322001,0x00000001,0x18000901,0x60001110,0x60001210};
static const uint32_t map1a03[]={0x60100101,0x60100201,0x60100301,0x60100401,0x60100501,0x60100601,0x60100701,0x00000001,0x00000003,0x60100c01,0x60100d01,0x1c322001,0x00000001,0x18030901};
static void wr(void *target,uint32_t value,int size){uint8_t *p=target;for(int i=0;i<size;i++)p[i]=(uint8_t)(value>>(8*i));}
static int object_slot(uint16_t index,uint8_t sub,int *size){
 if(index==0x8012){*size=1;switch(sub){case 1:return 0;case 5:return 1;case 8:return 2;case 0x30:return 6;case 0x32:return 7;case 0x36:return 8;}}
 if(index==0x8010){*size=2;switch(sub){case 6:return 3;case 1:return 4;case 2:return 5;case 3:return 9;}}
 return -1;
}
int64_t esp_timer_get_time(void){return clock_us;}
bool p4_network_link_up(void){return link_up;}
int osal_usleep(uint32 usec){clock_us+=usec+extra_sleep_us;return 0;}
int ec_init(const char *name){CHECK(!strcmp(name,"p4"));inits++;return 1;}
void ec_close(void){closes++;}
int ec_config_init(uint8 table){
 CHECK(!table);memset(ec_slave,0,sizeof(ec_slave));memset(ec_group,0,sizeof(ec_group));memset(object_values,0,sizeof(object_values));
 ec_slavecount=(int)discovered_count;for(unsigned s=1;s<=P4_MASTER_SLAVES;s++){ec_slave[s].eep_man=2;ec_slave[s].eep_id=products[s-1];ec_slave[s].eep_rev=0x10000+s;ec_slave[s].configadr=(uint16_t)s;ec_slave[s].state=EC_STATE_PRE_OP;}
 if(bad_identity)ec_slave[P4_MASTER_LAST_DRIVE_SLAVE].eep_id=0x1b813053;
 al=EC_STATE_PRE_OP;return (int)discovered_count;
}
uint16 ec_statecheck(uint16 slave,uint16 state,int timeout){(void)slave;CHECK(timeout>0);al=state;for(unsigned s=0;s<=P4_MASTER_SLAVES;s++)ec_slave[s].state=state;return state;}
int ec_SDOread(uint16 slave,uint16 index,uint8 sub,boolean ca,int *size,void *data,int timeout){
 CHECK(slave>=P4_MASTER_FIRST_DRIVE_SLAVE&&slave<=P4_MASTER_LAST_DRIVE_SLAVE&&!ca&&timeout<=50000);
 if(index==0x1c12||index==0x1c13){if(!sub){CHECK(*size==1);wr(data,index==0x1c12?3:2,1);}else{CHECK(*size==2);static const uint16_t rx[]={0x1600,0x1602,0x1604},tx[]={0x1a00,0x1a03};wr(data,index==0x1c12?rx[sub-1]:tx[sub-1],2);}return 1;}
 const uint32_t *values=NULL;unsigned count=0;
 #define MAP(idx,array) if(index==idx){values=array;count=sizeof(array)/sizeof(*array);}
 MAP(0x1600,map1600) MAP(0x1602,map1602) MAP(0x1604,map1604) MAP(0x1a00,map1a00) MAP(0x1a03,map1a03)
 #undef MAP
 if(values){if(!sub){CHECK(*size==1);wr(data,count,1);}else{CHECK(*size==4&&sub<=count);uint32_t value=values[sub-1];if(bad_pdo&&index==0x1a00&&sub==16)value=0x6000110f;wr(data,value,4);}return 1;}
 int expected=0,slot=object_slot(index,sub,&expected);CHECK(slot>=0&&*size==expected);uint32_t value=object_values[slave][slot];if(bad_sdo&&slot==9)value--;wr(data,value,expected);return 1;
}
int ec_SDOwrite(uint16 slave,uint16 index,uint8 sub,boolean ca,int size,void *data,int timeout){
 CHECK(slave>=P4_MASTER_FIRST_DRIVE_SLAVE&&slave<=P4_MASTER_LAST_DRIVE_SLAVE&&!ca&&timeout<=50000);int expected=0,slot=object_slot(index,sub,&expected);CHECK(slot>=0&&size==expected);
 const uint8_t *p=data;uint32_t value=p[0]|(size==2?(uint32_t)p[1]<<8:0);const uint32_t allowed[]={1,1,1,expected_config.full_steps_per_rev,expected_config.run_current_ma,expected_config.hold_current_ma,0,0,0,expected_config.supply_voltage_mv};CHECK(value==allowed[slot]);object_values[slave][slot]=value;writes++;return 1;
}
int ec_FPWR(uint16 slave,uint16 reg,uint16 length,void *data,int timeout){CHECK(slave>=P4_MASTER_DO_SLAVE&&slave<=P4_MASTER_LAST_DRIVE_SLAVE&&length==2&&timeout<=20000);if(reg==0x400)wd_div[slave]=get16(data);else{CHECK(reg==0x420);wd_time[slave]=get16(data);}return 1;}
int ec_FPRD(uint16 slave,uint16 reg,uint16 length,void *data,int timeout){
 CHECK(slave>=P4_MASTER_DO_SLAVE&&slave<=P4_MASTER_LAST_DRIVE_SLAVE&&timeout<=20000);
 if(reg==0x400||reg==0x420){CHECK(length==2);wr(data,reg==0x400?wd_div[slave]:wd_time[slave],2);return 1;}
 unsigned sm=slave==P4_MASTER_DO_SLAVE?0:2;CHECK(reg==ECT_REG_SM0+8*sm&&length==8);memset(data,0,length);uint8_t *p=data;wr(p+2,slave==P4_MASTER_DO_SLAVE?1:8,2);p[4]=0x40;p[6]=1;return 1;
}
int ec_config_map(void *map){
 maps++;CHECK(writes==30);uint8_t *p=map;ec_slave[0].outputs=p;ec_slave[0].inputs=p+25;ec_slave[0].Obytes=25;ec_slave[0].Ibytes=25;
 ec_group[0].Obytes=25;ec_group[0].Ibytes=25;ec_group[0].nsegments=1;ec_group[0].outputsWKC=4;ec_group[0].inputsWKC=4;
 ec_slave[P4_MASTER_DI_SLAVE].Ibytes=1;ec_slave[P4_MASTER_DI_SLAVE].Ibits=8;ec_slave[P4_MASTER_DI_SLAVE].inputs=p+25;*ec_slave[P4_MASTER_DI_SLAVE].inputs=0xa5;
 for(unsigned s=P4_MASTER_DO_SLAVE;s<=P4_MASTER_LAST_DRIVE_SLAVE;s++){
  ec_slave[s].Obytes=s==P4_MASTER_DO_SLAVE?1:8;ec_slave[s].Obits=(uint16_t)(ec_slave[s].Obytes*8);
  ec_slave[s].outputs=p+(s==P4_MASTER_DO_SLAVE?0:1+(s-P4_MASTER_FIRST_DRIVE_SLAVE)*8);
  if(s>=P4_MASTER_FIRST_DRIVE_SLAVE){ec_slave[s].Ibytes=8;ec_slave[s].Ibits=64;ec_slave[s].inputs=p+26+(s-P4_MASTER_FIRST_DRIVE_SLAVE)*8;wr(ec_slave[s].inputs+6,0x8001|(drive_error_on_map?8:0)|(sync_error_on_map?0x2000:0),2);}
 }
 if(bad_map)ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+1].Ibytes=10;return 50;
}

int ec_send_processdata(void){
 CHECK(in_template_send||!cyclic.pending);
 CHECK(report.mapped);bool any=false,reset=false;
 const uint8_t digital=ec_slave[P4_MASTER_DO_SLAVE].outputs[0];
 CHECK(digital<=7&&digital==report.outputs[0]);
 bool literal_zero=true,actuators_off=true;
 for(unsigned i=0;i<P4_MASTER_OUTPUT_BYTES;i++){
  if(report.outputs[i])literal_zero=false;
  if(report.outputs[i]&(i==0?0xfeU:0xffU))actuators_off=false;
 }
 CHECK(report.all_outputs_zero==literal_zero&&report.actuators_off==actuators_off);
 if(report.state==P4_MASTER_FAULT)CHECK(digital==0&&literal_zero);
 if(cyclic.prepared&&!report.fault&&(report.state==P4_MASTER_SAFEOP||report.state==P4_MASTER_OPERATIONAL))CHECK(digital&1U);
 for(unsigned i=0;i<P4_MASTER_DRIVES;i++){
  const uint8_t *p=ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+i].outputs;
  for(unsigned n=0;n<4;n++)CHECK(p[n]==0);
  const uint16_t ctrl=get16(p+4);const int16_t velocity=(int16_t)get16(p+6);
  if(report.recovery_active){CHECK((ctrl==0||ctrl==2)&&velocity==0&&digital==1);}
  else if(report.motion_enabled){CHECK(ctrl==0||ctrl==1||ctrl==2||ctrl==5);CHECK(velocity>=-configured_velocity_limit[i]&&velocity<=configured_velocity_limit[i]);}
  else CHECK(ctrl==0&&velocity==0&&(digital&0xfeU)==0);
  if(ctrl||velocity)any=true;if(ctrl==2)reset=true;
 }
 if(reset){if(!reset_frames)first_reset_us=clock_us;reset_frames++;}
 else if(reset_frames&&!first_low_after_reset_us)first_low_after_reset_us=clock_us;
 if(any||(digital&0xfeU))nonzero_frames++; /* Actuator frames, fixed Alive excluded. */
 sends++;clock_us+=transmit_us;return 1;
}
int ec_receive_processdata(int timeout){
 CHECK(in_template_receive||!cyclic.pending);
 CHECK(timeout>0&&timeout<=700);clock_us+=receive_us;
 if(report.recovery_active&&recovery_phase==RECOVERY_LOW_SETTLE&&reset_clears){
  for(unsigned i=0;i<P4_MASTER_DRIVES;i++){uint8_t *p=ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+i].inputs+6;wr(p,(get16(p)&~9U)|(reset_ready?1U:0U),2);}
 }
 if(report.recovery_active&&recovery_phase==RECOVERY_HIGH&&recovery_moves)wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+2,1,2);
 if(report.recovery_active&&recovery_phase==RECOVERY_HIGH&&recovery_sync)wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+6,0x2001,2);
 if(report.recovery_active&&((recovery_drop_phase==1&&recovery_phase==RECOVERY_LOW)||(recovery_drop_phase==2&&recovery_phase==RECOVERY_HIGH)||(recovery_drop_phase==3&&recovery_phase==RECOVERY_LOW_SETTLE)))ec_slave[P4_MASTER_DI_SLAVE].inputs[0]=0;
 return report.recovery_active&&recovery_phase==RECOVERY_HIGH&&recovery_bad_wkc?P4_MASTER_EXPECTED_WKC-1:process_wkc;
}
int ec_BWR(uint16 adp,uint16 reg,uint16 length,void *data,int timeout){CHECK(!cyclic.pending&&!adp&&reg==ECT_REG_ALCTL&&length==2&&timeout<=20000);uint16_t value=get16(data);CHECK(value==EC_STATE_SAFE_OP||value==EC_STATE_OPERATIONAL);if(value==EC_STATE_OPERATIONAL)op_requests++;al=value;clock_us+=20;return link_up?(int)P4_MASTER_SLAVES:0;}
int ec_BRD(uint16 adp,uint16 reg,uint16 length,void *data,int timeout){CHECK(!cyclic.pending&&!adp&&reg==ECT_REG_ALSTAT&&length==2&&timeout>0&&timeout<=700);wr(data,al,2);clock_us+=(int64_t)al_receive_us;return link_up?al_reply_wkc:0;}
/* Fixed-wire bytes/cookie/timeout behavior is tested against the real NIC in
 * test_cyclic.c. Here only that external transport boundary is mocked so all
 * actual master admission/output/fault paths keep their original assertions. */
bool p4_cyclic_prepare(P4Cyclic *c,ecx_contextt *context,void *map,size_t bytes){CHECK(context==&ecx_context&&map==io_map&&bytes==50&&!report.cyclic_templates_active);template_prepares++;c->prepared=!template_prepare_fails;return c->prepared;}
void p4_cyclic_cancel(P4Cyclic *c){c->pending=false;}
void p4_cyclic_reset(P4Cyclic *c){memset(c,0,sizeof(*c));}
int p4_cyclic_send(P4Cyclic *c){CHECK(c->prepared&&!c->pending&&report.cyclic_templates_active&&report.state==P4_MASTER_OPERATIONAL);template_sends++;c->pending=true;in_template_send=true;int result=ec_send_processdata();in_template_send=false;return result;}
int p4_cyclic_receive(P4Cyclic *c,int timeout){CHECK(c->prepared&&c->pending&&report.cyclic_templates_active);template_receives++;in_template_receive=true;int result=ec_receive_processdata(timeout);in_template_receive=false;c->pending=false;return result;}
int p4_cyclic_al_timed(P4Cyclic *c,int64_t deadline,uint8_t state[2],P4CyclicAlTiming *timing){
 CHECK(c->prepared&&report.cyclic_templates_active);template_als++;state[0]=state[1]=0;
 if(timing)memset(timing,0,sizeof(*timing));
 if(deadline<=clock_us)return EC_NOFRAME;
 clock_us+=al_transmit_us;
 if(timing){timing->stage_mask=P4_CYCLIC_AL_SEND;timing->send_us=al_transmit_us;}
 int64_t left=deadline-clock_us;if(left<=0)return EC_NOFRAME;
 int64_t began=clock_us;int result=ec_BRD(0,ECT_REG_ALSTAT,2,state,(int)left);
 if(timing){timing->stage_mask|=P4_CYCLIC_AL_WAIT;timing->wait_us=duration_us(clock_us-began);}return result;
}
int p4_cyclic_al(P4Cyclic *c,int64_t deadline,uint8_t state[2]){return p4_cyclic_al_timed(c,deadline,state,NULL);}
int ecx_getindex(ecx_portt *port){CHECK(port==&ecx_port);return 0;}
int ecx_setupdatagram(ecx_portt *port,void *frame,uint8 command,uint8 index,uint16 adp,uint16 ado,uint16 length,void *data){
 CHECK(port==&ecx_port&&frame==&port->txbuf[0]&&command==EC_CMD_FPRD&&!index);
 CHECK(adp>=1&&adp<=P4_MASTER_SLAVES&&ado==ECT_REG_ALSTAT&&length==6);diagnostic_address=adp;
 const uint8_t *p=data;for(unsigned i=0;i<6;i++)CHECK(p[i]==0);return 0;
}
int ecx_outframe_red(ecx_portt *port,int index){CHECK(port==&ecx_port&&!index);diagnostic_sends++;clock_us+=20;return diagnostic_send_fails?-1:32;}
int ecx_waitinframe(ecx_portt *port,int index,int timeout){
 CHECK(port==&ecx_port&&!index&&timeout==1980);diagnostic_waits++;clock_us+=timeout;
 uint8_t *p=&port->rxbuf[0][EC_HEADERSIZE];wr(p,diagnostic_address==P4_MASTER_LAST_DRIVE_SLAVE?EC_STATE_SAFE_OP+EC_STATE_ERROR:EC_STATE_SAFE_OP,2);wr(p+2,0xbeef,2);wr(p+4,0x001b+diagnostic_address,2);
 return diagnostic_wkc[diagnostic_address];
}
void ecx_setbufstat(ecx_portt *port,int index,int status){CHECK(port==&ecx_port&&!index&&status==EC_BUF_EMPTY);diagnostic_releases++;}

static const char motion_ini[]=
 "[drive]\n"
 "run_current_ma=4200\n"
 "hold_current_ma=2100\n"
 "supply_voltage_mv=48000\n"
 "full_steps_per_rev=200\n"
 "\n"
 "[axis.X]\n"
 "mm_per_rev=10\n"
 "max_speed=100\n"
 "acceleration=20\n"
 "deceleration=20\n"
 "acceleration_cap=250\n"
 "deceleration_cap=250\n"
 "kv=5\n"
 "max_error=2\n"
 "tolerance=0.01\n"
 "path_kv=10\n"
 "path_deadband=0.001\n"
 "path_tolerance=0.002\n"
 "min_mm=0\n"
 "max_mm=400\n"
 "home_seek_mm_s=5\n"
 "home_release_mm_s=2\n"
 "home_acceleration=250\n"
 "home_search_mm=410\n"
 "home_release_mm=6\n"
 "home_mm=400\n"
 "home_seek_sign=1\n"
 "home_debounce=5\n"
 "\n"
 "[axis.Y]\n"
 "mm_per_rev=10\n"
 "max_speed=100\n"
 "acceleration=20\n"
 "deceleration=20\n"
 "acceleration_cap=250\n"
 "deceleration_cap=250\n"
 "kv=5\n"
 "max_error=2\n"
 "tolerance=0.01\n"
 "path_kv=10\n"
 "path_deadband=0.001\n"
 "path_tolerance=0.002\n"
 "min_mm=0\n"
 "max_mm=650\n"
 "home_seek_mm_s=5\n"
 "home_release_mm_s=2\n"
 "home_acceleration=250\n"
 "home_search_mm=660\n"
 "home_release_mm=6\n"
 "home_mm=0\n"
 "home_seek_sign=-1\n"
 "home_debounce=5\n"
 "\n"
 "[axis.Z]\n"
 "mm_per_rev=10\n"
 "max_speed=30\n"
 "acceleration=20\n"
 "deceleration=20\n"
 "acceleration_cap=125\n"
 "deceleration_cap=125\n"
 "kv=5\n"
 "max_error=2\n"
 "tolerance=0.01\n"
 "path_kv=5\n"
 "path_deadband=0.01\n"
 "path_tolerance=0.01\n"
 "min_mm=0\n"
 "max_mm=125\n"
 "home_seek_mm_s=5\n"
 "home_release_mm_s=2\n"
 "home_acceleration=125\n"
 "home_search_mm=135\n"
 "home_release_mm=3\n"
 "home_mm=125\n"
 "home_seek_sign=1\n"
 "home_debounce=5\n"
 "\n"
 "[workspace]\n"
 "selected_x=0\n"
 "selected_y=0\n"
 "selected_z=0\n"
 "min_slot_x=0\n"
 "min_slot_y=0\n"
 "min_slot_z=0\n"
 "max_slot_x=0\n"
 "max_slot_y=0\n"
 "max_slot_z=0\n"
 "limits_enabled=0\n"
 "z_guard=0\n"
;
static P4MachineSettings defaults(void){
 P4MachineSettings config;PipNcDiagnostic error={0};const char ini[]="[drive]\n";
 CHECK(p4_machine_settings_parse(&config,ini,sizeof(ini)-1,&error));return config;
}
static void reset(void){
 template_prepare_fails=false;template_prepares=template_sends=template_receives=template_als=0;
 in_template_send=in_template_receive=false;transmit_us=25;al_transmit_us=5;al_receive_us=30;al_reply_wkc=P4_MASTER_SLAVES;
 p4_master_stop();link_up=true;discovered_count=P4_MASTER_SLAVES;drive_error_on_map=sync_error_on_map=false;reset_clears=reset_ready=true;recovery_bad_wkc=recovery_moves=recovery_sync=false;recovery_drop_phase=0;extra_sleep_us=0;reset_frames=nonzero_frames=0;first_reset_us=first_low_after_reset_us=0;bad_identity=bad_sdo=bad_pdo=bad_map=false;process_wkc=P4_MASTER_EXPECTED_WKC;receive_us=100;
 writes=sends=op_requests=closes=maps=inits=0;clock_us+=10000;
 diagnostic_sends=diagnostic_waits=diagnostic_releases=0;diagnostic_send_fails=false;
 for(unsigned i=0;i<=P4_MASTER_SLAVES;i++)diagnostic_wkc[i]=1;
 expected_config=defaults();CHECK(p4_master_configure(&expected_config));
}
static void start(void){CHECK(p4_master_start()==0);CHECK(report.state==P4_MASTER_OPERATIONAL&&report.watchdog_verified&&report.valid_cycles==10&&report.sdo_writes_ok==30&&report.actuators_off&&writes==30&&maps==1&&op_requests==1);}
static void configuration(void){
 /* No commissioned attempt or transport access before explicit configuration. */
 CHECK(report.state==P4_MASTER_STOPPED&&!report.opened&&!startup_configured);
 CHECK(p4_master_start()<0&&!inits&&!writes&&!maps&&!sends&&!report.commission_attempts);
 CHECK(!p4_master_configure(NULL));CHECK(p4_master_start()<0&&!inits&&!writes);
 P4MachineSettings invalid=defaults();invalid.status=P4_SETTINGS_INVALID;
 CHECK(!p4_master_configure(&invalid));CHECK(p4_master_start()<0&&!inits);
 reset();invalid=expected_config;invalid.run_current_ma=4201;
 CHECK(!p4_master_configure(&invalid));CHECK(!startup_configured&&p4_master_start()<0&&!inits);
 invalid=expected_config;invalid.hold_current_ma=4201;CHECK(!p4_master_configure(&invalid));
 invalid=expected_config;invalid.supply_voltage_mv=7999;CHECK(!p4_master_configure(&invalid));
 invalid=expected_config;invalid.full_steps_per_rev=400;CHECK(!p4_master_configure(&invalid));
 invalid=expected_config;invalid.present_keys=16;CHECK(!p4_master_configure(&invalid));
 /* The copied explicit settings, not caller memory or hard-coded defaults,
  * must be written and read back for all three drives. */
 expected_config.run_current_ma=3000;expected_config.hold_current_ma=1200;expected_config.supply_voltage_mv=24000;
 P4MachineSettings caller=expected_config;CHECK(p4_master_configure(&caller));caller.run_current_ma=4000;caller.hold_current_ma=2000;caller.supply_voltage_mv=50000;
 CHECK(!inits&&!writes&&!maps&&!sends);start();
 for(unsigned slave=P4_MASTER_FIRST_DRIVE_SLAVE;slave<=P4_MASTER_LAST_DRIVE_SLAVE;slave++)CHECK(object_values[slave][4]==3000&&object_values[slave][5]==1200&&object_values[slave][9]==24000);
 P4MasterSnapshot before=report;P4MachineSettings replacement=defaults();
 CHECK(!p4_master_configure(&replacement)&&!p4_master_configure(NULL));
 CHECK(!memcmp(&before,&report,sizeof(before))&&startup_settings.run_current_ma==3000);
 /* An ordinary STOP can reuse the validated private copy; only an invalid
  * stopped reconfiguration revokes it. No reconfiguration while operational. */
 p4_master_stop();writes=sends=op_requests=maps=0;start();
 CHECK(startup_settings.run_current_ma==3000&&object_values[P4_MASTER_LAST_DRIVE_SLAVE][9]==24000);
 p4_master_stop();CHECK(!p4_master_configure(NULL));unsigned previous=inits;
 CHECK(p4_master_start()<0&&inits==previous&&report.state==P4_MASTER_STOPPED);
}
static void fault_diagnostics(void){
 reset();P4MasterSnapshot before=report;p4_master_diagnose_fault();CHECK(!memcmp(&before,&report,sizeof(report))&&!diagnostic_sends);
 start();before=report;p4_master_diagnose_fault();CHECK(!memcmp(&before,&report,sizeof(report))&&!diagnostic_sends);
 process_wkc=8;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_WKC&&!report.fault_details_collected);
 const unsigned output_sends=sends,output_writes=writes,op=op_requests;const uint64_t fault_cycle=report.first_fault_cycle,fault_us=report.first_fault_us,cycles=report.cycles;
 diagnostic_wkc[2]=0;diagnostic_wkc[3]=EC_NOFRAME;diagnostic_wkc[4]=2;
 p4_master_diagnose_fault();CHECK(report.fault_details_collected&&diagnostic_sends==P4_MASTER_SLAVES&&diagnostic_waits==P4_MASTER_SLAVES&&diagnostic_releases==P4_MASTER_SLAVES&&report.fault_diagnostic_us==2000*P4_MASTER_SLAVES);
 CHECK(report.fault==P4_MASTER_FAULT_WKC&&report.last_wkc==8&&report.cycles==cycles&&report.first_fault_cycle==fault_cycle&&report.first_fault_us==fault_us);
 CHECK(sends==output_sends&&writes==output_writes&&op_requests==op&&report.actuators_off&&!report.inputs_valid&&report.state==P4_MASTER_FAULT);
 for(unsigned i=0;i<P4_MASTER_SLAVES;i++){
  const P4MasterSlave *s=&report.slaves[i];CHECK(s->fault_read_wkc==diagnostic_wkc[i+1]);CHECK(s->fault_state_valid==(diagnostic_wkc[i+1]==1));
  if(s->fault_state_valid){CHECK(s->fault_al_state==(i==P4_MASTER_SLAVES-1?EC_STATE_SAFE_OP+EC_STATE_ERROR:EC_STATE_SAFE_OP));CHECK(s->fault_al_status==0x001c+i);}else CHECK(!s->fault_al_state&&!s->fault_al_status);
 }
 before=report;p4_master_diagnose_fault();CHECK(!memcmp(&before,&report,sizeof(report))&&diagnostic_sends==P4_MASTER_SLAVES);
 p4_master_stop();before=report;p4_master_diagnose_fault();CHECK(!memcmp(&before,&report,sizeof(report))&&diagnostic_sends==P4_MASTER_SLAVES);
 reset();start();CHECK(!report.fault_details_collected);process_wkc=8;clock_us+=1000;p4_master_cycle();diagnostic_send_fails=true;p4_master_diagnose_fault();
 CHECK(report.fault_details_collected&&diagnostic_sends==P4_MASTER_SLAVES&&!diagnostic_waits&&diagnostic_releases==P4_MASTER_SLAVES&&report.fault_diagnostic_us==20*P4_MASTER_SLAVES);
 for(unsigned i=0;i<P4_MASTER_SLAVES;i++)CHECK(!report.slaves[i].fault_state_valid&&report.slaves[i].fault_read_wkc==EC_NOFRAME);
}
static void start_motion(void){
 reset();PipNcDiagnostic error={0};CHECK(p4_machine_settings_parse(&expected_config,motion_ini,sizeof(motion_ini)-1,&error));
 CHECK(expected_config.motion_config_valid&&p4_master_configure(&expected_config));start();
 CHECK(report.motion_configured&&!report.motion_enabled&&!report.stage_valid&&report.actuators_off);
 CHECK(report.raw_velocity_limit[0]==32767&&report.raw_velocity_limit[1]==32767&&report.raw_velocity_limit[2]==9830);
 CHECK(p4_master_motion_permission(true));
}
static P4MasterOutputFrame hold_frame(void){
 P4MasterOutputFrame frame={.sequence=++controller_sequence,.control={5,5,5}};return frame;
}
static void soft_motion_caps(void){
 start_motion();P4MachineSettings next=expected_config;
 next.axis[0].max_speed=50.;next.axis[1].max_speed=25.;next.axis[2].max_speed=20.;
 PipNcDiagnostic error={0};CHECK(p4_machine_settings_rederive(&next,&error));
 P4MasterMotionCaps caps;memset(&caps,0xa5,sizeof(caps));CHECK(p4_master_prepare_motion_caps(&next,&caps));
 CHECK(caps.velocity_range==1&&caps.raw_velocity_limit[0]==16383&&caps.raw_velocity_limit[1]==8191&&caps.raw_velocity_limit[2]==6553);
 const unsigned io[]={writes,sends,op_requests,closes,maps,inits};
 const P4MachineSettings startup_before=startup_settings;P4MasterSnapshot expected=report;
 memcpy(expected.raw_velocity_limit,caps.raw_velocity_limit,sizeof(expected.raw_velocity_limit));
 CHECK(p4_master_apply_motion_caps(&caps));CHECK(!memcmp(&expected,&report,sizeof(report)));
 CHECK(!memcmp(&startup_before,&startup_settings,sizeof(startup_before)));
 CHECK(writes==io[0]&&sends==io[1]&&op_requests==io[2]&&closes==io[3]&&maps==io[4]&&inits==io[5]);
 CHECK(report.state==P4_MASTER_OPERATIONAL&&report.motion_enabled&&report.actuators_off);
 /* Calibration/fullscale are NC geometry, not startup drive SDOs. Pure
  * preflight validates the new derived values; paired Control apply owns REF. */
 next.axis[0].mm_per_rev=5.;next.axis[0].max_speed=40.;
 CHECK(p4_machine_settings_rederive(&next,&error)&&next.axis[0].counts_per_mm==2560);
 CHECK(p4_master_prepare_motion_caps(&next,&caps)&&caps.raw_velocity_limit[0]==26213);
 CHECK(p4_master_apply_motion_caps(&caps)&&configured_velocity_limit[0]==26213);
 CHECK(!memcmp(&startup_before,&startup_settings,sizeof(startup_before))&&writes==io[0]&&sends==io[1]);
 /* Invalid pure preflight never consults/mutates master state or clobbers a
  * previously prepared result, including an invalid last axis. */
 for(unsigned bad=0;bad<5;bad++){
  P4MachineSettings invalid=next;P4MasterMotionCaps unchanged=caps;P4MasterSnapshot before=report;
  if(bad==0)invalid.axis[2].max_speed=INFINITY;
  if(bad==1)invalid.axis[2].counts_per_mm++;
  if(bad==2)invalid.axis[2].velocity_full_scale_mm_s+=1.;
  if(bad==3)invalid.full_steps_per_rev=400;
  if(bad==4)invalid=defaults();
  CHECK(!p4_master_prepare_motion_caps(&invalid,&unchanged));CHECK(!memcmp(&unchanged,&caps,sizeof(caps)));
  CHECK(!memcmp(&before,&report,sizeof(report)));
 }
 CHECK(!p4_master_prepare_motion_caps(NULL,&caps)&&!p4_master_prepare_motion_caps(&next,NULL));
 for(unsigned bad=0;bad<8;bad++){
  P4MasterMotionCaps invalid=caps;P4MasterSnapshot before=report;int16_t limits[3];memcpy(limits,configured_velocity_limit,sizeof(limits));
  if(bad<3)invalid.raw_velocity_limit[bad]=0;
  if(bad==3)invalid.run_current_ma--;if(bad==4)invalid.hold_current_ma--;
  if(bad==5)invalid.supply_voltage_mv--;if(bad==6)invalid.full_steps_per_rev--;if(bad==7)invalid.velocity_range=2;
  invalid.raw_velocity_limit[0]=bad?123:0; /* Catch partial first-axis publication. */
  CHECK(!p4_master_apply_motion_caps(&invalid));CHECK(!memcmp(&before,&report,sizeof(report)));
  CHECK(!memcmp(limits,configured_velocity_limit,sizeof(limits)));
 }
 CHECK(!p4_master_apply_motion_caps(NULL));
 const P4MasterSnapshot healthy=report;uint8_t mapped[25];memcpy(mapped,ec_slave[P4_MASTER_DO_SLAVE].outputs,sizeof(mapped));
 for(unsigned bad=0;bad<14;bad++){
  report=healthy;memcpy(ec_slave[P4_MASTER_DO_SLAVE].outputs,mapped,sizeof(mapped));
  if(bad==0)report.state=P4_MASTER_STOPPED;if(bad==1)report.fault=P4_MASTER_FAULT_WKC;
  if(bad==2)report.inputs_valid=false;if(bad==3)report.recovery_active=true;
  if(bad==4)report.sample_time_us=(uint64_t)clock_us-2001;if(bad==5)report.sample_time_us=(uint64_t)clock_us+1;
  if(bad==6)report.last_wkc--;if(bad==7)report.aggregate_al_state=4;
  if(bad==8)report.outputs[0]=3;if(bad==9)ec_slave[P4_MASTER_DO_SLAVE].outputs[0]=3;
  if(bad==10)put16(report.outputs+1+6,1);
  if(bad==11)put16(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].outputs+4,1);
  if(bad==12)ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].outputs[0]=1;
  if(bad==13)cyclic.pending=true;
  P4MasterSnapshot before=report;CHECK(!p4_master_apply_motion_caps(&caps));CHECK(!memcmp(&before,&report,sizeof(report)));
  CHECK(!memcmp(configured_velocity_limit,healthy.raw_velocity_limit,sizeof(configured_velocity_limit)));cyclic.pending=false;
 }
 report=healthy;memcpy(ec_slave[P4_MASTER_DO_SLAVE].outputs,mapped,sizeof(mapped));
 /* A queued HOLD remains single-use and keeps its deadline/highwater. A
  * queued move/AUX/reset or expired stage cannot be hidden by a cap update. */
 P4MasterOutputFrame frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));
 P4MasterSnapshot before=report;const uint64_t highwater=stage_highwater;P4MasterOutputFrame prior_stage=staged;
 CHECK(p4_master_apply_motion_caps(&caps));CHECK(!memcmp(&before,&report,sizeof(report))&&stage_highwater==highwater&&!memcmp(&prior_stage,&staged,sizeof(staged)));
 for(unsigned bad=0;bad<5;bad++){
  staged=prior_stage;report=before;
  if(bad==0)staged.velocity[2]=1;if(bad==1)staged.control[2]=1;
  if(bad==2)staged.aux_mask=1;if(bad==3)staged.reset_authorized=true;
  if(bad==4)report.stage_valid_until_us=(uint64_t)clock_us;
  const P4MasterSnapshot unchanged=report;CHECK(!p4_master_apply_motion_caps(&caps));CHECK(!memcmp(&unchanged,&report,sizeof(report)));
 }
 staged=prior_stage;report=before;clock_us+=1000;p4_master_cycle();
 CHECK(report.state==P4_MASTER_OPERATIONAL&&get16(report.outputs+5)==5&&p4_master_apply_motion_caps(&caps));
 frame=hold_frame();frame.control[0]=1;frame.velocity[0]=caps.raw_velocity_limit[0];
 CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));clock_us+=1000;p4_master_cycle();
 CHECK(report.state==P4_MASTER_OPERATIONAL&&(int16_t)get16(report.outputs+7)==caps.raw_velocity_limit[0]);
 frame=hold_frame();frame.control[0]=1;frame.velocity[0]=caps.raw_velocity_limit[0]+1;
 CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&report.fault==P4_MASTER_FAULT_OUTPUT);
 /* The same cache update also works offline, without commissioning or hiding
  * the preceding fault. No freshness test may demand nonexistent stopped IO. */
 p4_master_stop();CHECK(report.state==P4_MASTER_STOPPED&&!report.opened&&report.fault==P4_MASTER_FAULT_OUTPUT);
 const unsigned stopped_io[]={writes,sends,op_requests,closes,maps,inits};
 next.axis[0].max_speed=20.;CHECK(p4_machine_settings_rederive(&next,&error));
 CHECK(p4_master_prepare_motion_caps(&next,&caps));before=report;
 memcpy(before.raw_velocity_limit,caps.raw_velocity_limit,sizeof(before.raw_velocity_limit));
 CHECK(p4_master_apply_motion_caps(&caps)&&!memcmp(&before,&report,sizeof(report)));
 CHECK(writes==stopped_io[0]&&sends==stopped_io[1]&&op_requests==stopped_io[2]&&closes==stopped_io[3]&&maps==stopped_io[4]&&inits==stopped_io[5]);
 const P4MasterSnapshot closed=report;
 for(unsigned bad=0;bad<5;bad++){
  report=closed;
  if(bad==0)report.opened=true;if(bad==1)report.motion_enabled=true;if(bad==2)report.stage_valid=true;
  if(bad==3)report.all_outputs_zero=false;if(bad==4)report.outputs[24]=1;
  before=report;CHECK(!p4_master_apply_motion_caps(&caps)&&!memcmp(&before,&report,sizeof(report)));
 }
 report=closed;
}
static void output_stages(void){
 reset();start();CHECK(!p4_master_motion_permission(true));P4MasterOutputFrame frame=hold_frame();CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));CHECK(!nonzero_frames);
 start_motion();frame=hold_frame();frame.control[0]=1;frame.velocity[0]=32767;frame.control[1]=1;frame.velocity[1]=-32767;frame.control[2]=1;frame.velocity[2]=9830;frame.aux_mask=3;
 const uint64_t first=frame.sequence;CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));CHECK(report.stage_valid&&report.actuators_off);
 memset(&frame,0,sizeof(frame));clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&!report.stage_valid&&report.motion_enabled&&!report.actuators_off&&report.last_output_sequence==first);
 CHECK(report.outputs[0]==7&&get16(report.outputs+5)==1&&(int16_t)get16(report.outputs+7)==32767&&(int16_t)get16(report.outputs+15)==-32767&&(int16_t)get16(report.outputs+23)==9830);
 for(unsigned a=0;a<3;a++)for(unsigned b=0;b<4;b++)CHECK(report.outputs[1+a*8+b]==0);
 clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&!report.motion_enabled&&!report.stage_valid&&report.actuators_off&&report.stage_expirations==1);CHECK(nonzero_frames==1);
 for(unsigned a=0;a<3;a++)for(unsigned n=0;n<9;n++){
  start_motion();frame=hold_frame();
  switch(n){case 0:frame.control[a]=3;break;case 1:frame.control[a]=4;break;case 2:frame.control[a]=6;break;case 3:frame.control[a]=0xffff;break;case 4:frame.control[a]=0;frame.velocity[a]=1;break;case 5:frame.velocity[a]=1;break;case 6:frame.control[a]=2;break;case 7:frame.control[a]=1;frame.velocity[a]=INT16_MIN;break;default:frame.aux_mask=4;break;}
  CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));CHECK(report.fault==P4_MASTER_FAULT_OUTPUT&&!report.motion_enabled&&!report.stage_valid&&report.actuators_off&&!nonzero_frames&&report.rejected_stage_sequence==frame.sequence);
  const P4MessageId expected=n<4?P4_MSG_MASTER_CONTROL_WORD_INVALID:n<6?P4_MSG_MASTER_DISABLED_VELOCITY:n==6?P4_MSG_MASTER_RESET_AUTH:n==7?P4_MSG_MASTER_VELOCITY_CAP:P4_MSG_MASTER_FRAME_INVALID;
  CHECK(report.stage_error.id==expected&&report.fault_reason.id==expected);
  const bool known_axis=n<6||n==7;
  CHECK(report.stage_error.fields==(P4_MSG_PARAM_SEQUENCE|(known_axis?P4_MSG_PARAM_AXIS:0)));
  CHECK(report.stage_error.sequence==frame.sequence&&report.fault_reason.fields==report.stage_error.fields&&report.fault_reason.sequence==frame.sequence);
  if(known_axis)CHECK(report.stage_error.axis==(int)a&&report.fault_reason.axis==(int)a);
 }
 start_motion();frame=hold_frame();frame.control[2]=1;frame.velocity[2]=9831;CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&report.actuators_off&&!nonzero_frames);
 start_motion();frame=hold_frame();CHECK(!p4_master_stage(&frame,(uint64_t)clock_us)&&report.stage_expirations==1);
 start_motion();frame=hold_frame();CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2001)&&report.stage_expirations==1);
 start_motion();frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));clock_us+=2000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&report.stage_expirations==1&&!nonzero_frames);
 start_motion();frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&report.fault==P4_MASTER_FAULT_OUTPUT&&!nonzero_frames);
 const uint64_t old=frame.sequence;start_motion();frame=hold_frame();frame.sequence=old;CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&!report.motion_enabled&&!nonzero_frames);
 start_motion();frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));CHECK(p4_master_motion_permission(false)&&!report.stage_valid&&!report.motion_enabled&&report.actuators_off);clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&!nonzero_frames);
 start_motion();frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].outputs+2,1,2);clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_OUTPUT&&report.output_invariant_failures==1&&report.actuators_off&&!nonzero_frames);
 start_motion();frame=hold_frame();frame.control[0]=2;frame.reset_authorized=true;CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));
 start_motion();frame=hold_frame();for(unsigned a=0;a<3;a++)frame.control[a]=2;frame.reset_authorized=true;frame.aux_mask=1;CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));
 start_motion();frame=hold_frame();for(unsigned a=0;a<3;a++)frame.control[a]=2;frame.reset_authorized=true;CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&reset_frames==1&&!report.actuators_off);p4_master_stop();CHECK(report.actuators_off&&!report.motion_enabled&&!report.stage_valid);
 start_motion();frame=hold_frame();const uint64_t expires=(uint64_t)clock_us+1000;CHECK(p4_master_stage(&frame,expires));clock_us+=900;CHECK(p4_master_motion_permission(true)&&report.stage_valid_until_us==expires);clock_us+=100;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&report.actuators_off&&!nonzero_frames);
 start_motion();frame=hold_frame();frame.control[0]=1;frame.velocity[0]=1000;CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));process_wkc=P4_MASTER_EXPECTED_WKC-1;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_WKC&&!report.motion_enabled&&!report.stage_valid&&report.actuators_off&&nonzero_frames==1);const unsigned failed_sends=sends;frame=hold_frame();CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));p4_master_cycle();CHECK(sends==failed_sends&&!report.motion_enabled&&report.actuators_off);
 start_motion();frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));p4_master_stop();CHECK(!report.motion_enabled&&!report.stage_valid&&report.actuators_off&&!nonzero_frames);
 start_motion();CHECK(report.controller_owned);CHECK(p4_master_motion_permission(false)&&report.controller_owned&&!report.motion_enabled);wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+2,1,2);clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&report.drives[0].counter_delta==1&&report.controller_owned&&report.actuators_off);p4_master_stop();CHECK(!report.controller_owned);writes=sends=maps=op_requests=0;start();CHECK(!report.controller_owned);wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+2,1,2);clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_COUNTER);
 /* Movement is admitted only to the controller-owned path, never commissioning. */
 start_motion();frame=hold_frame();frame.control[0]=1;frame.velocity[0]=1000;CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+2,1,2);clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&report.drives[0].counter_delta==1);
}
static void idle_stop_keeps_hold(void){
 start_motion();ec_slave[P4_MASTER_DI_SLAVE].inputs[0]=3;
 P4MasterOutputFrame frame=hold_frame();frame.aux_mask=3;
 CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));
 CHECK(!p4_master_stop_aux_in_hold()); /* HOLD has not been transmitted yet. */
 clock_us+=1000;p4_master_cycle();CHECK(report.outputs[0]==7&&report.digital_inputs==3);
 frame=hold_frame();frame.aux_mask=3;
 CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));
 report.drives[0].status_word|=1U<<4;
 CHECK(!p4_master_stop_aux_in_hold());
 report.drives[0].status_word&=(uint16_t)~(1U<<4);
 CHECK(p4_master_stop_aux_in_hold()&&report.stage_valid&&report.stage_sequence==frame.sequence);
 clock_us+=1000;p4_master_cycle();CHECK(report.outputs[0]==1&&report.motion_enabled&&!report.stage_valid&&!report.fault);
 for(unsigned axis=0;axis<P4_MASTER_DRIVES;axis++)CHECK(report.outputs[1+8*axis+4]==5);
 frame=hold_frame();frame.aux_mask=3;frame.control[0]=1;frame.velocity[0]=1000;
 CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000)&&!p4_master_stop_aux_in_hold());
}
static void explicit_recovery(void){
 reset();drive_error_on_map=true;CHECK(p4_master_start()==0&&report.state==P4_MASTER_OPERATIONAL&&!report.fault&&report.drives[0].error&&!reset_frames&&report.inputs_valid&&report.actuators_off&&!report.motion_enabled);
 reset();drive_error_on_map=true;CHECK(p4_master_start_recovery()==0);CHECK(report.state==P4_MASTER_OPERATIONAL&&!report.fault&&!report.recovery_active&&report.recovery_phase==P4_PHASE_COMPLETE&&report.actuators_off&&!report.motion_enabled&&!report.stage_valid);
 CHECK(reset_frames==20&&first_low_after_reset_us-first_reset_us==20000&&!report.drives[0].error&&report.drives[0].status_word&1U);
 const unsigned resets=reset_frames;CHECK(p4_master_start_recovery()<0&&reset_frames==resets);
 reset();drive_error_on_map=true;reset_clears=false;const int64_t began=clock_us;CHECK(p4_master_start_recovery()<0);CHECK(report.fault==P4_MASTER_FAULT_DRIVE&&report.recovery_phase==P4_PHASE_FAILED&&p4_message_present(report.recovery_error)&&report.actuators_off&&!report.motion_enabled&&reset_frames==20&&clock_us-began<600000);
 reset();drive_error_on_map=true;reset_ready=false;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_DRIVE&&report.actuators_off);
 reset();sync_error_on_map=true;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_DRIVE&&!reset_frames&&report.actuators_off);
 reset();drive_error_on_map=true;recovery_bad_wkc=true;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_WKC&&report.actuators_off&&!report.recovery_active&&reset_frames==1);
 reset();drive_error_on_map=true;recovery_moves=true;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_COUNTER&&report.actuators_off);
 reset();drive_error_on_map=true;extra_sleep_us=1000;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_DEADLINE&&!reset_frames&&report.actuators_off);
 reset();bad_identity=true;CHECK(p4_master_start_recovery()<0&&report.fault==P4_MASTER_FAULT_TOPOLOGY&&!writes&&!maps&&!sends&&!reset_frames);
 reset();discovered_count=5;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_TOPOLOGY&&!writes&&!maps&&!sends);
 reset();start();CHECK(report.digital_inputs==0xa5&&report.di_valid&&report.reference_inputs==0);process_wkc=P4_MASTER_EXPECTED_WKC-1;clock_us+=1000;p4_master_cycle();CHECK(!report.di_valid&&!report.inputs_valid&&report.actuators_off);
}
static void drive_error_keeps_inputs(void){
 start_motion();P4MasterOutputFrame frame=hold_frame();frame.aux_mask=3;CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));
 for(unsigned a=0;a<P4_MASTER_DRIVES;a++)wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+a].inputs+6,0x8009U|(a==2?0x800U:0),2);
 ec_slave[P4_MASTER_DI_SLAVE].inputs[0]=0x6d;clock_us+=1000;p4_master_cycle();
 CHECK(report.state==P4_MASTER_OPERATIONAL&&!report.fault&&report.inputs_valid&&report.di_valid&&report.digital_inputs==0x6d);
 CHECK(report.drives[0].error&&report.drives[1].error&&report.drives[2].error&&report.reference_inputs==4);
 CHECK(report.actuators_off&&!report.motion_enabled&&!report.stage_valid&&report.controller_owned&&!reset_frames);
 CHECK(report.outputs[0]==1&&!report.all_outputs_zero);
 const unsigned sent_nonzero=nonzero_frames;
 CHECK(!p4_master_motion_permission(true));frame=hold_frame();frame.aux_mask=1;
 CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&report.actuators_off&&!report.fault);
 frame=hold_frame();for(unsigned a=0;a<3;a++)frame.control[a]=2;frame.reset_authorized=true;
 CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000)&&!reset_frames); /* No reset on the normal stage path. */
 /* Even a misbehaving outer actor cannot reuse an old staged AUX/HOLD. */
 report.motion_enabled=report.stage_valid=true;staged=hold_frame();staged.aux_mask=3;report.stage_valid_until_us=(uint64_t)clock_us+2000;
 for(unsigned n=0;n<3;n++){ec_slave[P4_MASTER_DI_SLAVE].inputs[0]^=4;clock_us+=1000;p4_master_cycle();CHECK(report.inputs_valid&&report.di_valid&&!report.fault&&report.actuators_off);}
 CHECK(nonzero_frames==sent_nonzero&&!report.motion_enabled&&!report.stage_valid&&!reset_frames);
 reset();start();wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+6,0x8009,2);
 wr(ec_slave[P4_MASTER_LAST_DRIVE_SLAVE].inputs+2,1,2);clock_us+=1000;p4_master_cycle();
 CHECK(report.fault==P4_MASTER_FAULT_COUNTER&&report.fault_slave==P4_MASTER_LAST_DRIVE_SLAVE&&report.actuators_off);
}
static void inplace_fixture(void){
 start_motion();CHECK(p4_master_motion_permission(false));ec_slave[P4_MASTER_DI_SLAVE].inputs[0]=3;
 for(unsigned a=0;a<3;a++)wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+a].inputs+6,0x8009,2);
 clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&report.inputs_valid&&report.digital_inputs==3&&report.actuators_off);
}
static void inplace_recovery(void){
 inplace_fixture();const unsigned old_writes=writes,old_maps=maps,old_inits=inits,old_op=op_requests,old_closes=closes;
 const uint64_t attempts=report.commission_attempts,old_highwater=stage_highwater;const int64_t began=clock_us;
 int recovered=p4_master_recover_drives();if(recovered)fprintf(stderr,"in-place recovery: state=%d fault=%d reason=%u phase=%u recovery=%u di=%u inputs=%d age=%lld\n",report.state,report.fault,(unsigned)report.fault_reason.id,(unsigned)report.recovery_phase,(unsigned)report.recovery_error.id,report.digital_inputs,report.inputs_valid,(long long)(clock_us-report.sample_time_us));
 CHECK(recovered==0&&report.state==P4_MASTER_OPERATIONAL&&!report.fault&&!report.recovery_active);
 CHECK(report.recovery_phase==P4_PHASE_COMPLETE&&report.actuators_off&&!report.motion_enabled&&!report.stage_valid&&report.di_valid&&report.inputs_valid);
 CHECK(reset_frames==20&&first_reset_us-began>=10000&&first_low_after_reset_us-first_reset_us==20000);
 CHECK(!report.drives[0].error&&!report.drives[1].error&&!report.drives[2].error);
 CHECK(writes==old_writes&&maps==old_maps&&inits==old_inits&&op_requests==old_op&&closes==old_closes&&report.commission_attempts==attempts);
 CHECK(stage_highwater==old_highwater&&report.controller_owned);
 clock_us+=1000;p4_master_cycle();CHECK(!report.fault&&report.inputs_valid&&report.actuators_off); /* No period-gap fault on return. */
 CHECK(p4_master_motion_permission(true));P4MasterOutputFrame stale=hold_frame();stale.sequence=old_highwater;
 CHECK(!p4_master_stage(&stale,(uint64_t)clock_us+2000)&&report.fault==P4_MASTER_FAULT_OUTPUT&&report.actuators_off);
 for(unsigned bad=0;bad<13;bad++){
  inplace_fixture();
  if(bad==0)report.inputs_valid=false;if(bad==1)report.di_valid=false;if(bad==2)report.digital_inputs=1;
  if(bad==3)report.motion_enabled=true;if(bad==4)report.stage_valid=true;if(bad==5)report.recovery_active=true;
  if(bad==6)report.last_wkc=11;if(bad==7)report.aggregate_al_state=EC_STATE_SAFE_OP;if(bad==8)report.sample_time_us=(uint64_t)clock_us-2001;
  if(bad==9)ec_slave[P4_MASTER_DO_SLAVE].outputs[0]=3;if(bad==10)report.outputs[0]=3;
  if(bad==11)report.link_up=false;if(bad==12)report.state=P4_MASTER_STOPPED;
  P4MasterSnapshot before=report;unsigned before_sends=sends,before_resets=reset_frames;
  CHECK(p4_master_recover_drives()<0&&!memcmp(&before,&report,sizeof(report))&&sends==before_sends&&reset_frames==before_resets);
 }
 inplace_fixture();reset_clears=false;CHECK(p4_master_recover_drives()<0&&report.state==P4_MASTER_OPERATIONAL&&!report.fault&&report.inputs_valid&&report.di_valid);
 CHECK(report.recovery_phase==P4_PHASE_FAILED&&report.recovery_error.id==P4_MSG_MASTER_RECOVERY_NOT_READY&&report.actuators_off&&reset_frames==20&&!report.recovery_active);
 unsigned after=sends;clock_us+=1000;p4_master_cycle();CHECK(sends==after+1&&report.inputs_valid&&report.drives[0].error&&!report.fault&&report.actuators_off);
 for(unsigned phase=1;phase<=3;phase++){
  inplace_fixture();recovery_drop_phase=phase;CHECK(p4_master_recover_drives()<0&&report.state==P4_MASTER_OPERATIONAL&&!report.fault&&report.di_valid&&report.digital_inputs==0&&report.actuators_off);
  CHECK(!report.recovery_active&&report.recovery_error.id==P4_MSG_MASTER_RECOVERY_INTERLOCK&&reset_frames==(phase==1?0:phase==2?1:20));
 }
 inplace_fixture();recovery_bad_wkc=true;CHECK(p4_master_recover_drives()<0&&report.fault==P4_MASTER_FAULT_WKC&&report.actuators_off);
 inplace_fixture();recovery_moves=true;CHECK(p4_master_recover_drives()<0&&report.fault==P4_MASTER_FAULT_COUNTER&&report.actuators_off);
 inplace_fixture();recovery_sync=true;CHECK(p4_master_recover_drives()<0&&report.fault==P4_MASTER_FAULT_DRIVE&&report.actuators_off);
 inplace_fixture();extra_sleep_us=1000;CHECK(p4_master_recover_drives()<0&&report.fault==P4_MASTER_FAULT_DEADLINE&&report.actuators_off);
}
static void alive_mapping(void){
 start_motion();CHECK(report.outputs[0]==1&&report.actuators_off&&!report.all_outputs_zero);
 for(unsigned mask=0;mask<4;mask++){
  P4MasterOutputFrame frame={.sequence=++controller_sequence,.aux_mask=(uint8_t)mask};
  CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));clock_us+=1000;p4_master_cycle();
  CHECK(report.state==P4_MASTER_OPERATIONAL&&!report.fault&&report.outputs[0]==((mask<<1)|1));
  CHECK(!report.all_outputs_zero&&report.actuators_off==(mask==0));
 }
 CHECK(p4_master_motion_permission(false)&&report.outputs[0]==1&&report.actuators_off&&!report.all_outputs_zero);
 clock_us+=1000;p4_master_cycle();CHECK(report.outputs[0]==1&&report.inputs_valid);
 p4_master_stop();CHECK(report.outputs[0]==0&&report.all_outputs_zero&&report.actuators_off);
 reset();start();process_wkc=11;clock_us+=1000;p4_master_cycle();
 CHECK(report.fault==P4_MASTER_FAULT_WKC&&report.outputs[0]==0&&report.all_outputs_zero&&report.actuators_off);
 /* Invalid reserved DOs are not accepted as an Alive-only quiet image. */
 inplace_fixture();ec_slave[P4_MASTER_DO_SLAVE].outputs[0]=9;unsigned before=sends;
 CHECK(p4_master_recover_drives()<0&&sends==before&&!reset_frames);
}
static void cyclic_dispatch(void){
 reset();start();CHECK(template_prepares==1&&report.cyclic_templates_active&&!template_sends&&!template_receives&&!template_als);
 clock_us+=1000;p4_master_cycle();CHECK(template_sends==1&&template_receives==1&&template_als==1&&report.cyclic_templates_active);
 process_wkc=11;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_WKC&&!report.cyclic_templates_active);
 unsigned al_before=template_als;p4_master_cycle();CHECK(template_als==al_before);p4_master_stop();CHECK(!report.cyclic_templates_active&&!cyclic.prepared);
 reset();template_prepare_fails=true;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_MAPPING&&!op_requests&&!sends&&!report.cyclic_templates_active);
 reset();drive_error_on_map=true;CHECK(p4_master_start_recovery()==0&&report.cyclic_templates_active&&!template_sends&&!template_receives&&!template_als);
 clock_us+=1000;p4_master_cycle();CHECK(template_sends==1&&template_receives==1&&template_als==1);p4_master_stop();CHECK(!report.cyclic_templates_active);
 reset();start();transmit_us=701;clock_us+=1000;p4_master_cycle();
 CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&!report.cyclic_templates_active&&!cyclic.pending&&template_sends==1&&!template_receives&&report.actuators_off);
}
static void receive_phase_diagnostics(void){
 reset();start();CHECK(!report.receive_timing.valid);
 clock_us+=1000;p4_master_cycle();P4MasterReceiveTiming t=report.receive_timing;
 CHECK(t.valid&&t.cycle==report.cycles&&t.stage_mask==31&&t.al_wkc==6&&t.pre_fault_us==0);
 CHECK(t.lrw_send_us==25&&t.lrw_wait_us==100&&t.al_send_us==5&&t.al_wait_us==30);
 CHECK(t.lrw_send_max_us==25&&t.lrw_wait_max_us==100&&t.al_send_max_us==5&&t.al_wait_max_us==30);
 transmit_us=15;receive_us=90;al_transmit_us=7;al_receive_us=35;clock_us+=1000;p4_master_cycle();t=report.receive_timing;
 CHECK(t.stage_mask==31&&t.lrw_send_us==15&&t.lrw_wait_us==90&&t.al_send_us==7&&t.al_wait_us==35);
 CHECK(t.lrw_send_max_us==25&&t.lrw_wait_max_us==100&&t.al_send_max_us==7&&t.al_wait_max_us==35);
 /* Deadline beats AL-status classification, but the raw result survives both
  * that branch and the subsequent SAFEOP write/read and fault diagnostics. */
 for(unsigned timeout=0;timeout<2;timeout++){
  reset();start();al_receive_us=650;al_reply_wkc=timeout?EC_NOFRAME:6;clock_us+=1000;p4_master_cycle();t=report.receive_timing;
  CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&report.deadline_misses==1&&t.stage_mask==63);
  CHECK(t.lrw_wait_us==100&&t.al_wait_us==650&&t.al_wkc==(timeout?EC_NOFRAME:6));
  CHECK(t.pre_fault_us==780&&report.last_cycle_us==800&&report.first_fault_us==(uint64_t)(receive_trace_begin+780));
  clock_us+=1000;p4_master_cycle();p4_master_diagnose_fault();p4_master_stop();CHECK(!memcmp(&t,&report.receive_timing,sizeof(t)));
 }
 reset();start();transmit_us=701;clock_us+=1000;p4_master_cycle();t=report.receive_timing;
 CHECK(t.stage_mask==(P4_MASTER_TRACE_LRW_SEND|P4_MASTER_TRACE_PRE_FAULT)&&t.lrw_send_us==701&&t.pre_fault_us==701&&!t.lrw_wait_us&&!t.al_send_us&&!t.al_wait_us);
 reset();start();receive_us=701;clock_us+=1000;p4_master_cycle();t=report.receive_timing;
 CHECK(t.stage_mask==(P4_MASTER_TRACE_LRW_SEND|P4_MASTER_TRACE_LRW_WAIT|P4_MASTER_TRACE_AL_RESULT|P4_MASTER_TRACE_PRE_FAULT)&&t.al_wkc==EC_NOFRAME&&t.pre_fault_us==726);
 reset();start();al_receive_us=(uint64_t)UINT32_MAX+1;clock_us+=1000;p4_master_cycle();t=report.receive_timing;
 CHECK(t.al_wait_us==UINT32_MAX&&t.al_wait_max_us==UINT32_MAX&&t.pre_fault_us==UINT32_MAX&&report.deadline_misses==1);
}
static void numeric_diagnostics(void){
 /* First-cause identity and real object context survive cleanup, later fault
  * attempts and STOP. No guessed axis/sequence/measurement is attached. */
 reset();bad_sdo=true;CHECK(p4_master_start()<0);
 CHECK(report.fault_reason.id==P4_MSG_MASTER_COE_READBACK);
 CHECK(report.fault_reason.fields==(P4_MSG_PARAM_SLAVE|P4_MSG_PARAM_INDEX|P4_MSG_PARAM_SUBINDEX));
 CHECK(report.fault_reason.slave==P4_MASTER_FIRST_DRIVE_SLAVE&&report.fault_reason.index==0x8010&&report.fault_reason.subindex==3);
 P4Message first=report.fault_reason;CHECK(fail(P4_MASTER_FAULT_LINK,-1,0,0,P4_MSG_MASTER_LINK_LOST)<0);
 CHECK(!memcmp(&first,&report.fault_reason,sizeof(first)));p4_master_stop();CHECK(!memcmp(&first,&report.fault_reason,sizeof(first)));
 reset();start();CHECK(report.fault_reason.id==P4_MSG_NONE&&!report.fault_reason.fields&&report.stage_error.id==P4_MSG_NONE&&report.recovery_error.id==P4_MSG_NONE);
 process_wkc=8;clock_us+=1000;p4_master_cycle();CHECK(report.fault_reason.id==P4_MSG_MASTER_WKC&&!report.fault_reason.fields&&report.last_wkc==8);
 start_motion();CHECK(!p4_master_stage(NULL,(uint64_t)clock_us+2000));
 CHECK(report.stage_error.id==P4_MSG_MASTER_FRAME_INVALID&&!report.stage_error.fields&&report.fault_reason.id==P4_MSG_MASTER_FRAME_INVALID&&!report.fault_reason.fields);
 start_motion();P4MasterOutputFrame frame=hold_frame();CHECK(p4_master_stage(&frame,(uint64_t)clock_us+2000));
 CHECK(report.stage_error.id==P4_MSG_NONE&&!report.stage_error.fields);
 CHECK(!p4_master_stage(&frame,(uint64_t)clock_us+2000));
 CHECK(report.stage_error.id==P4_MSG_MASTER_STAGE_SEQUENCE&&report.stage_error.fields==P4_MSG_PARAM_SEQUENCE&&report.stage_error.sequence==frame.sequence);
 reset();drive_error_on_map=true;CHECK(p4_master_start_recovery()==0);
 CHECK(report.recovery_phase==P4_PHASE_COMPLETE&&report.recovery_error.id==P4_MSG_NONE&&!report.recovery_error.fields);
 reset();drive_error_on_map=true;reset_clears=false;CHECK(p4_master_start_recovery()<0);
 CHECK(report.recovery_phase==P4_PHASE_FAILED&&report.recovery_error.id==P4_MSG_MASTER_RECOVERY_NOT_READY);
 CHECK(report.fault_reason.id==P4_MSG_MASTER_RECOVERY_NOT_READY&&report.recovery_error.fields==P4_MSG_PARAM_INDEX&&report.recovery_error.index==0x6010);
 inplace_fixture();reset_clears=false;CHECK(p4_master_recover_drives()<0);
 CHECK(!report.fault&&report.fault_reason.id==P4_MSG_NONE&&report.recovery_phase==P4_PHASE_FAILED&&report.recovery_error.id==P4_MSG_MASTER_RECOVERY_NOT_READY&&!report.recovery_error.fields);
}
int main(void){
 configuration();fault_diagnostics();soft_motion_caps();output_stages();idle_stop_keeps_hold();explicit_recovery();drive_error_keeps_inputs();inplace_recovery();alive_mapping();cyclic_dispatch();receive_phase_diagnostics();numeric_diagnostics();reset();start();for(unsigned n=0;n<200;n++){clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&report.inputs_valid&&report.last_wkc==P4_MASTER_EXPECTED_WKC);}
 CHECK(!report.wc_incomplete_cycles&&!report.deadline_misses&&report.max_cycle_us<=700);
 wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+6,0x8805,2);clock_us+=1000;p4_master_cycle();CHECK(report.state==P4_MASTER_OPERATIONAL&&report.drives[0].warning&&report.reference_inputs==1);
 process_wkc=P4_MASTER_EXPECTED_WKC-1;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_WKC&&report.state==P4_MASTER_FAULT&&report.safeop_requested&&report.wc_incomplete_cycles==1);
 unsigned before=sends;process_wkc=P4_MASTER_EXPECTED_WKC;for(unsigned n=0;n<10;n++){clock_us+=1000;p4_master_cycle();}CHECK(sends==before&&op_requests==1&&report.safeop_confirmed&&!report.inputs_valid);CHECK(p4_master_start()<0);
 reset();bad_identity=true;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_TOPOLOGY&&!writes&&!maps&&!sends&&!op_requests);
 reset();bad_pdo=true;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_MAPPING&&!writes&&!maps&&!sends&&!op_requests);
 reset();bad_sdo=true;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_SDO&&!maps&&!sends&&!op_requests);
 reset();bad_map=true;CHECK(p4_master_start()<0&&report.fault==P4_MASTER_FAULT_MAPPING&&!sends&&!op_requests);
 reset();start();link_up=false;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_LINK&&!report.inputs_valid);
 reset();start();wr(ec_slave[P4_MASTER_LAST_DRIVE_SLAVE].inputs+6,0x8009,2);clock_us+=1000;p4_master_cycle();CHECK(!report.fault&&report.state==P4_MASTER_OPERATIONAL&&report.drives[2].error&&report.inputs_valid&&report.di_valid&&report.actuators_off);
 reset();start();wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE+1].inputs+2,1,2);clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_COUNTER&&report.fault_slave==P4_MASTER_FIRST_DRIVE_SLAVE+1);
 reset();start();ec_slave[P4_MASTER_DO_SLAVE].outputs[0]=3;before=sends;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_OUTPUT&&report.output_invariant_failures==1&&sends==before&&report.actuators_off);
 reset();start();receive_us=701;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&report.deadline_misses==1);
 reset();start();clock_us+=1000;p4_master_cycle();before=sends;clock_us+=2000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_DEADLINE&&sends==before);
 reset();start();al=EC_STATE_SAFE_OP;clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_STATE&&report.safeop_requested);
 reset();start();wr(ec_slave[P4_MASTER_FIRST_DRIVE_SLAVE].inputs+6,0x8011,2);clock_us+=1000;p4_master_cycle();CHECK(report.fault==P4_MASTER_FAULT_COUNTER); /* Moving bit, not a false drive-error-bit interpretation. */
 reset();CHECK(report.state==P4_MASTER_STOPPED&&!report.opened&&!report.inputs_valid);P4MasterSnapshot copy;p4_master_snapshot(&copy);CHECK(!memcmp(&copy,&report,sizeof(copy)));
 printf("P4 master mock: %u checks passed; no network/hardware used.\n",checks);return 0;
}
