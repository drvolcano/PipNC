/* Independent master. Commissioning keeps actuators off and service Alive on.
 * Only a CPU1 controller may supply short-lived PDO stages after qualification.
 * All SOEM and snapshot calls belong to one worker (see p4_master.h).
 */
#include "p4_master.h"
#include "p4_ethernet.h"
#include "p4_cyclic.h"
#include "ethercat.h"
#include "esp_timer.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define P4_PERIOD_US 1000U
#define P4_MISSED_PERIOD_US 2000U
#define P4_SDO_TIMEOUT_US 50000
#define P4_CONFIG_TIMEOUT_US 20000
#define P4_TRANSITION_TIMEOUT_US 500000U
#define P4_SAFEOP_REQUEST_US 100
#define P4_FAULT_DIAGNOSTIC_TIMEOUT_US 2000
#define P4_IO_CAPACITY 4096U
#define P4_WATCHDOG_DIVIDER 2498U
#define P4_WATCHDOG_TIME 1000U
#define P4_ESC_WATCHDOG_DIVIDER 0x0400U
#define P4_ESC_WATCHDOG_PROCESS 0x0420U
#define P4_SM_WATCHDOG_ENABLE 0x40U
#define P4_DRIVE_VELOCITY_RANGE 1U

static P4MasterSnapshot report = {
    .state = P4_MASTER_STOPPED, .state_name = "stopped", .fault_slave = -1,
    .expected_wkc = P4_MASTER_EXPECTED_WKC, .all_outputs_zero = true, .actuators_off = true
};
static P4MachineSettings startup_settings;
static bool startup_configured;
static bool output_configured;
static int16_t configured_velocity_limit[P4_MASTER_DRIVES];
static P4MasterOutputFrame staged;
static uint64_t stage_highwater;
enum { RECOVERY_NONE, RECOVERY_LOW, RECOVERY_HIGH, RECOVERY_LOW_SETTLE };
static unsigned recovery_phase;
static uint8_t io_map[P4_IO_CAPACITY];
static P4Cyclic cyclic;
static bool raw_counter_valid[P4_MASTER_DRIVES];
static int64_t previous_cycle_us;
static bool receive_trace_active;
static int64_t receive_trace_begin;
static const uint32_t products[P4_MASTER_SLAVES] = {
    0x044c2c52U, 0x03fa3052U, 0x07d83052U, 0x1b813052U, 0x1b813052U, 0x1b813052U
};

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void put16(uint8_t p[2], uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}
static uint32_t duration_us(int64_t difference) {
    return difference < 0 ? UINT32_MAX : difference > UINT32_MAX ? UINT32_MAX : (uint32_t)difference;
}
static void receive_phase(uint32_t stage,uint32_t *last,uint32_t *maximum,int64_t began){
    if(!receive_trace_active)return;
    *last=duration_us(esp_timer_get_time()-began);
    if(*last>*maximum)*maximum=*last;
    report.receive_timing.stage_mask|=stage;
}
static void receive_trace_start(int64_t began){
    P4MasterReceiveTiming *t=&report.receive_timing;
    t->valid=true;t->cycle=report.cycles;t->stage_mask=0;
    t->lrw_send_us=t->lrw_wait_us=t->al_send_us=t->al_wait_us=t->pre_fault_us=0;
    t->al_wkc=EC_NOFRAME;receive_trace_begin=began;receive_trace_active=true;
}
static void state_set(P4MasterState state) {
    static const char *const names[] = {"stopped", "starting", "preop", "safeop", "operational", "fault"};
    report.state = state;
    snprintf(report.state_name, sizeof(report.state_name), "%s", names[state]);
}
static bool span_valid(const uint8_t *pointer, size_t size) {
    const uintptr_t base = (uintptr_t)io_map, address = (uintptr_t)pointer;
    return pointer && address >= base && size <= P4_MASTER_PROCESS_BYTES &&
           address - base <= P4_MASTER_PROCESS_BYTES - size;
}
/* Mapping is checked before these pointers can be used. This does not zero
 * the input bytes or perform any counter/drive reset. */
static void zero_outputs(void) {
    if (report.mapped) {
        memset(ec_slave[P4_MASTER_DO_SLAVE].outputs, 0, 1);
        for (unsigned slave = P4_MASTER_FIRST_DRIVE_SLAVE; slave <= P4_MASTER_LAST_DRIVE_SLAVE; slave++) memset(ec_slave[slave].outputs, 0, 8);
    }
    memset(report.outputs, 0, sizeof(report.outputs));
    report.all_outputs_zero = true;
    report.actuators_off = true;
}
/* The fixed bus-service Alive is independent of NC permission/CORE state.
 * Only verified mapped SAFEOP/OP service may prepare it; fault/close uses
 * zero_outputs() directly and therefore drops the physical watchdog signal. */
