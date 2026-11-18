#ifndef PIPNC_P4_STORAGE_H
#define PIPNC_P4_STORAGE_H

#include <stdbool.h>
#include <stddef.h>

#include "p4_settings.h"
#include "p4_storage_commit.h"

/* Boot-only: call once, before starting Wi-Fi or the EtherCAT worker.
 * Mounts the Waveshare SD card without formatting and reads Network.ini only.
 * If SD cannot mount, tries the existing SPIFFS partition "reserved" without
 * formatting. A mounted SD card always takes precedence, including file errors.
 * The chosen filesystem also supplies Machine.ini/POS.ini; files are never mixed
 * between volumes and Settings.ini is not a compatibility fallback.
 * Boot loading creates/modifies no file. The SDK FAT mount itself is not write-protected.
 * Successful mounts remain available; this module never deinitializes the shared
 * SDMMC host. No remount is performed by runtime file operations.
 *
 * source receives the selected fixed pathname, also on file/parse errors, or an
 * empty string if no filesystem mounted. The diagnostic out is optional and explicitly initialized per operation.
 * Diagnostics never
 * contain file contents. On failure all settings are cleared, status INVALID.
 */
bool p4_storage_load(P4Settings *out, char *source, size_t source_size,
                     PipNcDiagnostic *error);

/* Classifies the preceding network-load failure only: fopen ENOENT, or both
 * filesystems unavailable at mount (ESP_FAIL/TIMEOUT/NOT_FOUND). No card-detect
 * GPIO exists: an unavailable/unresponsive card is not proven physically absent.
 * Initial GPIO/LDO failures and all other mount errors, especially NO_MEM, do
 * not count as missing. A missing/unavailable Network.ini
 * may permit a caller's explicitly unauthenticated/read-only provisioning AP;
 * malformed input, read/close errors, allocation failure and bad API arguments
 * never count as missing. It grants no master or web-write permission. */
bool p4_storage_network_missing(void);
/* Replace the validated SD network file, preserving its admin key and an
 * omitted WLAN password. On success update the shadow with the parsed result.
 * Current Wi-Fi and credentials in use are untouched. */
bool p4_storage_save_network(P4Settings *expected,P4SettingsMode mode,const char *ssid,
                             const char *hostname,const char *password,
                             P4StorageCommit *commit,PipNcDiagnostic *error);
/* Selected mounted SD only; NULL for SPIFFS/unavailable. Never mounts itself. */
const char *p4_storage_sd_root(void);

/* Call once after p4_storage_load(), before starting the master. Reads the
 * aggregate from Machine.ini and POS.ini on the same already mounted volume.
 * Version2 requires POS; unmarked legacy may supply embedded/empty POS. If both
 * legacy and POS exist, their source values must match exactly. Missing/bad POS
 * never clears an existing selection or falls back to legacy. No write/remount.
 * A missing/invalid configuration must block master start, but this
 * function never changes the separately loaded network settings. Failure clears
 * *out except status INVALID; diagnostics follow the same contract as above. */
bool p4_storage_load_machine(P4MachineSettings *out, char *source, size_t source_size,
                             PipNcDiagnostic *error);
/* Explicit boot migration, BEFORE starting workers/master. Loads remain
 * read-only. Legacy Machine POS (including absent workspace/slots) is first
 * committed/read-back in POS.ini, then Machine.ini becomes version=2/core-only.
 * Identical duplicates are accepted; conflicts/bad POS/artifacts fail closed.
 * Current split files are just validated. No volume mixing/formatting. Only
 * selected SD can be migrated. FAT is not power-loss atomic across two files;
 * existing backup recovery remains explicit. On false, *out stays unchanged. */
bool p4_storage_migrate_pos(P4MachineSettings *out,PipNcDiagnostic *error);
/* Same caller authority/exclusion as save_machine. Changes POS.ini only;
 * requires completed migration and identical machine parameters. Source mm,
 * selector and presence values are retained, never replaced by count values. */
bool p4_storage_save_pos_result(const P4MachineSettings *candidate,P4MachineSettings *out,
                         P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_storage_save_pos(const P4MachineSettings *candidate,P4MachineSettings *out,
                         PipNcDiagnostic *error);
/* POS.tmp/POS.bak block migration (also split layout) and all saves. There is
 * deliberately no POS recovery web action yet: with the master closed, inspect
 * and restore/discard these files manually on SD. Machine recovery never
 * changes/promotes POS files or substitutes empty POS for missing/invalid data.
 * A committed POS whose backup cleanup fails is reported as success+warning;
 * its backup is retained and further saves/next boot admission are blocked. */

/* Authenticated caller MUST hold configuration/update exclusion, either with
 * the master fully closed or with independently monitored stationary REF/HOLD,
 * DO0, no attached job and continued lease/guard checks on CPU1. This grants no authority and never enables or
 * reconfigures motion. Saves only on the selected mounted SD (not SPIFFS), and
 * never writes Network.ini. Input is validated and canonicalized before any
 * mutation. Only the drive/axis core is written to version2 Machine.ini;
 * existing POS.ini is kept byte-for-byte and revalidated against new scales.
 * Embedded supplied POS, if present, must match the stored POS. Only a fresh
 * explicit save with BOTH final files ENOENT and no artifacts may initialize
 * POS first. Machine.tmp is exclusive; an existing Machine.bak blocks saving.
 * FAT cannot overwrite by rename: old->bak, tmp->ini, rollback on failure.
 * A power cut between those renames can leave only Machine.bak; no automatic
 * promotion occurs. Missing Machine.ini must block motion until repaired.
 * *out is changed ONLY after a successful commit. A post-commit backup-cleanup
 * failure returns true with a structured cleanup receipt; the new INI is committed and
 * the backup remains preserved. All false returns leave *out unchanged.
 */
bool p4_storage_save_machine_result(const void *data,size_t length,P4MachineSettings *out,
                              P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_storage_save_machine(const void *data, size_t length, P4MachineSettings *out,
                              PipNcDiagnostic *error);

typedef struct {
    bool exists,regular,read_ok,valid;
    int stat_result,stat_errno,io_errno;
    uint64_t size_bytes;
    PipNcDiagnostic error;
} P4MachineFileStatus;
typedef struct {
    bool selected_sd,recovery_required,can_keep_current,can_restore_backup;
    P4MachineFileStatus ini,tmp,bak;
} P4StorageMachineStatus;
/* Serialized CPU0 read-only diagnostic, selected SD only. Probes exactly
 * Machine.ini/Machine.tmp/Machine.bak, bounded4097-byte reads. No file contents,
 * network data, mount/reload or mutation. stat_result/errno are captured
 * immediately and verbatim (including a failed stat with errno0). A successful
 * diagnostic can contain per-file I/O/parse failures; callers inspect fields.
 */
bool p4_storage_machine_status(P4StorageMachineStatus *out,PipNcDiagnostic *error);
/* Authenticated/exclusive caller MUST have the master fully closed (no HOLD
 * exception). Explicit restore_backup=false keeps
 * a valid current INI and discards .tmp/.bak; true requires current ENOENT and a
 * valid backup and renames it to the current name. Never promotes .tmp, never
 * overwrites an existing current file, never touches Network.ini. Existing bad
 * types or unknown stat failures block recovery. Recovered settings are copied
 * to *out only on success; no controller reload/enable is performed here.
 * FAT/power loss is not atomic. A failed cleanup can leave the current file
 * already restored and/or one artifact removed; diagnostics explain that state.
 */
bool p4_storage_machine_recover(bool restore_backup,P4MachineSettings *out,PipNcDiagnostic *error);

#endif
