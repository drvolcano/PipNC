#ifndef PIPNC_P4_STREAM_H
#define PIPNC_P4_STREAM_H
/* Bounded rolling lookahead. No SDK, files, allocation or clock in CPU1.
 * The source is immutable for the entire lifetime, including after STOP until
 * the producer has acknowledged cancellation. get_segment runs on CPU0 only.
 * Callers allocate size() bytes, suitably aligned for max_align_t, on CPU0.
 * One CPU0 producer and one CPU1 executor; no concurrent calls on either side.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "p4_messages.h"
#include "../../backend/ethercat/trajectory.h"

#define P4_STREAM_WINDOW_SEGMENTS 64U
typedef struct P4Stream P4Stream;
typedef enum { P4_STREAM_LIMIT_NONE,P4_STREAM_LIMIT_FEED,P4_STREAM_LIMIT_AXIS_SPEED,P4_STREAM_LIMIT_CURVATURE,P4_STREAM_LIMIT_UNKNOWN } P4StreamLimit;
typedef bool (*P4StreamGetSegment)(void *context,unsigned global_motion_index,TrajectorySegment *out);
typedef struct {
    uint64_t id,epoch,limits_revision;
    unsigned motion_count;
    TrajectoryConfig config;
    double acceleration,deceleration,override_percent;
    uint64_t override_revision;
    P4StreamGetSegment get_segment;void *source;
} P4StreamConfig;
typedef struct {
    uint64_t id,epoch,limits_revision,generation,published_generation,acknowledged_generation;
    bool preflight_complete,ready,active,ever_started,paused,finished,fault,cancelled;
    bool producer_busy,producer_done,at_boundary,boundary_ready,boundary_wait,boundary_hold;
    bool total_known,override_preparing,can_override;
    unsigned motion_count,source_index,source_line,piece_index,boundary,quiet,windows_consumed;
    int kind,plane;
    double accel,decel,velocity,elapsed,progress,piece_s,total,buffered_seconds;
    double requested_feed,effective_feed_cap;
    double target[3],ff[3],output[3],actual[3],following[3];
    TrajectoryQuality quality[3];uint64_t quality_invalid;double endpoint_error,closure;
    uint64_t override_revision,override_applied_revision;
    double override_requested_percent,override_percent;
    P4Message error;P4StreamLimit limit_reason;int fault_axis;
} P4StreamSnapshot;

size_t p4_stream_size(void);
size_t p4_stream_alignment(void);
/* Initialize only quiescent storage. The returned pointer borrows source.
 * Entire analytic geometry, blends and the original 100% density certificate
 * are checked incrementally before ready. Feed profiles are rolling horizons.
 */
P4Stream *p4_stream_init(void *memory,size_t bytes,const P4StreamConfig *config);
bool p4_stream_binding_matches(const P4Stream *stream,uint64_t id,uint64_t epoch,
                               uint64_t limits_revision,const TrajectoryConfig *config);
bool p4_stream_start_matches(const P4Stream *stream,const double actual[3]);
/* Cached source start, no source callback. The outer count-frame controller
 * preserves its independent two-count admission check before any AUX event;
 * start_matches keeps the original trajectory geometric-start semantics. */
bool p4_stream_start_position(const P4Stream *stream,double position[3]);
/* CPU0: bounded <=32 fixed-cost items; -1 failed/cancelled, 0 work remains,
 * 1 initial window ready (later calls keep preparing replenishment).
 * No CPU0 accesses to live execution headers. Publication is release/acquire.
 */
int p4_stream_prepare_step(P4Stream *stream,unsigned budget);
/* Normal EOF can make producer_done true while CPU1 still executes. Free only
 * after the outer CPU1 detach AND producer_done; this flag alone is no detach. */
bool p4_stream_producer_done(const P4Stream *stream);
/* CPU1 only. Start does not grant drive/owner/reference/lease permissions;
 * the existing controller must still enforce every outer safety guard.
 */
int p4_stream_start(P4Stream *stream,uint64_t id,const double actual[3]);
int p4_stream_step(P4Stream *stream,const double actual[3],double dt,bool ready);
void p4_stream_request_pause(P4Stream *stream,bool pause);
void p4_stream_set_boundary(P4Stream *stream,unsigned next_event_boundary,bool hold);
/* Only before start or at a confirmed operator pause, never at a reached event
 * barrier. Rebuild is CPU0; CPU1 remains stopped until explicit later resume.
 * Source F and rapid caps are immutable. revision is a strict safe integer.
 */
int p4_stream_override(P4Stream *stream,uint64_t id,uint64_t epoch,uint64_t limits_revision,
                       uint64_t revision,double percent);
void p4_stream_abort(P4Stream *stream,P4Message reason); /* CPU1, outputs0. */
/* Either CPU: invalidate publication immediately. CPU1 step/abort acknowledges
 * it; outer lifetime management must wait producer_done before freeing memory.
 * No cancellation or late publication can restart the same instance.
 */
void p4_stream_cancel(P4Stream *stream);
/* CPU1, or CPU0 exclusively BEFORE attachment/AFTER confirmed CPU1 detach. */
void p4_stream_snapshot(const P4Stream *stream,P4StreamSnapshot *out);
#endif