static void zero_actuators(void) {
    zero_outputs();
    if(report.mapped&&!report.fault&&(report.state==P4_MASTER_SAFEOP||report.state==P4_MASTER_OPERATIONAL)) {
        ec_slave[P4_MASTER_DO_SLAVE].outputs[0]=P4_MASTER_ALIVE_MASK;
        report.outputs[0]=P4_MASTER_ALIVE_MASK;report.all_outputs_zero=false;
    }
}
static void revoke_motion(void) {
    memset(&staged, 0, sizeof(staged));
    report.motion_enabled = report.stage_valid = false;
    report.stage_valid_until_us = 0;
}
static bool drives_have_error(void) {
    for (unsigned i = 0; i < P4_MASTER_DRIVES; i++) if (report.drives[i].error) return true;
    return false;
}
static void capture_outputs(void) {
    if (report.mapped) memcpy(report.outputs, ec_slave[0].outputs, sizeof(report.outputs));
    report.all_outputs_zero = true;
    report.actuators_off = true;
    for (unsigned i = 0; i < sizeof(report.outputs); i++) {
        if (report.outputs[i]) report.all_outputs_zero = false;
        if (report.outputs[i] & (i==0?(uint8_t)~P4_MASTER_ALIVE_MASK:UINT8_MAX)) report.actuators_off=false;
    }
}
static bool outputs_actuators_off(void) {
    if (!report.mapped) return true;
    for (unsigned i = 0; i < P4_MASTER_OUTPUT_BYTES; i++) {
        if (ec_slave[0].outputs[i] & (i==0?(uint8_t)~P4_MASTER_ALIVE_MASK:UINT8_MAX)) return false;
    }
    return true;
}
static void copy_identity(void) {
    for (unsigned i = 0; i < P4_MASTER_SLAVES; i++) {
        const ec_slavet *slave = &ec_slave[i + 1];
        report.slaves[i] = (P4MasterSlave){
            .vendor_id = slave->eep_man, .product_code = slave->eep_id,
            .revision = slave->eep_rev, .configured_address = slave->configadr,
            .al_state = slave->state, .al_status = slave->ALstatuscode
        };
    }
}
static void request_safeop(void) {
    if (!report.opened || !report.mapped) return;
    uint8_t data[2];
    put16(data, EC_STATE_SAFE_OP);
    report.safeop_requested = ec_BWR(0, ECT_REG_ALCTL, sizeof(data), data, P4_SAFEOP_REQUEST_US) == (int)P4_MASTER_SLAVES;
    report.safeop_confirmed = false;
}
static int fail_message(P4MasterFault fault, int slave, uint16_t index, uint8_t subindex, P4Message message) {
    if(slave>=1&&slave<=(int)P4_MASTER_SLAVES){message.slave=slave;message.fields|=P4_MSG_PARAM_SLAVE;}
    if(index){message.index=index;message.fields|=P4_MSG_PARAM_INDEX;
        if(fault==P4_MASTER_FAULT_SDO||subindex){message.subindex=subindex;message.fields|=P4_MSG_PARAM_SUBINDEX;}}

    if(receive_trace_active){
        report.receive_timing.pre_fault_us=duration_us(esp_timer_get_time()-receive_trace_begin);
        report.receive_timing.stage_mask|=P4_MASTER_TRACE_PRE_FAULT;
        receive_trace_active=false;
    }
    p4_cyclic_cancel(&cyclic);report.cyclic_templates_active=false;
    if (report.fault == P4_MASTER_FAULT_NONE) {
        report.fault = fault;
        report.fault_slave = slave;
        report.fault_index = index;
        report.fault_subindex = subindex;
        report.first_fault_cycle = report.cycles;
        report.first_fault_us = (uint64_t)esp_timer_get_time();
        report.fault_reason=message;
    }
    const bool was_enabled = report.motion_enabled, was_recovering = report.recovery_active;
    if (report.recovery_active) {
        report.recovery_active = false;
        report.recovery_phase=P4_PHASE_FAILED;
        report.recovery_error=message;
    }
    recovery_phase = RECOVERY_NONE;
    revoke_motion();
    report.inputs_valid = false; report.di_valid = false;
    zero_outputs();
    state_set(P4_MASTER_FAULT);
    /* Best effort zero image before SAFEOP after an active controller fault.
     * No retry; ESC watchdog/SAFEOP remain independent shutdown paths. */
    if ((was_enabled || was_recovering) && report.opened && report.mapped && ec_send_processdata() > 0)
        (void)ec_receive_processdata(P4_SAFEOP_REQUEST_US);
    request_safeop();
    return -1;
}
static int fail(P4MasterFault fault,int slave,uint16_t index,uint8_t subindex,P4MessageId reason) {
    return fail_message(fault,slave,index,subindex,p4_message(reason));
}
static bool sdo_read(unsigned slave, uint16_t index, uint8_t subindex, void *out, unsigned size) {
    int received = (int)size;
    if (ec_SDOread((uint16)slave, index, subindex, FALSE, &received, out, P4_SDO_TIMEOUT_US) <= 0 ||
        received != (int)size) {
        fail(P4_MASTER_FAULT_SDO, (int)slave, index, subindex, P4_MSG_MASTER_COE_READ);
        return false;
    }
    report.sdo_readbacks_ok++;
    return true;
}
static bool sdo_write_verify(unsigned slave, uint16_t index, uint8_t subindex, const void *data, unsigned size) {
    uint8_t received[4] = {0};
    if (size > sizeof(received)) return false;
    if (ec_SDOwrite((uint16)slave, index, subindex, FALSE, (int)size, (void *)data, P4_SDO_TIMEOUT_US) <= 0) {
        fail(P4_MASTER_FAULT_SDO, (int)slave, index, subindex, P4_MSG_MASTER_COE_WRITE);
        return false;
    }
    report.sdo_writes_ok++;
    if (!sdo_read(slave, index, subindex, received, size)) return false;
    if (memcmp(data, received, size)) {
        fail(P4_MASTER_FAULT_SDO, (int)slave, index, subindex, P4_MSG_MASTER_COE_READBACK);
        return false;
    }
    return true;
}
static bool write8(unsigned slave, uint16_t index, uint8_t subindex, uint8_t value) {
    return sdo_write_verify(slave, index, subindex, &value, sizeof(value));
}
static bool write16(unsigned slave, uint16_t index, uint8_t subindex, uint16_t value) {
    uint8_t data[2]; put16(data, value);
    return sdo_write_verify(slave, index, subindex, data, sizeof(data));
}
static bool assignment(unsigned slave, uint16_t index, const uint16_t *pdos, unsigned count) {
    uint8_t actual_count = 0, data[2];
    if (!sdo_read(slave, index, 0, &actual_count, 1)) return false;
    bool same = actual_count == count;
    for (unsigned i = 0; same && i < count; i++) {
        if (!sdo_read(slave, index, (uint8_t)(i + 1), data, 2)) return false;
        same = get16(data) == pdos[i];
    }
    if (!same) {
        if (!write8(slave, index, 0, 0)) return false;
        for (unsigned i = 0; i < count; i++) {
            if (!write16(slave, index, (uint8_t)(i + 1), pdos[i])) return false;
        }
        if (!write8(slave, index, 0, (uint8_t)count)) return false;
    }
    /* Recheck the whole assignment even if it was already the desired value. */
    if (!sdo_read(slave, index, 0, &actual_count, 1) || actual_count != count) goto mismatch;
    for (unsigned i = 0; i < count; i++) {
        if (!sdo_read(slave, index, (uint8_t)(i + 1), data, 2)) return false;
        if (get16(data) != pdos[i]) goto mismatch;
    }
    return true;
mismatch:
    fail(P4_MASTER_FAULT_MAPPING, (int)slave, index, 0, P4_MSG_MASTER_PDO_ASSIGNMENT);
    return false;
}

typedef struct { uint16_t index, offset; uint8_t subindex, bits; } PdoField;
#define FIELD(index, sub, bits, offset) {index, offset, sub, bits}
static const PdoField enc_out[] = {
    FIELD(0x7000,1,1,0), FIELD(0x7000,2,1,1), FIELD(0x7000,3,1,2), FIELD(0x7000,4,1,3),
    FIELD(0x7000,0x11,16,16)
};
static const PdoField stm_out[] = {FIELD(0x7010,1,1,0), FIELD(0x7010,2,1,1), FIELD(0x7010,3,1,2)};
static const PdoField vel_out[] = {FIELD(0x7010,0x21,16,0)};
static const PdoField enc_in[] = {
    FIELD(0x6000,1,1,0), FIELD(0x6000,2,1,1), FIELD(0x6000,3,1,2), FIELD(0x6000,4,1,3),
    FIELD(0x6000,5,1,4), FIELD(0x6000,8,1,7), FIELD(0x6000,9,1,8), FIELD(0x6000,10,1,9),
    FIELD(0x6000,11,1,10), FIELD(0x6000,13,1,12), FIELD(0x1c32,0x20,1,13), FIELD(0x1800,9,1,15),
    FIELD(0x6000,0x11,16,16), FIELD(0x6000,0x12,16,32)
};
static const PdoField stm_in[] = {
    FIELD(0x6010,1,1,0), FIELD(0x6010,2,1,1), FIELD(0x6010,3,1,2), FIELD(0x6010,4,1,3),
    FIELD(0x6010,5,1,4), FIELD(0x6010,6,1,5), FIELD(0x6010,7,1,6),
    FIELD(0x6010,12,1,11), FIELD(0x6010,13,1,12), FIELD(0x1c32,0x20,1,13), FIELD(0x1803,9,1,15)
};
#undef FIELD
/* Fixed PDO fields and offsets are verified before mapping. Only the way an
 * ESI splits reserved padding bits may differ. We never rewrite fixed PDOs. */
