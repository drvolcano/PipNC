#ifndef PIPNC_P4_CONTROL_H
#define PIPNC_P4_CONTROL_H
/* Single CPU1 owner. No SDK, I/O, allocation, clocks or implicit configuration.
 * Canonical feedback/origins/absolute goals are integer encoder counts. The
 * original portable controllers still calculate in double mm at the boundary;
 * this is deliberately NOT a claim of an entirely fixed-point controller.
 * Zero-initialize the context once, then init with a nonzero boot epoch.
 */
#include "../../backend/ethercat/homing.h"
#include "../../backend/ethercat/trajectory.h"
#include "../../backend/ethercat/program_events.h"
#include "p4_stream.h"
#include "p4_messages.h"

#define P4_CONTROL_LEASE_US UINT64_C(250000)
#define P4_CONTROL_FRAME_US UINT64_C(2000)
#define P4_WHEEL_COAST_US UINT64_C(1500000)
#define P4_WHEEL_P_MAX 30.
#define P4_WHEEL_V_MAX 2.
#define P4_WHEEL_D_MAX 2.
#define P4_WHEEL_FILTER_MAX_MS 50.
enum { P4_CONTROL_STOP, P4_CONTROL_VELOCITY, P4_CONTROL_ABSOLUTE,
       P4_CONTROL_HOME, P4_CONTROL_HOLD, P4_CONTROL_RECOVER, P4_CONTROL_AUX,
       P4_CONTROL_PROGRAM, P4_CONTROL_EVENT_ACK, P4_CONTROL_JOG };
enum { P4_WHEEL_NONE, P4_WHEEL_TRACK, P4_WHEEL_COAST, P4_WHEEL_BRAKE };
enum { P4_RECOVERY_IDLE, P4_RECOVERY_PREPARE, P4_RECOVERY_PULSE,
       P4_RECOVERY_SETTLE, P4_RECOVERY_COMPLETE, P4_RECOVERY_FAILED,
       P4_RECOVERY_ABORTED };
typedef struct P4ControlConfig {
    uint32_t counts_per_mm[3];
    int64_t min_count[3],max_count[3],home_count[3];
    double velocity_full_scale_mm_s[3],acceleration_cap[3],deceleration_cap[3];
    MotionConfig motion[3]; HomingConfig home[3];
    TrajectoryConfig trajectory; /* Separate, previously validated PATH gains. */
    WorkLimits work; bool work_enabled;
} P4ControlConfig;
typedef struct {
    uint64_t sample_us;
    bool fresh,operational;
    uint16_t counter[3],encoder_status[3],status[3],actual_control[3];
    int16_t actual_velocity[3];
    uint8_t actual_aux_mask;
} P4ControlInput;
typedef struct {
    uint64_t sequence,valid_until_us;
    uint16_t control[3]; int16_t velocity[3];
    uint8_t aux_mask; bool reset_authorized;
} P4ControlOutput;
typedef struct {
    uint64_t epoch,sequence,id,deadline_us;
    int mode,axis;
    int64_t target_count; /* Absolute MACHINE count target, never a displacement. */
    double velocity_mm_s,speed_mm_s,acceleration,deceleration;
    double jog_velocity_mm_s[3]; /* Velocity vector, one target per axis. */
    bool jog_touch; /* TOUCH uses the configured per-axis ramp caps. */
    uint8_t aux_mask;
    bool pause;
    unsigned event_index; uint64_t event_nonce;
    unsigned wheel_action;
    uint64_t wheel_grip,wheel_update,wheel_input_until_us;
    double wheel_displacement_mm,wheel_p,wheel_v,wheel_d,wheel_filter_ms;
} P4ControlRequest;
static inline bool p4_wheel_armed(const P4ControlRequest *r){
    return r->wheel_action==P4_WHEEL_TRACK||r->wheel_action==P4_WHEEL_COAST;
}
typedef struct {
    unsigned action;
    uint64_t grip,update,input_until_us,coast_started_us;
    double target_mm,displacement_mm,feedforward_mm_s,coast_initial_mm_s,velocity_gain,filter_ms;
} P4Wheel;
typedef struct {uint64_t revision;int64_t min_count[3],max_count[3];bool z_guard;} P4ControlLimits;
typedef struct {
    uint64_t epoch,request_sequence,command_id,sample_us,deadline_us;
    int mode,axis,fault_axis,recovery_phase;
    bool configured,fault,finished,stop_confirmed,recovery_active,program_attached;
    P4Message error,homing_error,recovery_error; P4Phase homing_phase,status_step;
    unsigned reference_mask,enable_mask,reference_inputs;
    uint8_t jog_mask; /* Jog axes still driven, including axes braking to HOLD. */
    uint8_t jog_touch_hold_pending; /* Settled TOUCH axes awaiting the next HOLD PDO. */
    bool jog_touch;
    int64_t raw_count[3],origin_count[3],position_count[3],target_count[3];
    double planned_velocity[3],output_velocity[3],following_error_mm[3];
    bool wheel_coasting;
    double wheel_target_mm,wheel_feedforward_mm_s,wheel_coast_initial_mm_s,wheel_coast_remaining_s;
    P4ControlOutput output;
    uint64_t program_id; bool program_active,program_paused,program_finished;
    unsigned program_boundary,event_index; uint64_t event_nonce;
    unsigned program_source_line,program_source_index,program_piece_index;
    double program_elapsed_seconds,program_total_seconds,program_progress_mm,program_piece_progress_mm;
    double program_progress_fraction; /* Nominal motion + dwell; independent of the playback-rate estimate. */
    bool program_streaming,program_total_known;
    double program_buffered_seconds;
    uint64_t program_window_generation,program_published_generation,program_acknowledged_generation;
    P4Message program_error;P4Phase program_phase;
    uint64_t limits_revision,override_revision,override_applied_revision;
    double override_requested_percent,override_percent;
    bool override_preparing,can_override;
    bool work_enabled;P4ControlLimits work_limits;
} P4ControlSnapshot;
typedef struct {
    P4ControlConfig config;
    MotionAxis motion[3]; HomingCycle home;
    P4Stream *stream; P4StreamSnapshot stream_state; ProgramEventsState *events;
    P4ControlRequest request; P4ControlInput input; P4ControlOutput output;
    P4Wheel wheel;
    uint64_t epoch,sequence,command_id,deadline_us,sample_us,output_sequence;
    int mode,axis,fault_axis,recovery_phase;
    P4Message error,recovery_error,homing_error;
    bool configured,fault,finished,have_sample,stop_seen,stop_confirmed;
    bool recovery_active,program_pause;
    P4Phase manual_step;
    unsigned enable_mask,reference_inputs,previous_references;
    uint8_t jog_mask,jog_touch_hold_pending;
    uint64_t ready_since[3],recovery_since,recovery_id;
    bool ready_active[3],was_ready[3],counter_valid[3],hold_valid[3];
    uint16_t previous_raw[3]; int64_t raw_count[3],origin_count[3],hold_anchor[3];
    double phase_debt[3]; unsigned recovery_cycles,recovery_healthy;
    int64_t absolute_target;
    int64_t work_min_count[3],work_max_count[3];
    uint64_t limits_revision;
} P4Control;

