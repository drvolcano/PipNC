#ifndef PIPNC_P4_MASTER_H
#define PIPNC_P4_MASTER_H

#include <stdbool.h>
#include <stdint.h>
#include "p4_settings.h"
#include "p4_messages.h"

#define P4_MASTER_SLAVES 6U
#define P4_MASTER_DRIVES 3U
#define P4_MASTER_DI_SLAVE 2U
#define P4_MASTER_DO_SLAVE 3U
#define P4_MASTER_FIRST_DRIVE_SLAVE 4U
#define P4_MASTER_LAST_DRIVE_SLAVE (P4_MASTER_FIRST_DRIVE_SLAVE + P4_MASTER_DRIVES - 1U)
#define P4_MASTER_OUTPUT_BYTES 25U
#define P4_MASTER_INPUT_BYTES 25U
#define P4_MASTER_PROCESS_BYTES 50U
#define P4_MASTER_EXPECTED_WKC 12
#define P4_MASTER_RECEIVE_BUDGET_US 700U
#define P4_MASTER_STAGE_LIFETIME_US 2000U
#define P4_MASTER_ALIVE_MASK 1U
#define P4_MASTER_AUX_SHIFT 1U
#define P4_MASTER_AUX_MASK 6U

typedef enum {
    P4_MASTER_STOPPED = 0,
    P4_MASTER_STARTING,
    P4_MASTER_PREOP,
    P4_MASTER_SAFEOP,
    P4_MASTER_OPERATIONAL,
    P4_MASTER_FAULT
} P4MasterState;

typedef enum {
    P4_MASTER_FAULT_NONE = 0,
    P4_MASTER_FAULT_LINK,
    P4_MASTER_FAULT_INIT,
    P4_MASTER_FAULT_TOPOLOGY,
    P4_MASTER_FAULT_SDO,
    P4_MASTER_FAULT_MAPPING,
    P4_MASTER_FAULT_WATCHDOG,
    P4_MASTER_FAULT_STATE,
    P4_MASTER_FAULT_SEND,
    P4_MASTER_FAULT_WKC,
    P4_MASTER_FAULT_DRIVE,
    P4_MASTER_FAULT_DEADLINE,
    P4_MASTER_FAULT_OUTPUT,
    P4_MASTER_FAULT_COUNTER
} P4MasterFault;

typedef struct {
    uint32_t vendor_id, product_code, revision;
    uint16_t configured_address, al_state, al_status;
    /* Post-fault diagnostic only; al_state/al_status above may be historical.
     * Even valid fault data is sampled AFTER our own SAFEOP request. */
    bool fault_state_valid;
    int32_t fault_read_wkc;
    uint16_t fault_al_state, fault_al_status;
} P4MasterSlave;

typedef struct {
    uint16_t encoder_status, counter_raw, latch_raw, status_word;
    int16_t counter_delta;
    int64_t counter_accumulated;
    bool reference_input, input2, warning, error, sync_error;
    uint8_t input_bytes[8];
} P4MasterDrive;

/* Private CPU1 controller output, never a web/API input structure. aux_mask
 * remains logical spindle/coolant bits 0/1; physical DO2/3 are shifted by one.
 * Encoder control/set-counter bytes have no representation and stay zero. */
typedef struct {
    uint64_t sequence;
    uint16_t control[P4_MASTER_DRIVES];
    int16_t velocity[P4_MASTER_DRIVES];
    uint8_t aux_mask;
    bool reset_authorized;
} P4MasterOutputFrame;

enum {
    P4_MASTER_TRACE_LRW_SEND=1U,P4_MASTER_TRACE_LRW_WAIT=2U,
    P4_MASTER_TRACE_AL_SEND=4U,P4_MASTER_TRACE_AL_WAIT=8U,
    P4_MASTER_TRACE_AL_RESULT=16U,P4_MASTER_TRACE_PRE_FAULT=32U
};
/* Last OP cycle only. Phase times include scheduling/driver wait, not merely
 * wire time. A mask bit makes zero a valid measurement. pre_fault_us is saved
 * before shutdown IO; last_cycle_us may additionally contain that cleanup.
 * Maxima cover measured OP phases since the current explicit commission. */
typedef struct {
    uint64_t cycle;
    bool valid;
    uint32_t stage_mask,lrw_send_us,lrw_wait_us,al_send_us,al_wait_us,pre_fault_us;
    uint32_t lrw_send_max_us,lrw_wait_max_us,al_send_max_us,al_wait_max_us;
    int32_t al_wkc;
} P4MasterReceiveTiming;

