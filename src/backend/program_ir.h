#ifndef PIPNC_NATIVE_PROGRAM_IR_H
#define PIPNC_NATIVE_PROGRAM_IR_H
#include <stdbool.h>
#include <stddef.h>
#include <cjson/cJSON.h>
#include "diagnostic.h"

#define NATIVE_PROGRAM_IR_VERSION 1U
#define NATIVE_PROGRAM_IR_CALL_DEPTH 10U
enum {
    NATIVE_IR_LINE=1, NATIVE_IR_ARC, NATIVE_IR_DWELL, NATIVE_IR_SPINDLE,
    NATIVE_IR_COOLANT, NATIVE_IR_TOOL_SELECT, NATIVE_IR_TOOL_CHANGE,
    NATIVE_IR_COMPENSATION, NATIVE_IR_PROGRAM_STOP
};
typedef struct {
    unsigned kind,instruction_index,source_line,source_occurrence,source_count;
    unsigned source_call_count,source_calls[NATIVE_PROGRAM_IR_CALL_DEPTH];
    int plane,tool_number,compensation_mode;
    bool rapid,clockwise,enabled;
    double start[3],end[3],centre[3],sweep_radians;
    double feed_mm_min,seconds,rpm,radius_mm,blend_tolerance_mm;
} NativeProgramFrame;
typedef struct {
    unsigned version,instruction_count,motion_count,non_motion_count;
    int initial_tool;
    double preview_tool_diameter;
    double start[3],end[3],bounds_min[3],bounds_max[3],length_mm;
    char document_key[65];
} NativeProgramIRInfo;
typedef struct NativeProgramIR NativeProgramIR;

/* CPU0-only owning analytic compiler result, before any drawing/JSON preview.
 * Uses the SAME bounded parser/expander/G41/G42 correction as program_compile.
 * data has the original source/preview_tool_diameter/tool_number/tool_revision
 * fields. Caller may release all inputs after return. No motion or file I/O.
 * This still resolves the complete bounded source/compensation contour; it is
 * not an incremental parser and contains no trajectory/full motion plan.
 */
NativeProgramIR *native_program_ir_compile(const cJSON *data,const cJSON *tools,
    const cJSON *profile,char *error,size_t error_size);
/* Same owning IR/compiler with an explicit, cleared first-cause POD. */
NativeProgramIR *native_program_ir_compile_diagnostic(const cJSON *data,const cJSON *tools,
    const cJSON *profile,PipNcDiagnostic *diagnostic);
void native_program_ir_free(NativeProgramIR *ir);
bool native_program_ir_info(const NativeProgramIR *ir,NativeProgramIRInfo *out);
const char *native_program_ir_source(const NativeProgramIR *ir);
/* Optional compact original-style {source,preview:{document_key,bounds,...}}
 * metadata; no blocks/segments/plan and no invented whole-program ETA.
 * Caller owns JSON and releases it with cJSON_Delete. */
cJSON *native_program_ir_document(const NativeProgramIR *ir);
/* O(1), no allocation/mutation/yield. Zero-based index; instruction_index is
 * original one-based compiled index. Coordinates mm in program frame, F stays
 * mm/min, arc sweep is signed radians in RH XY/ZX/YZ planes17/18/19. NaN keeps
 * the legacy meaning of unspecified feed/rpm/preview diameter; consumers must
 * inspect kind/rapid and perform their existing native admission checks.
 */
bool native_program_ir_frame(const NativeProgramIR *ir,size_t index,NativeProgramFrame *out);
#endif
