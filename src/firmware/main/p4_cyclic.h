#ifndef PIPNC_P4_CYCLIC_H
#define PIPNC_P4_CYCLIC_H
/* Fixed single-datagram SOEM1.4 cyclic transport. One master-task owner.
 * Startup/CoE/state transitions keep the ordinary SOEM path. No allocation,
 * retries, pointer rebinding or packed-structure casts are used here.
 * Zero-initialize once. Never mix a pending fast send with a generic receive.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ethercat.h"

#define P4_CYCLIC_PROCESS_BYTES 50U
#define P4_CYCLIC_PDO_FRAME_BYTES 78U
#define P4_CYCLIC_AL_FRAME_BYTES 30U
typedef struct {
    ecx_contextt *context;
    uint8_t *process;
    uint8_t pdo_template[P4_CYCLIC_PDO_FRAME_BYTES];
    uint8_t al_template[P4_CYCLIC_AL_FRAME_BYTES];
    unsigned index;
    bool prepared,pending;
} P4Cyclic;
enum {P4_CYCLIC_AL_SEND=1U,P4_CYCLIC_AL_WAIT=2U};
typedef struct {uint32_t stage_mask,send_us,wait_us;} P4CyclicAlTiming;

/* Only after the caller has verified the complete fixed six-slave topology.
 * Requires exact contiguous25Out/25In, one50Bsegment, noDC/noLRWblocking and
 * an empty SOEM segmentation stack. Does not send or touch pool slots. */
bool p4_cyclic_prepare(P4Cyclic *cyclic,ecx_contextt *context,void *map,size_t bytes);
/* Uses getindex/outframe, hence the existing per-transmission NIC cookie.
 * send returns actual transport result; receive always releases its own index
 * (also timeout/error). All50bytes, including returned outputs, match SOEM's
 * ordinary LRW copy semantics. The caller still requires exactWKC12. */
int p4_cyclic_send(P4Cyclic *cyclic);
int p4_cyclic_receive(P4Cyclic *cyclic,int timeout_us);
/* One BRD of ALSTAT(2bytes), with the SAME absolute cycle deadline as LRW.
 * No retransmission. State is reset0 and copied only for positiveWKC; caller
 * still requires six responders and exactOP. BRD's returnedADP may change. */
int p4_cyclic_al(P4Cyclic *cyclic,int64_t deadline_us,uint8_t state[2]);
/* Optional phase clock readings around the same send/wait calls. No changed
 * retries, timeout arithmetic, deadline or datagram contents. */
int p4_cyclic_al_timed(P4Cyclic *cyclic,int64_t deadline_us,uint8_t state[2],P4CyclicAlTiming *timing);
/* Release only this helper's outstanding index, preserving port.failed and
 * the NIC's boot-lifetime cookie counter. Call BEFORE generic fault/STOP IO. */
void p4_cyclic_cancel(P4Cyclic *cyclic);
void p4_cyclic_reset(P4Cyclic *cyclic);
#endif