bool p4_control_config_valid(const P4ControlConfig *config);
bool p4_control_init(P4Control *control,uint64_t epoch,const P4ControlConfig *config);
/* CPU1-only quiet NC update. Same-frame changes may keep REF/HOLD. A new
 * coordinate frame requires a new epoch and leaves REF/enable/outputs OFF.
 * Counter and command/output high-water marks are never reset. The caller
 * confirms a new limits revision before admitting any subsequent motion. */
int p4_control_reconfigure(P4Control *control,uint64_t expected_epoch,uint64_t next_epoch,
    const P4ControlConfig *config,bool preserve_reference);
/* Commands use a fresh input's monotonic sample time; renew before 250ms.
 * sequence strictly increases; same id renews only the same operation/goal.
 * STOP keeps ID high-water marks and software faults; successful explicit
 * RECOVER alone clears a latch. No request ever automatically resumes a job.
 */
int p4_control_request(P4Control *control,const P4ControlRequest *request);
int p4_control_step(P4Control *control,const P4ControlInput *input,P4ControlOutput *output);
void p4_control_abort(P4Control *control,P4Message reason);
void p4_control_snapshot(const P4Control *control,P4ControlSnapshot *snapshot);
/* CPU0 finishes analytic preflight and the initial stoppable window first.
 * Its sole producer then replenishes immutable windows through the stream's
 * publication/ACK protocol. CPU1 alone owns execution and its snapshot.
 * Source/event specs stay immutable; no planning occurs in this 1ms hook.
 * Source/config/epoch/limits/start binding remains mandatory at admission.
 */
int p4_control_attach_program(P4Control *control,P4Stream *stream,ProgramEventsState *events);
/* CPU1 terminal handoff only: actual HOLD/DO0 and no active or pending job.
 * Leaves REF/origins/lease/ID/output untouched. CPU0 may free only after this
 * detach, cancellation acknowledgement and the outer producer pin's release. */
bool p4_control_detach_program(P4Control *control);
int p4_control_set_limits(P4Control *control,uint64_t epoch,const P4ControlLimits *limits);
bool p4_control_override_ready(const P4Control *control);
/* CPU1 binds the requested playback rate to the current job. The stream
 * applies it in the cyclic executor and publishes its applied revision. */
int p4_control_override_begin(P4Control *control,uint64_t epoch,uint64_t id,uint64_t revision,double percent);
#endif
