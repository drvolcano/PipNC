#ifndef PIPNC_P4_SHADOW_H
#define PIPNC_P4_SHADOW_H
#include "p4_program.h"
/* Entirely synthetic plant/controller. NEVER pass its outputs to master_stage.
 * prepare/dispose run on CPU0 before/after exclusive RT ownership. begin/step,
 * abort/record_timing/snapshot run on CPU1; publish a copied snapshot to CPU0.
 */
enum {P4_SHADOW_IDLE,P4_SHADOW_HOME,P4_SHADOW_PROGRAM,P4_SHADOW_X,
      P4_SHADOW_Y,P4_SHADOW_Z,P4_SHADOW_COMPLETE,P4_SHADOW_FAILED};
typedef struct {
    bool prepared,active,passed,failed;
    uint32_t cycles,phase,lag_cycles,modes_seen,planes_seen,event_acks,window_handoffs;
    uint32_t last_step_us,max_step_us;
    /* Input construction, control step, plant update, command admission. */
    uint32_t phase_last_us[4],phase_max_us[4];
    P4Phase phase_name;P4Message error;
    unsigned reference_mask;uint16_t control[3];int16_t velocity[3];
    int64_t position_count[3];
    double max_following_mm;
} P4ShadowSnapshot;
typedef struct {
    P4Control control;P4ControlConfig config;P4Program program;
    P4ControlInput input;P4ControlOutput output;P4ControlRequest request;
    P4ShadowSnapshot status;
    uint64_t began_us,last_us;
    double physical_count[3],delay[4][3];
    unsigned pending_phase;bool command_pending;
} P4Shadow;
bool p4_shadow_prepare(P4Shadow *shadow,const P4ControlConfig *config,const P4MachineSettings *machine);
/* CPU0 only, with the runtime revision/source pin held. No RT status writes. */
int p4_shadow_produce_step(P4Shadow *shadow,unsigned budget);
void p4_shadow_cancel(P4Shadow *shadow);
bool p4_shadow_begin(P4Shadow *shadow,uint64_t now_us,unsigned lag_cycles);
/* Set once before RT ownership. NULL disables clock calls; timing never
 * changes simulated time/control decisions. Historical maxima survive abort. */
void p4_shadow_set_clock(int64_t (*clock_fn)(void));
/* Exactly one bounded synthetic cycle; no allocation, compiler, prepare loop,
 * file, JSON, hardware or PDO calls. Optional clock hook measures four phases.
 * False means failed/not active. */
bool p4_shadow_step(P4Shadow *shadow,uint64_t now_us);
void p4_shadow_abort(P4Shadow *shadow,P4Message reason);
void p4_shadow_record_timing(P4Shadow *shadow,uint32_t step_us);
void p4_shadow_snapshot(const P4Shadow *shadow,P4ShadowSnapshot *snapshot);
void p4_shadow_dispose(P4Shadow *shadow);
#endif