static bool verify_pdo(unsigned slave, uint16_t pdo, const PdoField *fields, unsigned count, unsigned bits) {
    uint8_t entries = 0, data[4];
    uint32_t seen = 0;
    unsigned offset = 0;
    if (count > 31 || !sdo_read(slave, pdo, 0, &entries, 1)) return false;
    if (!entries || entries > 32) goto mismatch;
    for (unsigned i = 0; i < entries; i++) {
        if (!sdo_read(slave, pdo, (uint8_t)(i + 1), data, 4)) return false;
        const uint32_t entry = get32(data);
        const uint16_t index = (uint16_t)(entry >> 16);
        const uint8_t subindex = (uint8_t)(entry >> 8), width = (uint8_t)entry;
        if (!width || offset + width > bits) goto mismatch;
        bool matched = false;
        for (unsigned f = 0; f < count; f++) {
            const PdoField *field = &fields[f];
            if (!index) {
                if (subindex || (offset < field->offset + field->bits && offset + width > field->offset)) goto mismatch;
            } else if (index == field->index && subindex == field->subindex && width == field->bits && offset == field->offset) {
                if (seen & (UINT32_C(1) << f)) goto mismatch;
                seen |= UINT32_C(1) << f;
                matched = true;
            }
        }
        if (index && !matched) goto mismatch;
        offset += width;
    }
    if (offset != bits || seen != ((UINT32_C(1) << count) - 1)) goto mismatch;
    return true;
mismatch:
    fail(P4_MASTER_FAULT_MAPPING, (int)slave, pdo, 0, P4_MSG_MASTER_PDO_LAYOUT);
    return false;
}
static bool configure_drive(unsigned slave) {
    static const uint16_t rx[] = {0x1600,0x1602,0x1604}, tx[] = {0x1a00,0x1a03};
    if (!assignment(slave, 0x1c12, rx, 3) || !assignment(slave, 0x1c13, tx, 2)) return false;
#define VERIFY(pdo, fields, bits) if (!verify_pdo(slave, pdo, fields, sizeof(fields)/sizeof(*fields), bits)) return false
    VERIFY(0x1600, enc_out, 32); VERIFY(0x1602, stm_out, 16); VERIFY(0x1604, vel_out, 16);
    VERIFY(0x1a00, enc_in, 48); VERIFY(0x1a03, stm_in, 16);
#undef VERIFY
    /* Same ten startup objects as the isolated Pi implementation, no store
     * command, no encoder set-counter and no 7010:02 reset output. */
    return write8(slave,0x8012,1,1) && write8(slave,0x8012,5,1) && write8(slave,0x8012,8,P4_DRIVE_VELOCITY_RANGE) &&
           write16(slave,0x8010,6,startup_settings.full_steps_per_rev) &&
           write16(slave,0x8010,1,startup_settings.run_current_ma) && write16(slave,0x8010,2,startup_settings.hold_current_ma) &&
           write8(slave,0x8012,0x30,0) && write8(slave,0x8012,0x32,0) && write8(slave,0x8012,0x36,0) &&
           write16(slave,0x8010,3,startup_settings.supply_voltage_mv);
}
static bool esc16(unsigned slave, uint16_t reg, uint16_t expected) {
    uint8_t data[2], readback[2]; put16(data, expected);
    if (ec_FPWR(ec_slave[slave].configadr, reg, 2, data, P4_CONFIG_TIMEOUT_US) != 1 ||
        ec_FPRD(ec_slave[slave].configadr, reg, 2, readback, P4_CONFIG_TIMEOUT_US) != 1 || get16(readback) != expected) {
        fail(P4_MASTER_FAULT_WATCHDOG, (int)slave, reg, 0, P4_MSG_MASTER_ESC_WATCHDOG);
        return false;
    }
    return true;
}
static bool configure_watchdogs(void) {
    for (unsigned slave = P4_MASTER_DO_SLAVE; slave <= P4_MASTER_LAST_DRIVE_SLAVE; slave++) {
        const unsigned sm = slave == P4_MASTER_DO_SLAVE ? 0U : 2U;
        ec_slave[slave].SM[sm].SMflags = htoel(etohl(ec_slave[slave].SM[sm].SMflags) | P4_SM_WATCHDOG_ENABLE);
        if (!esc16(slave, P4_ESC_WATCHDOG_DIVIDER, P4_WATCHDOG_DIVIDER) ||
            !esc16(slave, P4_ESC_WATCHDOG_PROCESS, P4_WATCHDOG_TIME)) return false;
    }
    return true;
}
static bool check_mapping(int bytes) {
    if (bytes != (int)P4_MASTER_PROCESS_BYTES || ec_slave[0].Obytes != P4_MASTER_OUTPUT_BYTES ||
        ec_slave[0].Ibytes != P4_MASTER_INPUT_BYTES || ec_group[0].Obytes != P4_MASTER_OUTPUT_BYTES ||
        ec_group[0].Ibytes != P4_MASTER_INPUT_BYTES || ec_group[0].nsegments != 1 || ec_group[0].blockLRW ||
        ec_group[0].outputsWKC != 4 || ec_group[0].inputsWKC != 4 ||
        !span_valid(ec_slave[0].outputs, P4_MASTER_OUTPUT_BYTES) ||
        !span_valid(ec_slave[0].inputs, P4_MASTER_INPUT_BYTES) ||
        ec_slave[0].outputs != io_map || ec_slave[0].inputs != io_map + P4_MASTER_OUTPUT_BYTES) goto mismatch;
    for (unsigned slave = 1; slave <= P4_MASTER_SLAVES; slave++) {
        const unsigned outputs = slave < P4_MASTER_DO_SLAVE ? 0U : slave == P4_MASTER_DO_SLAVE ? 1U : 8U;
        const unsigned inputs = slave == P4_MASTER_DI_SLAVE ? 1U : slave >= P4_MASTER_FIRST_DRIVE_SLAVE ? 8U : 0U;
        if (ec_slave[slave].Obits != outputs * 8 || ec_slave[slave].Ibits != inputs * 8 ||
            ec_slave[slave].Obytes != outputs || ec_slave[slave].Ibytes != inputs ||
            ec_slave[slave].Ostartbit || ec_slave[slave].Istartbit) goto mismatch;
        if (outputs && (!span_valid(ec_slave[slave].outputs, outputs) ||
            ec_slave[slave].outputs != io_map + (slave == P4_MASTER_DO_SLAVE ? 0U : 1U + (slave - P4_MASTER_FIRST_DRIVE_SLAVE) * 8))) goto mismatch;
        if (inputs && (!span_valid(ec_slave[slave].inputs, inputs) ||
            ec_slave[slave].inputs != io_map + P4_MASTER_OUTPUT_BYTES +
                (slave == P4_MASTER_DI_SLAVE ? 0U : 1U + (slave - P4_MASTER_FIRST_DRIVE_SLAVE) * 8))) goto mismatch;
    }
    report.mapped = true;
    report.mapped_bytes = bytes;
    report.output_bytes = ec_slave[0].Obytes;
    report.input_bytes = ec_slave[0].Ibytes;
    return true;
mismatch:
    fail(P4_MASTER_FAULT_MAPPING, -1, 0, 0, P4_MSG_MASTER_PROCESS_IMAGE);
    return false;
}
static bool check_watchdogs(void) {
    for (unsigned slave = P4_MASTER_DO_SLAVE; slave <= P4_MASTER_LAST_DRIVE_SLAVE; slave++) {
        const unsigned sm = slave == P4_MASTER_DO_SLAVE ? 0U : 2U;
        uint8_t readback[8];
        if (ec_FPRD(ec_slave[slave].configadr, (uint16)(ECT_REG_SM0 + 8 * sm), sizeof(readback), readback, P4_CONFIG_TIMEOUT_US) != 1 ||
            get16(readback + 2) != (slave == P4_MASTER_DO_SLAVE ? 1U : 8U) ||
            !(readback[4] & P4_SM_WATCHDOG_ENABLE) || !(readback[6] & 1U)) {
            fail(P4_MASTER_FAULT_WATCHDOG, (int)slave, (uint16)(ECT_REG_SM0 + 8 * sm), 0, P4_MSG_MASTER_OUTPUT_WATCHDOG_DISABLED);
            return false;
        }
    }
    report.watchdog_verified = true;
    return true;
}
static int remaining_timeout(int64_t deadline) {
    const int64_t left = deadline - esp_timer_get_time();
    return left > 0 ? (left > INT_MAX ? INT_MAX : (int)left) : 0;
}
static P4MessageId frame_error(const P4MasterOutputFrame *frame,int *axis) {
    if (!frame || !frame->sequence || frame->aux_mask > 3) return P4_MSG_MASTER_FRAME_INVALID;
    bool reset = false;
    for (unsigned i = 0; i < P4_MASTER_DRIVES; i++) {
        const uint16_t control = frame->control[i];
        const int velocity = frame->velocity[i], limit = configured_velocity_limit[i];
        if (control != 0 && control != 1 && control != 2 && control != 5) {
            *axis=(int)i;return P4_MSG_MASTER_CONTROL_WORD_INVALID;
        }
        if (velocity < -limit || velocity > limit) {*axis=(int)i;return P4_MSG_MASTER_VELOCITY_CAP;}
        if (control != 1 && velocity) {*axis=(int)i;return P4_MSG_MASTER_DISABLED_VELOCITY;}
        if (control == 2) reset = true;
    }
    if (reset != frame->reset_authorized) return P4_MSG_MASTER_RESET_AUTH;
    if (reset) {
        if (frame->aux_mask) return P4_MSG_MASTER_RESET_AUX_ON;
        for (unsigned i = 0; i < P4_MASTER_DRIVES; i++)
            if (frame->control[i] != 0 && frame->control[i] != 2) {
                *axis=(int)i;return P4_MSG_MASTER_RESET_ENABLE;
            }
    }
    return P4_MSG_NONE;
}
static bool stage_fail(P4MessageId reason, uint64_t sequence, bool expired,int axis) {
    report.stage_rejections++;
    report.rejected_stage_sequence = sequence;
    report.stage_error=p4_message_axis(reason,axis);
    if(sequence){report.stage_error.sequence=sequence;report.stage_error.fields|=P4_MSG_PARAM_SEQUENCE;}
    if (expired) { report.stage_expirations++; report.deadline_misses++; }
    fail_message(expired ? P4_MASTER_FAULT_DEADLINE : P4_MASTER_FAULT_OUTPUT, -1, 0, 0, report.stage_error);
    return false;
}
bool p4_master_motion_permission(bool enabled) {
    if (!enabled) {
        revoke_motion();
        zero_actuators();
        return true;
    }
    const int64_t now = esp_timer_get_time();
    if (!output_configured || report.state != P4_MASTER_OPERATIONAL || report.fault || drives_have_error() ||
        !report.opened || !report.mapped || report.recovery_active || !report.inputs_valid ||
        !report.link_up || report.last_wkc != P4_MASTER_EXPECTED_WKC || now < 0 ||
        (uint64_t)now < report.sample_time_us ||
        (uint64_t)now - report.sample_time_us > P4_MASTER_STAGE_LIFETIME_US) return false;
    report.motion_enabled = true;
    report.controller_owned = true;
    return true;
}
bool p4_master_stage(const P4MasterOutputFrame *frame, uint64_t valid_until_us) {
    if (drives_have_error()) { revoke_motion(); zero_actuators(); return false; }
    if (!report.motion_enabled || report.state != P4_MASTER_OPERATIONAL || report.fault ||
        report.recovery_active) return false;
    const uint64_t sequence = frame ? frame->sequence : 0;
    int axis=-1;const P4MessageId reason = frame_error(frame,&axis);
    if (reason) return stage_fail(reason, sequence, false,axis);
    const int64_t now_signed = esp_timer_get_time();
    const uint64_t now = now_signed < 0 ? 0 : (uint64_t)now_signed;
    if (now_signed < 0 || valid_until_us <= now || valid_until_us - now > P4_MASTER_STAGE_LIFETIME_US)
        return stage_fail(P4_MSG_MASTER_STAGE_DEADLINE, sequence, true,-1);
    if (sequence <= stage_highwater)
        return stage_fail(P4_MSG_MASTER_STAGE_SEQUENCE, sequence, false,-1);
    staged = *frame;
    stage_highwater = sequence;
    report.stage_sequence = sequence;
    report.stage_valid_until_us = valid_until_us;
    report.stage_valid = true;
    report.stage_error=p4_message(P4_MSG_NONE);
    return true;
}
bool p4_master_stop_aux_in_hold(void) {
    const int64_t now=esp_timer_get_time();
    if(now<0||report.state!=P4_MASTER_OPERATIONAL||report.fault||report.recovery_active||drives_have_error()||
       !report.link_up||report.last_wkc!=P4_MASTER_EXPECTED_WKC||report.aggregate_al_state!=EC_STATE_OPERATIONAL||
       !report.motion_enabled||!report.inputs_valid||!report.di_valid||(report.digital_inputs&3U)!=3U||
       !report.stage_valid||report.stage_valid_until_us<=(uint64_t)now||staged.reset_authorized)return false;
    for(unsigned axis=0;axis<P4_MASTER_DRIVES;axis++){
        const uint8_t *last=report.outputs+1+8*axis;
        if((report.drives[axis].status_word&(1U<<4))||get16(last)||get16(last+2)||get16(last+4)!=5||get16(last+6)||
           staged.control[axis]!=5||staged.velocity[axis])return false;
    }
    staged.aux_mask=0;
    return true;
}
static bool project_outputs(void) {
    if (!report.mapped || memcmp(ec_slave[0].outputs, report.outputs, sizeof(report.outputs))) {
        report.output_invariant_failures++;
        fail(P4_MASTER_FAULT_OUTPUT, -1, 0, 0, P4_MSG_MASTER_OUTPUT_MODIFIED);
        return false;
    }
    if (report.recovery_active) {
        zero_actuators();
        if (recovery_phase == RECOVERY_HIGH)
            for (unsigned i = 0; i < P4_MASTER_DRIVES; i++) put16(ec_slave[i + P4_MASTER_FIRST_DRIVE_SLAVE].outputs + 4, 2);
        capture_outputs();
        return true;
    }
    if (drives_have_error()) { revoke_motion(); zero_actuators(); return true; }
    if (!report.motion_enabled) {
        if (!outputs_actuators_off()) {
            report.output_invariant_failures++;
            fail(P4_MASTER_FAULT_OUTPUT, -1, 0, 0, P4_MSG_MASTER_OUTPUT_NO_PERMISSION);
            return false;
        }
        zero_actuators();
        return true;
    }
    if (!report.stage_valid)
        return stage_fail(P4_MSG_MASTER_STAGE_MISSING, report.stage_sequence, true,-1);
    int axis=-1;const P4MessageId reason = frame_error(&staged,&axis);
    if (reason) return stage_fail(reason, staged.sequence, false,axis);
    const int64_t now = esp_timer_get_time();
    if (now < 0 || report.stage_valid_until_us <= (uint64_t)now)
        return stage_fail(P4_MSG_MASTER_STAGE_EXPIRED_BEFORE_TX, staged.sequence, true,-1);
    zero_actuators();
    ec_slave[P4_MASTER_DO_SLAVE].outputs[0] = (uint8_t)((staged.aux_mask<<P4_MASTER_AUX_SHIFT)|P4_MASTER_ALIVE_MASK);
    for (unsigned i = 0; i < P4_MASTER_DRIVES; i++) {
        put16(ec_slave[i + P4_MASTER_FIRST_DRIVE_SLAVE].outputs + 4, staged.control[i]);
        put16(ec_slave[i + P4_MASTER_FIRST_DRIVE_SLAVE].outputs + 6, (uint16_t)staged.velocity[i]);
    }
    capture_outputs();
    report.stage_valid = false; /* Never replay, even if the following TX/RX fails. */
    return true;
}
static int process_exchange(int64_t deadline) {
    if (!project_outputs()) return EC_ERROR;
    if (report.motion_enabled && report.stage_valid_until_us <= (uint64_t)esp_timer_get_time()) {
        stage_fail(P4_MSG_MASTER_STAGE_EXPIRED_AT_TX, staged.sequence, true,-1);
        return EC_ERROR;
    }
    int64_t phase_begin=receive_trace_active?esp_timer_get_time():0;
    const int sent=report.cyclic_templates_active?p4_cyclic_send(&cyclic):ec_send_processdata();
    receive_phase(P4_MASTER_TRACE_LRW_SEND,&report.receive_timing.lrw_send_us,&report.receive_timing.lrw_send_max_us,phase_begin);
    if (sent <= 0) {
        report.send_errors++;
        fail(P4_MASTER_FAULT_SEND, -1, 0, 0, P4_MSG_MASTER_TX_FAILED);
        return EC_ERROR;
    }
    if (report.motion_enabled) report.last_output_sequence = staged.sequence;
    const int timeout = remaining_timeout(deadline);
    if (!timeout) {
        p4_cyclic_cancel(&cyclic);
        report.deadline_misses++;
        fail(P4_MASTER_FAULT_DEADLINE, -1, 0, 0, P4_MSG_MASTER_RX_NO_BUDGET);
        return EC_TIMEOUT;
    }
    phase_begin=receive_trace_active?esp_timer_get_time():0;
    const int received=report.cyclic_templates_active?p4_cyclic_receive(&cyclic,timeout):ec_receive_processdata(timeout);
    receive_phase(P4_MASTER_TRACE_LRW_WAIT,&report.receive_timing.lrw_wait_us,&report.receive_timing.lrw_wait_max_us,phase_begin);
    return received;
}
/* One bounded broadcast checks the aggregate state; unlike ec_readstate or
 * ec_statecheck it cannot invoke 2-ms/6-ms per-slave retry paths in the cycle. */
