#pragma once
#include <stdint.h>

typedef enum {
    P4_UI_REASON_NONE,P4_UI_REASON_OOM,P4_UI_REASON_SERIALIZE,
    P4_UI_REASON_WRONG_FD,P4_UI_REASON_SOCKET_DEADLINE,P4_UI_REASON_SOCKET_SEND,
    P4_UI_REASON_SOCKET_OPTION,P4_UI_REASON_INPUT_FRAME,P4_UI_REASON_CLIENT_FREE
} P4UiDiagnosticReason;
typedef enum {P4_UI_MESSAGE_UNKNOWN,P4_UI_MESSAGE_STATE,P4_UI_MESSAGE_ACK,
              P4_UI_MESSAGE_ERROR,P4_UI_MESSAGE_RESULT} P4UiMessageKind;
typedef enum {P4_UI_ROLE_UNKNOWN,P4_UI_ROLE_OBSERVER,P4_UI_ROLE_OPERATOR} P4UiSessionRole;
typedef struct {
    uint32_t build_last_us,build_max_us,format_last_us,format_max_us,send_last_us,send_max_us;
    uint32_t pump_wake_last_us,pump_wake_max_us,pump_queue_last_us,pump_queue_max_us;
    uint32_t frames_sent,states_skipped,send_failures,failures,client_frees;
    int32_t last_error,last_failure_error;
    P4UiDiagnosticReason last_reason,last_failure_reason;
    uint32_t last_failure_sent_bytes,last_failure_total_bytes;
    int32_t last_failure_fd;
    P4UiMessageKind last_failure_kind;
    P4UiSessionRole last_failure_role;
} P4UiDiagnostics;
/* Bounded POD copy only; no tokens, allocations, heap walk or state changes.
 * Timings/counters saturate at UINT32_MAX; send_failures counts socket attempts.
 * Error codes are errno for socket failures, SDK result for input failures.
 * states_skipped counts snapshots dropped before any bytes entered TCP.
 * Failure bytes include the WS header and every positive SDK send result,
 * even a final write confirmed after the deadline. OPERATOR denotes only the
 * normal session role, never current native ownership. Unknown context uses
 * zero bytes, fd -1 and UNKNOWN enums; no tokens or payload are retained.
 * Client-free is a separate event and never erases the last failure cause. */
/* Pump wake is the actual producer-loop interval (first wake excluded).
 * Pump queue is the interval from before queue_work to callback entry; a
 * pending callback keeps its original timestamp. Both include scheduling. */
void p4_ui_diagnostics(P4UiDiagnostics *out);
