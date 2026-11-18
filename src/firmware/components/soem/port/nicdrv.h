#pragma once
/* One owner, one physical port. Redundant Ethernet is deliberately unsupported. */
typedef struct { int unused; } ecx_redportt;
typedef struct {
    ec_bufT rxbuf[EC_MAXBUF];
    int rxbufstat[EC_MAXBUF],rxsa[EC_MAXBUF];
    ec_bufT txbuf[EC_MAXBUF];
    int txbuflength[EC_MAXBUF];
    ec_bufT txbuf2;
    int txbuflength2,lastidx,redstate,failed;
    ecx_redportt *redport;
} ecx_portt;
extern const uint16 priMAC[3],secMAC[3];
#ifdef EC_VER1
extern ecx_portt ecx_port;
extern ecx_redportt ecx_redport;
#endif
void ec_setupheader(void *p);
int ecx_setupnic(ecx_portt*,const char*,int);
int ecx_closenic(ecx_portt*);
void ecx_setbufstat(ecx_portt*,int,int);
int ecx_getindex(ecx_portt*);
int ecx_outframe(ecx_portt*,int,int);
int ecx_outframe_red(ecx_portt*,int);
int ecx_inframe(ecx_portt*,int,int);
int ecx_waitinframe(ecx_portt*,int,int);
int ecx_srconfirm(ecx_portt*,int,int);