static int sample_al(int64_t deadline) {
    uint8_t state[2] = {0};
    int wkc;
    if(report.cyclic_templates_active){
        P4CyclicAlTiming timing;
        wkc=p4_cyclic_al_timed(&cyclic,deadline,state,receive_trace_active?&timing:NULL);
        if(receive_trace_active){
            P4MasterReceiveTiming *t=&report.receive_timing;
            if(timing.stage_mask&P4_CYCLIC_AL_SEND){t->stage_mask|=P4_MASTER_TRACE_AL_SEND;t->al_send_us=timing.send_us;if(t->al_send_us>t->al_send_max_us)t->al_send_max_us=t->al_send_us;}
            if(timing.stage_mask&P4_CYCLIC_AL_WAIT){t->stage_mask|=P4_MASTER_TRACE_AL_WAIT;t->al_wait_us=timing.wait_us;if(t->al_wait_us>t->al_wait_max_us)t->al_wait_max_us=t->al_wait_us;}
        }
    }
    else{
        const int timeout = remaining_timeout(deadline);
        if (!timeout) return EC_TIMEOUT;
        wkc=ec_BRD(0, ECT_REG_ALSTAT, sizeof(state), state, timeout);
    }
    if(receive_trace_active){report.receive_timing.al_wkc=wkc;report.receive_timing.stage_mask|=P4_MASTER_TRACE_AL_RESULT;}
    report.aggregate_al_state = get16(state);
    if (wkc == (int)P4_MASTER_SLAVES &&
        (report.aggregate_al_state == EC_STATE_OPERATIONAL || report.aggregate_al_state == EC_STATE_SAFE_OP)) {
        for (unsigned i = 0; i < P4_MASTER_SLAVES; i++) {
            report.slaves[i].al_state = report.aggregate_al_state;
            report.slaves[i].al_status = 0;
        }
    }
    return wkc;
}
static void record_wkc(int wkc) {
    report.last_wkc = wkc;
    if (wkc == P4_MASTER_EXPECTED_WKC) report.wc_incomplete_streak = 0;
    else {
        report.wc_incomplete_cycles++;
        report.wc_incomplete_streak++;
        if (report.wc_incomplete_streak > report.max_wc_incomplete_streak)
            report.max_wc_incomplete_streak = report.wc_incomplete_streak;
        if (wkc <= 0) report.receive_timeout_cycles++;
    }
}
static bool sample_inputs(bool counters_must_stay) {
    memcpy(report.inputs, ec_slave[0].inputs, sizeof(report.inputs));
    report.digital_inputs = ec_slave[P4_MASTER_DI_SLAVE].inputs[0];
    report.reference_inputs = 0;
    bool drive_error = false;
    for (unsigned axis = 0; axis < P4_MASTER_DRIVES; axis++) {
        P4MasterDrive *drive = &report.drives[axis];
        const uint8_t *input = ec_slave[axis + P4_MASTER_FIRST_DRIVE_SLAVE].inputs;
        const uint16_t raw = get16(input + 2), status = get16(input + 6);
        const uint16_t difference = (uint16_t)(raw - drive->counter_raw);
        const int32_t delta = difference < 32768U ? (int32_t)difference : (int32_t)difference - 65536;
        drive->counter_delta = raw_counter_valid[axis] ? (int16_t)delta : 0;
        if (raw_counter_valid[axis]) drive->counter_accumulated += delta;
        drive->counter_raw = raw;
        raw_counter_valid[axis] = true;
        drive->encoder_status = get16(input);
        drive->latch_raw = get16(input + 4);
        drive->status_word = status;
        drive->reference_input = (status & (1U << 11)) != 0;
        drive->input2 = (status & (1U << 12)) != 0;
        drive->warning = (status & 4U) != 0;
        drive->error = (status & 8U) != 0;
        drive->sync_error = (status & (1U << 13)) != 0 || (drive->encoder_status & (1U << 13)) != 0;
        memcpy(drive->input_bytes, input, sizeof(drive->input_bytes));
        if (drive->reference_input) report.reference_inputs |= (uint8_t)(1U << axis);
        if (drive->sync_error) {
            report.drive_fault_cycles++;
            fail(P4_MASTER_FAULT_DRIVE, (int)axis + (int)P4_MASTER_FIRST_DRIVE_SLAVE, 0x6010, 0, P4_MSG_MASTER_DRIVE_SYNC);
            return false;
        }
        drive_error = drive_error || drive->error;
        if (counters_must_stay && (drive->counter_delta || (status & ((1U << 4) | (1U << 5))))) {
            report.unexpected_counter_changes++;
            fail(P4_MASTER_FAULT_COUNTER, (int)axis + (int)P4_MASTER_FIRST_DRIVE_SLAVE, 0x6000, 0x11, P4_MSG_MASTER_COUNTER_MOVED);
            return false;
        }
    }
    /* An ordinary drive error inhibits every output without losing the live
     * bus/DI image. Only the separately authorized recovery path may reset it. */
    if (drive_error && !report.recovery_active) {
        report.drive_fault_cycles++;
        revoke_motion(); zero_actuators();
    }
    report.inputs_valid = true;
    report.di_valid = true;
    report.sample_time_us = (uint64_t)esp_timer_get_time();
    return true;
}
static void finish_cycle(int64_t begin) {
    report.last_cycle_us = duration_us(esp_timer_get_time() - begin);
    if (report.last_cycle_us > report.max_cycle_us) report.max_cycle_us = report.last_cycle_us;
    if (report.last_cycle_us > P4_PERIOD_US && report.state == P4_MASTER_OPERATIONAL) {
        report.deadline_misses++;
        fail(P4_MASTER_FAULT_DEADLINE, -1, 0, 0, P4_MSG_MASTER_CYCLE_DEADLINE);
    }
    receive_trace_active=false;
}
static bool motion_cap_values(const P4MachineSettings *settings,int16_t out[P4_MASTER_DRIVES]) {
    if(!settings->motion_config_valid)return false;
    int16_t next[P4_MASTER_DRIVES];
    for(unsigned i=0;i<P4_MASTER_DRIVES;i++){
        const double fullscale=settings->axis[i].velocity_full_scale_mm_s,speed=settings->axis[i].max_speed;
        const double raw=speed/fullscale*32767.;
        if(!isfinite(fullscale)||fullscale<=0.||!isfinite(speed)||speed<=0.||
           !isfinite(raw)||raw<1.||raw>32767.)return false;
        next[i]=(int16_t)floor(raw);
    }
    memcpy(out,next,sizeof(next));return true;
}
bool p4_master_prepare_motion_caps(const P4MachineSettings *settings,P4MasterMotionCaps *out) {
    if(!settings||!out||!p4_machine_settings_valid(settings))return false;
    P4MasterMotionCaps next={.run_current_ma=settings->run_current_ma,.hold_current_ma=settings->hold_current_ma,
        .supply_voltage_mv=settings->supply_voltage_mv,.full_steps_per_rev=settings->full_steps_per_rev,
        .velocity_range=P4_DRIVE_VELOCITY_RANGE};
    if(!motion_cap_values(settings,next.raw_velocity_limit))return false;
    *out=next;return true;
}
static bool quiet_output(const uint8_t *pdo) {
    const uint16_t control=get16(pdo+4);
    return !get32(pdo)&&(control==0||control==5)&&get16(pdo+6)==0;
}
bool p4_master_apply_motion_caps(const P4MasterMotionCaps *caps) {
    if(!caps||!startup_configured||!output_configured||report.recovery_active||cyclic.pending||
       caps->run_current_ma!=startup_settings.run_current_ma||caps->hold_current_ma!=startup_settings.hold_current_ma||
       caps->supply_voltage_mv!=startup_settings.supply_voltage_mv||caps->full_steps_per_rev!=startup_settings.full_steps_per_rev||
       caps->velocity_range!=P4_DRIVE_VELOCITY_RANGE)return false;
    for(unsigned i=0;i<P4_MASTER_DRIVES;i++)if(caps->raw_velocity_limit[i]<=0)return false;
    if(report.state==P4_MASTER_STOPPED){
        /* A closed master has no fresh PDOs. Updating this integer cache does
         * not clear its historical fault or open/commission the bus. */
        if(report.opened||report.motion_enabled||report.stage_valid||!report.all_outputs_zero)return false;
        for(unsigned i=0;i<P4_MASTER_OUTPUT_BYTES;i++)if(report.outputs[i])return false;
    }else{
        if(report.state!=P4_MASTER_OPERATIONAL||report.fault||!report.opened||!report.mapped||!report.link_up||
           !report.inputs_valid||report.last_wkc!=P4_MASTER_EXPECTED_WKC||
           report.aggregate_al_state!=EC_STATE_OPERATIONAL||report.outputs[0]!=P4_MASTER_ALIVE_MASK)return false;
        const int64_t now=esp_timer_get_time();
        if(now<0||!report.sample_time_us||(uint64_t)now<report.sample_time_us||
           (uint64_t)now-report.sample_time_us>P4_MASTER_STAGE_LIFETIME_US)return false;
        const uint8_t *digital=ec_slave[P4_MASTER_DO_SLAVE].outputs;
        if(!span_valid(digital,1)||*digital!=P4_MASTER_ALIVE_MASK)return false;
        if(report.stage_valid&&(report.stage_valid_until_us<=(uint64_t)now||staged.aux_mask||staged.reset_authorized))return false;
        for(unsigned i=0;i<P4_MASTER_DRIVES;i++){
            const uint8_t *mapped=ec_slave[i+P4_MASTER_FIRST_DRIVE_SLAVE].outputs,*sent=report.outputs+1+8*i;
            if(!span_valid(mapped,8)||!quiet_output(sent)||!quiet_output(mapped)||memcmp(mapped,sent,8))return false;
            if(report.stage_valid&&((staged.control[i]!=0&&staged.control[i]!=5)||staged.velocity[i]))return false;
        }
    }
    /* Single CPU1 owner: publish the complete prevalidated cap vector only
     * after every axis/transaction boundary check. No PDO or lease changes. */
    memcpy(configured_velocity_limit,caps->raw_velocity_limit,sizeof(configured_velocity_limit));
    memcpy(report.raw_velocity_limit,caps->raw_velocity_limit,sizeof(report.raw_velocity_limit));
    return true;
}
bool p4_master_configure(const P4MachineSettings *settings) {
    if(report.state!=P4_MASTER_STOPPED||report.opened)return false;
    P4MachineSettings copy={0};if(settings)copy=*settings;
    if(!p4_machine_settings_valid(&copy)){
        memset(&startup_settings,0,sizeof(startup_settings));startup_configured=output_configured=false;
        memset(configured_velocity_limit,0,sizeof(configured_velocity_limit));
        memset(report.raw_velocity_limit,0,sizeof(report.raw_velocity_limit));
        report.motion_configured=false;return false;
    }
    output_configured=motion_cap_values(&copy,configured_velocity_limit);
    if (!output_configured) memset(configured_velocity_limit,0,sizeof(configured_velocity_limit));
    report.motion_configured=output_configured;
    memcpy(report.raw_velocity_limit,configured_velocity_limit,sizeof(configured_velocity_limit));
    startup_settings=copy;startup_configured=true;return true;
}
static int recovery_soft_fail(P4MessageId reason) {
    recovery_phase=RECOVERY_NONE;report.recovery_active=false;
    report.recovery_phase=P4_PHASE_FAILED;
    report.recovery_error=p4_message(reason);
    revoke_motion();zero_actuators();previous_cycle_us=0;
    return -1;
}
static int recovery_run(bool in_place) {
    recovery_phase = in_place ? RECOVERY_LOW : RECOVERY_HIGH;
    report.recovery_phase=in_place?P4_PHASE_PREPARE:P4_PHASE_PULSE;
    int64_t phase_since = esp_timer_get_time(), previous = 0;
    unsigned samples = 0, healthy = 0;
    for (;;) {
        const int64_t begin = esp_timer_get_time();
        if (previous && (begin <= previous || begin - previous >= P4_MISSED_PERIOD_US)) {
            report.deadline_misses++;
            return fail(P4_MASTER_FAULT_DEADLINE, -1, 0, 0, P4_MSG_MASTER_RECOVERY_PERIOD);
        }
        previous = begin;
        if (recovery_phase == RECOVERY_LOW && begin-phase_since>=10000 && samples>=10) {
            recovery_phase=RECOVERY_HIGH;report.recovery_phase=P4_PHASE_PULSE;
            phase_since=begin;samples=healthy=0;
        }
        if (recovery_phase == RECOVERY_HIGH && begin - phase_since >= 20000 && samples >= 20) {
            recovery_phase = RECOVERY_LOW_SETTLE;
            report.recovery_phase=P4_PHASE_SETTLE;
            phase_since = begin; samples = healthy = 0;
        }
        report.cycles++;
        report.link_up = p4_network_link_up();
        if (!report.link_up) {
            report.link_loss_count++;
            return fail(P4_MASTER_FAULT_LINK, -1, 0, 0, P4_MSG_MASTER_RECOVERY_LINK);
        }
        const int64_t deadline = begin + P4_MASTER_RECEIVE_BUDGET_US;
        const int wkc = process_exchange(deadline);
        record_wkc(wkc);
        if (report.fault) return -1;
        if (wkc != P4_MASTER_EXPECTED_WKC)
            return fail(P4_MASTER_FAULT_WKC, -1, 0, 0, P4_MSG_MASTER_RECOVERY_WKC);
        const int state_wkc = sample_al(deadline);
        if (esp_timer_get_time() > deadline) {
            report.deadline_misses++;
            return fail(P4_MASTER_FAULT_DEADLINE, -1, 0, 0, P4_MSG_MASTER_RECOVERY_RX_DEADLINE);
        }
        if (state_wkc != (int)P4_MASTER_SLAVES || report.aggregate_al_state != EC_STATE_OPERATIONAL)
            return fail(P4_MASTER_FAULT_STATE, -1, 0, 0, P4_MSG_MASTER_RECOVERY_OP);
        if (!sample_inputs(true)) return -1;
        report.valid_cycles++; samples++;
        if(in_place && (!report.di_valid || (report.digital_inputs&3U)!=3U)) {
            finish_cycle(begin);if(report.fault)return -1;
            return recovery_soft_fail(P4_MSG_MASTER_RECOVERY_INTERLOCK);
        }
        if (recovery_phase == RECOVERY_LOW_SETTLE) {
            bool good = true;
            for (unsigned i = 0; i < P4_MASTER_DRIVES; i++)
                if (report.drives[i].error || report.drives[i].sync_error ||
                    !(report.drives[i].status_word & 1U)) good = false;
            healthy = good ? healthy + 1 : 0;
            if (esp_timer_get_time() - phase_since >= 10000 && samples >= 10 && healthy >= 5) {
                recovery_phase = RECOVERY_NONE;
                report.recovery_active = false;
                report.recovery_phase=P4_PHASE_COMPLETE;
                report.recovery_error=p4_message(P4_MSG_NONE);
                revoke_motion(); zero_actuators(); previous_cycle_us = 0;
                finish_cycle(begin);
                return report.fault ? -1 : 0;
            }
            if (esp_timer_get_time() - phase_since >= 500000) {
                if(in_place){finish_cycle(begin);if(report.fault)return -1;return recovery_soft_fail(P4_MSG_MASTER_RECOVERY_NOT_READY);}
                return fail(P4_MASTER_FAULT_DRIVE, -1, 0x6010, 0, P4_MSG_MASTER_RECOVERY_NOT_READY);
            }
        }
        finish_cycle(begin);
        if (report.fault) return -1;
        const int64_t pause = begin + P4_PERIOD_US - esp_timer_get_time();
        if (pause > 0) osal_usleep((uint32)pause);
    }
}
int p4_master_recover_drives(void) {
    const int64_t now=esp_timer_get_time();
    if(!output_configured||!report.opened||!report.mapped||report.state!=P4_MASTER_OPERATIONAL||report.fault||
       report.recovery_active||report.motion_enabled||report.stage_valid||cyclic.pending||
       !report.link_up||!report.inputs_valid||!report.di_valid||(report.digital_inputs&3U)!=3U||
       report.last_wkc!=P4_MASTER_EXPECTED_WKC||report.aggregate_al_state!=EC_STATE_OPERATIONAL||
       now<0||(uint64_t)now<report.sample_time_us||(uint64_t)now-report.sample_time_us>P4_MASTER_STAGE_LIFETIME_US||
       !report.actuators_off||!outputs_actuators_off()||report.outputs[0]!=P4_MASTER_ALIVE_MASK)return -1;
    for(unsigned i=1;i<sizeof(report.outputs);i++)if(report.outputs[i])return -1;
    if(memcmp(ec_slave[0].outputs,report.outputs,sizeof(report.outputs)))return -1;
    report.recovery_active=true;report.recovery_error=p4_message(P4_MSG_NONE);
    return recovery_run(true);
}
static int commission_start(bool recovering) {
    if(!startup_configured||!p4_machine_settings_valid(&startup_settings))return -1;
    if (report.opened || report.state == P4_MASTER_FAULT) return -1; /* Explicit stop first. */
    p4_cyclic_reset(&cyclic);
    const uint64_t attempts = report.commission_attempts + 1;
    memset(&report, 0, sizeof(report));
    memset(io_map, 0, sizeof(io_map));
    memset(raw_counter_valid, 0, sizeof(raw_counter_valid));
    previous_cycle_us = 0;
    receive_trace_active=false;
    report.commission_attempts = attempts;
    report.fault_slave = -1;
    report.expected_wkc = P4_MASTER_EXPECTED_WKC;
    report.all_outputs_zero = true;
    report.actuators_off = true;
    report.motion_configured=output_configured;
    memcpy(report.raw_velocity_limit,configured_velocity_limit,sizeof(configured_velocity_limit));
    revoke_motion();recovery_phase=RECOVERY_NONE;
    if (recovering) {
        report.recovery_active=true;recovery_phase=RECOVERY_LOW;
        report.recovery_phase=P4_PHASE_PREPARE;
    }
    state_set(P4_MASTER_STARTING);
    report.link_up = p4_network_link_up();
    if (!report.link_up) {report.link_loss_count++; return fail(P4_MASTER_FAULT_LINK,-1,0,0,P4_MSG_MASTER_LINK_DOWN);}
    if (!ec_init("p4")) return fail(P4_MASTER_FAULT_INIT,-1,0,0,P4_MSG_MASTER_SOEM_INIT);
    report.opened = true;
    const int discovered = ec_config_init(FALSE);
    report.discovered_slaves = discovered > 0 && discovered <= UINT16_MAX ? (uint16_t)discovered : 0;
    if (discovered != (int)P4_MASTER_SLAVES || ec_slavecount != (int)P4_MASTER_SLAVES)
        return fail(P4_MASTER_FAULT_TOPOLOGY,-1,0,0,P4_MSG_MASTER_TOPOLOGY_COUNT);
    copy_identity();
    /* Validate the WHOLE topology before any CoE startup write. SOEM's initial
     * ESC INIT/ACK is state-machine setup, never an STM drive-reset output. */
    for (unsigned i = 0; i < P4_MASTER_SLAVES; i++) {
        if (report.slaves[i].vendor_id != 2 || report.slaves[i].product_code != products[i])
            return fail(P4_MASTER_FAULT_TOPOLOGY,(int)i+1,0x1018,0,P4_MSG_MASTER_TOPOLOGY_IDENTITY);
    }
    if (ec_statecheck(0,EC_STATE_PRE_OP,P4_TRANSITION_TIMEOUT_US) != EC_STATE_PRE_OP)
        return fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_PREOP);
    state_set(P4_MASTER_PREOP);
    for (unsigned slave = P4_MASTER_FIRST_DRIVE_SLAVE; slave <= P4_MASTER_LAST_DRIVE_SLAVE; slave++) if (!configure_drive(slave)) return -1;
    if (!configure_watchdogs()) return -1;
    /* Do not configure DC/Sync0 implicitly: this first test uses FreeRun/SM
     * communication, matching the existing bridge's lack of Sync0 setup. */
    const int bytes = ec_config_map(io_map);
    if (!check_mapping(bytes) || !check_watchdogs()) return -1;
    if(!p4_cyclic_prepare(&cyclic,&ecx_context,io_map,(size_t)bytes))
        return fail(P4_MASTER_FAULT_MAPPING,-1,0,0,P4_MSG_MASTER_CYCLIC_LAYOUT);
    zero_outputs();
    if (ec_statecheck(0,EC_STATE_SAFE_OP,P4_TRANSITION_TIMEOUT_US) != EC_STATE_SAFE_OP)
        return fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_SAFEOP);
    state_set(P4_MASTER_SAFEOP);
    copy_identity();
    report.safeop_confirmed = true;
    /* Prime a known-zero output image BEFORE OP. SAFEOP WKC is not asserted
     * as an OP success or a motion qualification. */
    if (process_exchange(esp_timer_get_time()+P4_MASTER_RECEIVE_BUDGET_US) < 0) {
        if (!report.fault) fail(P4_MASTER_FAULT_WKC,-1,0,0,P4_MSG_MASTER_SAFEOP_NO_REPLY);
        return -1;
    }
    uint8_t op[2]; put16(op, EC_STATE_OPERATIONAL);
    if (ec_BWR(0,ECT_REG_ALCTL,sizeof(op),op,P4_CONFIG_TIMEOUT_US) != (int)P4_MASTER_SLAVES)
        return fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_OP_NOT_ACKED);
    const int64_t qualification_begin = esp_timer_get_time();
    const int64_t limit = qualification_begin + P4_TRANSITION_TIMEOUT_US;
    unsigned consecutive = 0;
    int64_t previous_qualification = 0;
    while (esp_timer_get_time() < limit) {
        const int64_t begin = esp_timer_get_time(), deadline = begin + P4_MASTER_RECEIVE_BUDGET_US;
        if (recovering && previous_qualification &&
            (begin <= previous_qualification || begin - previous_qualification >= P4_MISSED_PERIOD_US)) {
            report.deadline_misses++;
            return fail(P4_MASTER_FAULT_DEADLINE,-1,0,0,P4_MSG_MASTER_RECOVERY_QUAL_PERIOD);
        }
        previous_qualification = begin;
        report.cycles++;
        report.link_up = p4_network_link_up();
        if (!report.link_up) {report.link_loss_count++; return fail(P4_MASTER_FAULT_LINK,-1,0,0,P4_MSG_MASTER_COMMISSION_LINK);}
        const int wkc = process_exchange(deadline);
        record_wkc(wkc);
        if (report.fault) return -1;
        const int state_wkc = sample_al(deadline);
        if (esp_timer_get_time() > deadline) {
            report.deadline_misses++;
            return fail(P4_MASTER_FAULT_DEADLINE,-1,0,0,P4_MSG_MASTER_COMMISSION_RX_DEADLINE);
        }
        if (wkc == P4_MASTER_EXPECTED_WKC && state_wkc == (int)P4_MASTER_SLAVES && report.aggregate_al_state == EC_STATE_OPERATIONAL) {
            if (!sample_inputs(true)) return -1;
            report.valid_cycles++;
            if (++consecutive >= 10 && (!recovering || esp_timer_get_time()-qualification_begin>=10000)) {
                state_set(P4_MASTER_OPERATIONAL);
                report.safeop_confirmed = false;
                previous_cycle_us = 0;
                finish_cycle(begin);
                if(report.fault)return -1;
                if(recovering&&recovery_run(false)<0)return -1;
                report.cyclic_templates_active=true;
                return 0;
            }
        } else {
            consecutive = 0;
            if (recovering) {
                if (wkc != P4_MASTER_EXPECTED_WKC)
                    return fail(P4_MASTER_FAULT_WKC,-1,0,0,P4_MSG_MASTER_RECOVERY_QUAL_WKC);
                return fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_RECOVERY_QUAL_OP);
            }
        }
        const int64_t pause = begin + P4_PERIOD_US - esp_timer_get_time();
        if (pause > 0) osal_usleep((uint32)pause);
    }
    return fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_OP_QUAL_TIMEOUT);
}
int p4_master_start(void) {return commission_start(false);}
int p4_master_start_recovery(void) {return commission_start(true);}
void p4_master_cycle(void) {
    report.link_up = p4_network_link_up();
    if (!report.opened || !report.mapped) return;
    if (report.state == P4_MASTER_FAULT) {
        zero_outputs();
        report.inputs_valid = false; report.di_valid = false;
        if (report.link_up) report.safeop_confirmed = sample_al(esp_timer_get_time()+P4_MASTER_RECEIVE_BUDGET_US) == (int)P4_MASTER_SLAVES && report.aggregate_al_state == EC_STATE_SAFE_OP;
        return; /* Read-only SAFEOP confirmation; never retry OP/reconfigure. */
    }
    if (report.state != P4_MASTER_OPERATIONAL) return;
    const int64_t begin = esp_timer_get_time(), deadline = begin + P4_MASTER_RECEIVE_BUDGET_US;
    report.cycles++;
    receive_trace_start(begin);
    if (previous_cycle_us) {
        const int64_t interval = begin - previous_cycle_us;
        report.last_period_us = duration_us(interval);
        if (report.last_period_us > report.max_period_us) report.max_period_us = report.last_period_us;
        if (interval > P4_PERIOD_US && (uint64_t)(interval-P4_PERIOD_US) > report.max_late_us)
            report.max_late_us = duration_us(interval-P4_PERIOD_US);
        if (interval <= 0 || interval >= P4_MISSED_PERIOD_US) {
            report.deadline_misses++;
            fail(P4_MASTER_FAULT_DEADLINE,-1,0,0,P4_MSG_MASTER_PERIOD_MISSED);
            finish_cycle(begin);return;
        }
    }
    previous_cycle_us = begin;
    report.inputs_valid = false; report.di_valid = false;
    if (!report.link_up) {
        report.link_loss_count++;
        fail(P4_MASTER_FAULT_LINK,-1,0,0,P4_MSG_MASTER_LINK_LOST);finish_cycle(begin);return;
    }
    const int wkc = process_exchange(deadline);
    record_wkc(wkc);
    report.last_roundtrip_us = duration_us(esp_timer_get_time()-begin);
    if (report.last_roundtrip_us > report.max_roundtrip_us) report.max_roundtrip_us = report.last_roundtrip_us;
    if (report.fault) {finish_cycle(begin);return;}
    if (wkc != P4_MASTER_EXPECTED_WKC) {
        fail(P4_MASTER_FAULT_WKC,-1,0,0,P4_MSG_MASTER_WKC);finish_cycle(begin);return;
    }
    const int state_wkc = sample_al(deadline);
    if (esp_timer_get_time() > deadline) {
        report.deadline_misses++;
        fail(P4_MASTER_FAULT_DEADLINE,-1,0,0,P4_MSG_MASTER_RX_DEADLINE);finish_cycle(begin);return;
    }
    if (state_wkc != (int)P4_MASTER_SLAVES || report.aggregate_al_state != EC_STATE_OPERATIONAL) {
        fail(P4_MASTER_FAULT_STATE,-1,0,0,P4_MSG_MASTER_OP_LOST);finish_cycle(begin);return;
    }
    if (sample_inputs(!report.controller_owned)) report.valid_cycles++;
    finish_cycle(begin);
}
void p4_master_stop(void) {
    p4_cyclic_reset(&cyclic);report.cyclic_templates_active=false;
    revoke_motion();recovery_phase=RECOVERY_NONE;report.recovery_active=false;
    report.controller_owned=false;
    if (report.opened) {
        zero_outputs();
        if (report.mapped) {
            /* STOP is not the cyclic path. All emitted process bytes are zero. */
            if (ec_send_processdata() > 0) (void)ec_receive_processdata(P4_MASTER_RECEIVE_BUDGET_US);
            request_safeop();
            report.safeop_confirmed = sample_al(esp_timer_get_time()+P4_MASTER_RECEIVE_BUDGET_US) == (int)P4_MASTER_SLAVES && report.aggregate_al_state == EC_STATE_SAFE_OP;
        }
        ec_close();
    }
    report.opened = report.mapped = report.inputs_valid = report.di_valid = false; report.di_valid = false;
    previous_cycle_us = 0;
    state_set(P4_MASTER_STOPPED); /* Preserve first-fault facts until explicit start. */
}
void p4_master_snapshot(P4MasterSnapshot *out) {
    if (out) *out = report;
}
/* ec_FPRD/ecx_srconfirm may retransmit. Diagnose with exactly one FPRD frame,
 * then one bounded wait, so a failed station cannot trigger read retry traffic.
 * This helper is never called from the 1-ms cycle. */
