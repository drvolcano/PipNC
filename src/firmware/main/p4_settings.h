#ifndef PIPNC_P4_SETTINGS_H
#define PIPNC_P4_SETTINGS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../../backend/diagnostic.h"
#define P4_SETTINGS_MAX_BYTES 4096U
#define P4_SETTINGS_HAS_MODE UINT32_C(1)
#define P4_SETTINGS_HAS_SSID UINT32_C(2)
#define P4_SETTINGS_HAS_PASSWORD UINT32_C(4)
#define P4_SETTINGS_HAS_ADMIN_KEY UINT32_C(8)
#define P4_SETTINGS_HAS_HOSTNAME UINT32_C(16)
typedef enum { P4_SETTINGS_MODE_UNSET=0,P4_SETTINGS_STATION,P4_SETTINGS_AP } P4SettingsMode;
typedef enum { P4_SETTINGS_UNSET=0,P4_SETTINGS_VALID,P4_SETTINGS_INVALID } P4SettingsStatus;
typedef struct {
    P4SettingsMode mode;
    P4SettingsStatus status;
    uint32_t present_keys;
    char ssid[33],password[65],admin_key[49],hostname[64];
} P4Settings;
/* Pure, bounded parser: no SDK, file access, allocation, logs or credentials in
 * diagnostics. The optional diagnostic out is initialized by every operation.
 * File length excludes a C terminator; any NUL within length is invalid.
 * UTF-8, LF/CRLF and a single initial UTF-8 BOM are supported. Section/key names
 * are exactly [wifi] mode/ssid/password, [web] admin_key and [network] hostname. Duplicate sections
 * or keys are invalid. Only whole-line # and ; comments exist.
 * Unquoted outer spaces/tabs are INI syntax; use double quotes to preserve them.
 * A quote inside a quoted value is doubled (""). Backslashes are always literal.
 * wifi.mode, nonempty wifi.ssid (station AND AP), and network.hostname are
 * mandatory. No compiled network-name/hostname fallback exists in this parser.
 * Empty/missing password is explicitly representable;
 * a nonempty one must be 8..63 bytes or exactly 64 hex digits. Missing/empty
 * admin_key is representable for a caller-generated volatile fallback, never
 * generated or persisted by this parser. Nonempty admin_key is 48 lower hex.
 * The required hostname must be one
 * ASCII DNS label of 1..63 alphanumeric/hyphen bytes, with no leading/trailing
 * hyphen. Accepted letter case is preserved; no .local suffix or normalization.
 * On any failure, *out is cleared except status=INVALID. No previous credentials
 * or partially parsed fields survive. The caller decides file/load policy.
 */
bool p4_settings_parse(P4Settings *out,const void *data,size_t length,PipNcDiagnostic *error);