typedef struct {
    P4MasterState state;
    P4MasterFault fault;
    char state_name[16];
    P4Message fault_reason;
    bool opened, mapped, link_up, inputs_valid, all_outputs_zero;
    bool actuators_off; /* All 25 bytes except physical Alive DO1 are zero. */
    bool cyclic_templates_active;
    bool motion_configured, motion_enabled, controller_owned, stage_valid;
    uint64_t stage_sequence, stage_valid_until_us, last_output_sequence;
    uint64_t stage_rejections, stage_expirations, rejected_stage_sequence;
    int16_t raw_velocity_limit[P4_MASTER_DRIVES];
    P4Message stage_error;
    bool recovery_active;
    P4Phase recovery_phase;
    P4Message recovery_error;
    bool safeop_requested, safeop_confirmed, watchdog_verified;
    bool fault_details_collected;
    uint32_t fault_diagnostic_us;
    uint16_t discovered_slaves, aggregate_al_state;
    int32_t last_wkc, expected_wkc, mapped_bytes;
    uint32_t output_bytes, input_bytes, sdo_writes_ok, sdo_readbacks_ok;
    int32_t fault_slave;
    uint16_t fault_index;
    uint8_t fault_subindex, reference_inputs;
    uint8_t digital_inputs;
    bool di_valid;
    /* reference_inputs are raw Input1 levels, never a trusted HOME mask. */
    uint64_t commission_attempts, cycles, valid_cycles, wc_incomplete_cycles;
    uint64_t wc_incomplete_streak, max_wc_incomplete_streak, receive_timeout_cycles;
    uint64_t send_errors, drive_fault_cycles, link_loss_count, deadline_misses;
    uint64_t unexpected_counter_changes, output_invariant_failures;
    uint64_t first_fault_cycle, first_fault_us, sample_time_us;
    uint32_t last_roundtrip_us, max_roundtrip_us, last_cycle_us, max_cycle_us;
    uint32_t last_period_us, max_period_us, max_late_us;
    P4MasterReceiveTiming receive_timing;
    P4MasterSlave slaves[P4_MASTER_SLAVES];
    P4MasterDrive drives[P4_MASTER_DRIVES];
    uint8_t outputs[P4_MASTER_OUTPUT_BYTES], inputs[P4_MASTER_INPUT_BYTES];
} P4MasterSnapshot;

/* Single-owner API: except the pure prepare helper below, ALL calls run on
 * Root's CPU1 worker, never in HTTP,
 * Wi-Fi, ISR or timer callbacks. Publish a copied snapshot under Root's lock.
 * start is an explicit commissioning action, not a startup/autorecovery hook.
 * Following a latched fault, call stop then explicitly start to recommission.
 * Commissioning defaults to zero output. Nonzero PDOs require an explicit
 * CPU1-controller permission and one new validated stage per cycle. Neither
 * HTTP nor network callbacks may call the staging/permission functions.
 */
/* Configure only while STOPPED/unopened. Takes a verified private copy; an
 * invalid stopped-state request revokes any prior configuration. Ordinary STOP
 * keeps the last valid explicit configuration; no implicit defaults at START. */
bool p4_master_configure(const P4MachineSettings *settings);
/* CPU0-only pure preflight, no global master access. Full machine validation
 * includes derived NC calibration/fullscale; failure leaves *out unchanged.
 * The caller pins this immutable POD with the matching ControlConfig/revision.
 * Encoder scaling is NC geometry, not a changed drive startup SDO. */
typedef struct {
    uint16_t run_current_ma,hold_current_ma,supply_voltage_mv,full_steps_per_rev;
    uint8_t velocity_range;
    int16_t raw_velocity_limit[P4_MASTER_DRIVES];
} P4MasterMotionCaps;
bool p4_master_prepare_motion_caps(const P4MachineSettings *settings,P4MasterMotionCaps *out);
/* CPU1 owner only, at a quiet cycle boundary. Requires healthy fresh OP, DO0,
 * OFF/HOLD velocity0 in sent/mapped PDOs and any queued stage; alternatively
 * STOPPED/unopened with permission/stage off and all output bytes zero. The
 * closed case needs no stale PDO freshness and retains any historical fault.
 * Fixed drive
 * startup fields/range must match; NC scaling may change in the paired control
 * transaction. No SOEM/SDO/AL, stop/restart, permission/stage renewal or fault
 * mutation. All three caps are checked before atomic single-owner publication;
 * on false, master state/caps/stage are unchanged. */
bool p4_master_apply_motion_caps(const P4MasterMotionCaps *caps);
int p4_master_start(void);
/* Explicit, stopped/unopened recovery commission. Only reset control2 is
 * permitted: 10 ms low, 20 ms pulse, <=500 ms healthy settlement. Never enables
 * a stage; success leaves operational actuators off, Alive high, permission off. */
int p4_master_start_recovery(void);
/* CPU1 only, with the outer timer paused: one bounded ALL-error reset on an
 * already fresh OP bus, DI1/2 high, permission/stage off and actuators off.
 * The fixed physical Alive remains high throughout this in-place reset.
 * No SDO, commissioning, close, counter reset, reference or enable restoration.
 * Main authorizes one physical low->high episode; this is not an undervoltage
 * diagnosis. DI drop/drive-not-ready timeout leaves OP/zero with recovery_error;
 * transport, sync, counter and timing faults retain their fatal handling. */
int p4_master_recover_drives(void);
/* Grant only after commissioning and a fresh controller check. Repeated true
 * never renews a stage. false clears pending actuators, preserving OP Alive.
 * Once granted, controller_owned stays set until Master STOP/recommission:
 * the owner must keep checking EVERY fresh counter sample even with gate off.
 * A controller fault requires immediate timer/master shutdown. */
bool p4_master_motion_permission(bool enabled);
/* CPU1 only. Remove AUX from the next confirmed HOLD frame. */
bool p4_master_stop_aux_in_hold(void);
/* Every accepted sequence is strictly newer for this boot, including across
 * stop/start/permission changes. Consumed once before the next TX; expiry must
 * be >now and <=now+2000 us. Missing/expired/invalid stages fail closed while
 * permission is enabled. control0/5 require velocity0; reset2 requires its flag,
 * all stages disabled/velocity0/aux0. No frame can modify encoder outputs. */
bool p4_master_stage(const P4MasterOutputFrame *frame, uint64_t valid_until_us);
void p4_master_cycle(void);
void p4_master_stop(void);
void p4_master_snapshot(P4MasterSnapshot *out);
/* Owner only, AFTER stopping the cycle timer. Once per latched fault, reads
 * six AL status/code registers (one non-retrying read each, <=2 ms each).
 * No output, state-control/ACK/reset write, OP retry or fault clearing. */
void p4_master_diagnose_fault(void);

#endif