static int fault_al_read(uint16_t address, uint8_t data[6]) {
    if (!address) return EC_NOFRAME; /* No configured identity was established. */
    const int64_t deadline = esp_timer_get_time() + P4_FAULT_DIAGNOSTIC_TIMEOUT_US;
    const int index = ecx_getindex(&ecx_port);
    if (index < 0 || index >= EC_MAXBUF) return EC_NOFRAME;
    ecx_setupdatagram(&ecx_port, &ecx_port.txbuf[index], EC_CMD_FPRD,
                     (uint8)index, address, ECT_REG_ALSTAT, 6, data);
    int wkc = EC_NOFRAME;
    if (ecx_outframe_red(&ecx_port, index) > 0) {
        const int timeout = remaining_timeout(deadline);
        if (timeout) wkc = ecx_waitinframe(&ecx_port, index, timeout);
        if (wkc == 1) memcpy(data, &ecx_port.rxbuf[index][EC_HEADERSIZE], 6);
    }
    ecx_setbufstat(&ecx_port, index, EC_BUF_EMPTY);
    return wkc;
}
void p4_master_diagnose_fault(void) {
    if (report.state != P4_MASTER_FAULT || !report.opened ||
        report.fault_details_collected) return;
    report.fault_details_collected = true;
    const int64_t begin = esp_timer_get_time();
    for (unsigned i = 0; i < P4_MASTER_SLAVES; i++) {
        P4MasterSlave *slave = &report.slaves[i];
        uint8_t data[6] = {0};
        slave->fault_state_valid = false;
        slave->fault_al_state = slave->fault_al_status = 0;
        slave->fault_read_wkc = fault_al_read(slave->configured_address, data);
        if (slave->fault_read_wkc == 1) {
            slave->fault_al_state = get16(data);
            slave->fault_al_status = get16(data + 4);
            slave->fault_state_valid = true;
        }
    }
    report.fault_diagnostic_us = duration_us(esp_timer_get_time() - begin);
}