#define P4_MACHINE_HAS_RUN_CURRENT UINT32_C(1)
#define P4_MACHINE_HAS_HOLD_CURRENT UINT32_C(2)
#define P4_MACHINE_HAS_SUPPLY_VOLTAGE UINT32_C(4)
#define P4_MACHINE_HAS_FULL_STEPS UINT32_C(8)
/* Axis sections are explicit: no motion/home values are inferred on load. */
#define P4_AXIS_REQUIRED_KEYS ((UINT32_C(1)<<22)-1U)
typedef struct {
    uint32_t present_keys;
    double mm_per_rev,max_speed,acceleration,deceleration,acceleration_cap,deceleration_cap;
    double kv,max_error,tolerance,path_kv,path_deadband,path_tolerance;
    double min_mm,max_mm,home_seek_mm_s,home_release_mm_s,home_acceleration;
    double home_search_mm,home_release_mm,home_mm;
    int home_seek_sign;
    unsigned home_debounce;
    /* Derived calibration and inward-quantized hard bounds; source mm above
     * remain unchanged for serialization/UI. Counter mode64/fullsteps200/range1. */
    uint32_t counts_per_mm;
    int64_t min_count,max_count,home_count;
    double velocity_full_scale_mm_s;
} P4AxisSettings;
typedef struct {
    bool present;
    uint32_t present_keys;
    double requested_mm[3];
    int64_t count[3];
} P4PositionSettings;
typedef struct {
    bool present,limits_enabled,z_guard;
    uint32_t present_keys;
    uint8_t selected[3],min_slot[3],max_slot[3];
    int64_t offset_count[3],min_count[3],max_count[3];
} P4WorkspaceSettings;
typedef struct {
    P4SettingsStatus status;
    uint32_t present_keys;
    uint16_t run_current_ma,hold_current_ma,supply_voltage_mv,full_steps_per_rev;
    uint8_t motion_present;
    bool motion_config_valid;
    P4AxisSettings axis[3];
    P4PositionSettings position[6];
    P4WorkspaceSettings workspace;
} P4MachineSettings;
/* Machine.ini, exactly one [drive] section, shared by all three current drives.
 * Optional keys/defaults: run_current_ma=4200 (1..4200), hold_current_ma=2100
 * (0..run), supply_voltage_mv=48000 (8000..50000), full_steps_per_rev=200
 * (only 200 is currently supported). Missing values use these fixed defaults;
 * cross-field limits still apply, never clamp a hold current to a new run value.
 * Nonempty input with [drive] is mandatory; [drive] alone explicitly selects
 * defaults. Integers are ASCII decimal only, no sign/exponent/fraction/suffix.
 * The same bounded UTF-8/quote/comment/NUL/CRLF rules apply as Network.ini.
 * Microstep mode is NOT an input: current startup has no such writable setting.
 * Optional [axis.X/Y/Z] sections each require all22 explicit primitive fields
 * listed in P4AxisSettings. Missing sections remain disabled (motion_present
 * records their presence); motion_config_valid is true only for completeXYZ.
 * Calibration must produce integral counts/mm from200*64/mm_per_rev; range1
 * fullscale is10*mm_per_rev. Bounds ceil(min)/floor(max) inward; requested mm
 * never change. Native ceilings: speed100, A/Dcaps250(X/Y)/125(Z).
 * Optional [workspace] requires all11 named selectors/flags when present.
 * Optional [position.A..F] requires x_mm/y_mm/z_mm, stored independently of
 * actual machine position. Slot requested mm persist unchanged, nearest count
 * is separate; selected Min/Max use directional inward rounding instead.
 * Equal non-grid Min/Max cannot be represented and are rejected, not shifted.
 * Positions/workspace require completeXYZ and references to existing slots.
 * A failed parse clears all output except status=INVALID; diagnostic numeric
 * observations are nonsecret machine values, never complete input lines.
 */
bool p4_machine_settings_parse(P4MachineSettings *out,const void *data,size_t length,PipNcDiagnostic *error);
/* File layout marker only, never a runtime setting: legacy files have no
 * [machine] header; version=2 requires a separate POS.ini and forbids embedded
 * POS sections. The ordinary aggregate parser/serializer remain compatible. */
bool p4_machine_settings_parse_file(P4MachineSettings *out,bool *split,const void *data,size_t length,
                                    PipNcDiagnostic *error);
/* Strict POS.ini: mandatory [pos] version=1 + sections mask (0..127), optional complete [workspace]
 * and [position.A..F]. Mask0 explicitly represents empty POS; all declared sections must exist,
 * so truncation cannot silently discard trailing slots. Merge
 * into base machine calibration, then validate/derive the whole aggregate.
 * No stored requested-mm value is replaced by its quantized count. */
bool p4_pos_settings_parse(P4MachineSettings *out,const P4MachineSettings *base,const void *data,size_t length,
                            PipNcDiagnostic *error);
bool p4_machine_settings_valid(const P4MachineSettings *settings);
/* Recompute only derived counts/calibration from explicitly supplied source
 * fields. On failure the caller's candidate stays unchanged. */
bool p4_machine_settings_rederive(P4MachineSettings *settings,PipNcDiagnostic *error);
/* Canonical nonsecret INI. Emits all known source values (%.17g), preserving
 * requested slot/mm values, never replacing them with derived rounded counts.
 * Failure clears output[0]; capacity must include the NUL (4097 suffices).
 * A pure roundtrip revalidation rejects inconsistent/forged structs. */
bool p4_machine_settings_serialize(const P4MachineSettings *settings,char *output,size_t capacity,
                                    PipNcDiagnostic *error);
/* Compares source drive and axis settings independently of POS and derived values. */
bool p4_machine_settings_core_equal(const P4MachineSettings *a,const P4MachineSettings *b);
bool p4_machine_settings_serialize_core(const P4MachineSettings *settings,char *output,size_t capacity,
                                        PipNcDiagnostic *error);
bool p4_pos_settings_serialize(const P4MachineSettings *settings,char *output,size_t capacity,
                               PipNcDiagnostic *error);
#endif
