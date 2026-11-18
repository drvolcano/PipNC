#ifndef PIPNC_P4_FILES_H
#define PIPNC_P4_FILES_H
#include <stdbool.h>
#include <stddef.h>
#include "../../backend/diagnostic.h"
#include "cJSON.h"
#include "p4_storage_commit.h"

#define P4_FILES_SOURCE_MAX 524288U
#define P4_FILES_TOOLS_MAX 131072U
#define P4_FILES_NAME_MAX 96U
#define P4_FILES_LIST_MAX 256U

/* CPU0 single-owner API. Caller serializes ALL file operations and separately
 * authorizes mutations/excludes configuration, compilation and active motion.
 * No locks, mounting, fallback, RT calls or authority are provided here.
 * Uses p4_storage_sd_root(): NULL means no selected SD, never SPIFFS.
 * No API accepts paths or accesses Network.ini/Machine.ini.
 * Firmware must enable FAT long filenames (heap recommended), max length>=100
 * for the accepted basename plus transaction suffix. 8.3-only FAT is rejected.
 *
 * GCODE names are ASCII basenames <=96 bytes, beginning with a letter/digit,
 * using letters/digits/space/dot/underscore/hyphen, without '..', trailing space
 * or dot, and ending .nc/.ngc/.gcode (case insensitive). Text may be empty but
 * cannot contain NUL. Sources are stored byte-for-byte, never truncated.
 * List returns caller-owned [{name,size_bytes,recovery_required}], sorted by
 * name, at most256 entries. It includes interrupted transactions, even when
 * only <name>.bak/<name>.tmp remains. Unknown extensions are never listed.
 * Read returns malloc-owned NUL-terminated text + exact byte length.
 */
/* Set once before CPU0 file use. Reads/writes request at most 4 KiB per call and use
 * this optional hook between full blocks, after stdio has returned (no SDMMC
 * transaction held). The caller's whole-file lock remains held. NULL disables
 * cooperation for offline use; never set/change the hook concurrently. */
void p4_files_set_cooperate(void (*hook)(void));
bool p4_files_gcode_list(cJSON **out,PipNcDiagnostic *error);
bool p4_files_gcode_read(const char *name,char **text,size_t *length,PipNcDiagnostic *error);
bool p4_files_gcode_write(const char *name,const void *text,size_t length,PipNcDiagnostic *error);
bool p4_files_gcode_write_result(const char *name,const void *text,size_t length,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_files_gcode_delete(const char *name,PipNcDiagnostic *error);
bool p4_files_gcode_delete_result(const char *name,P4StorageCommit *commit,PipNcDiagnostic *error);

/* /Tools/T0001.json stores exactly one {number,name,diameter,
 * diameter_correction}; the number must match the fixed filename T0001..T9999.
 * /Tools/index.json contains only version:1, selected_tool:number|null,
 * revision and content_sha256 (64 lowercase hex), never tool data.
 * Read returns caller-owned {tools,selected_tool,revision}, numerically sorted,
 * with derived effective_diameter. Unknown/malformed files and duplicate IDs
 * are rejected. Per-tool JSON <=2KiB; index <=4KiB; aggregate remains <=128KiB.
 * Unmigrated Tools.json is read-only compatible; migration occurs ONLY in save
 * under the caller's quiet/no-job mutating file reservation. Reads never write.
 * Save requires the last read revision and exact four-field rows (<=200,
 * unique T1..9999, finite diameters); input is not modified/retained. It stages
 * a complete Tools.tmp directory, fsyncs/exactly reads every file and aggregates
 * it, swaps via Tools.bak, then verifies the committed result before removing
 * Tools.json. After verified commit, cleanup failure returns true with cleanup_required
 * in the result; the retained artifacts require explicit recovery.
 * The legacy revision alias is retained only while its canonical content hash
 * matches, preserving unchanged compiler/G41 document keys. Actual edits get
 * their new canonical content revision. Missing all stores means empty table.
 */
bool p4_files_tools_read(cJSON **out,PipNcDiagnostic *error);
bool p4_files_tools_write_result(const cJSON *tools,const cJSON *selected_tool,
    const char *expected_revision,cJSON **out,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_files_tools_write(const cJSON *tools,const cJSON *selected_tool,
    const char *expected_revision,cJSON **out,PipNcDiagnostic *error);

/* GCODE FAT file replacement: exclusive name.tmp, flush/fsync/exact readback, old->bak,
 * tmp->name, rollback on error. Existing tmp/bak blocks ordinary access rather
 * than silently selecting/promoting a version. Postcommit cleanup failure is
 * true+warning, with a retained backup blocking further ordinary access.
 * Power loss between renames is NOT power-fail atomic. Explicit recovery:
 * restore_backup=true requires missing current and valid backup, then renames
 * backup to current. false keeps a valid current and discards transaction files.
 * A tmp-only transaction cannot be auto-promoted; repair it externally.
 * Recovery validates the retained version before mutation. No automatic retry.
 */
bool p4_files_gcode_recover(const char *name,bool restore_backup,PipNcDiagnostic *error);
/* Same explicit recovery for the directory/legacy tool transaction. false
 * keeps valid Tools if present (even if stale Tools.json also remains), else
 * keeps valid Tools.json; true requires no current store and exactly one valid
 * backup. Neither path promotes Tools.tmp or merges two sets. Unknown files
 * are preserved and block automatic cleanup. FAT multi-rename is NOT atomic. */
bool p4_files_tools_recover(bool restore_backup,PipNcDiagnostic *error);

/* File service, CPU0. Serialize through the file transaction lock.
 * Refresh once after mount and upon explicit recovery. Read never touches SD. */
bool p4_files_tools_refresh(PipNcDiagnostic *error);
bool p4_files_tools_snapshot(cJSON **out,PipNcDiagnostic *error);
bool p4_files_tools_save(const cJSON *tools,const cJSON *selection,const char *revision,
                         cJSON **out,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_files_tools_restore(bool restore,PipNcDiagnostic *error);
#endif
