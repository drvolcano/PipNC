#pragma once
/* Compatibility boundary for the unchanged portable Pi kernel's symbolic
 * reasons. P4-owned control/lifecycle paths use numeric messages directly.
 * Unknown portable reasons become UNKNOWN; source text never crosses the P4
 * message contract. Called only at a portable result boundary. */
#include "p4_messages.h"
#include <string.h>
static inline P4Message p4_message_from_portable(const char *reason){
    if(!reason||!*reason)return p4_message(P4_MSG_NONE);
    if(!strcmp(reason,"acceleration-limit"))return p4_message(P4_MSG_CONTROL_ACCELERATION_LIMIT);
    if(!strcmp(reason,"busy"))return p4_message(P4_MSG_CONTROL_BUSY);
    if(!strcmp(reason,"cusp"))return p4_message(P4_MSG_CONTROL_CUSP);
    if(!strcmp(reason,"cycle-gap"))return p4_message(P4_MSG_CONTROL_CYCLE_GAP);
    if(!strcmp(reason,"discontinuous"))return p4_message(P4_MSG_CONTROL_DISCONTINUOUS);
    if(!strcmp(reason,"drive"))return p4_message(P4_MSG_CONTROL_DRIVE);
    if(!strcmp(reason,"event-aux"))return p4_message(P4_MSG_CONTROL_EVENT_AUX);
    if(!strcmp(reason,"event-boundary"))return p4_message(P4_MSG_CONTROL_EVENT_BOUNDARY);
    if(!strcmp(reason,"event-busy"))return p4_message(P4_MSG_CONTROL_EVENT_BUSY);
    if(!strcmp(reason,"event-dwell"))return p4_message(P4_MSG_CONTROL_EVENT_DWELL);
    if(!strcmp(reason,"event-incomplete"))return p4_message(P4_MSG_CONTROL_EVENT_INCOMPLETE);
    if(!strcmp(reason,"event-invalid"))return p4_message(P4_MSG_CONTROL_EVENT_INVALID);
    if(!strcmp(reason,"event-nonce"))return p4_message(P4_MSG_CONTROL_EVENT_NONCE);
    if(!strcmp(reason,"event-order"))return p4_message(P4_MSG_CONTROL_EVENT_ORDER);
    if(!strcmp(reason,"event-run"))return p4_message(P4_MSG_CONTROL_EVENT_RUN);
    if(!strcmp(reason,"feedback"))return p4_message(P4_MSG_CONTROL_FEEDBACK);
    if(!strcmp(reason,"following-error"))return p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR);
    if(!strcmp(reason,"foreign-motion"))return p4_message(P4_MSG_CONTROL_FOREIGN_MOTION);
    if(!strcmp(reason,"foreign-reference"))return p4_message(P4_MSG_CONTROL_FOREIGN_REFERENCE);
    if(!strcmp(reason,"geometry"))return p4_message(P4_MSG_CONTROL_GEOMETRY);
    if(!strcmp(reason,"motion"))return p4_message(P4_MSG_CONTROL_MOTION);
    if(!strcmp(reason,"motion-invalid"))return p4_message(P4_MSG_CONTROL_MOTION_INVALID);
    if(!strcmp(reason,"override-busy"))return p4_message(P4_MSG_CONTROL_OVERRIDE_BUSY);
    if(!strcmp(reason,"override-event-wait"))return p4_message(P4_MSG_CONTROL_OVERRIDE_EVENT_WAIT);
    if(!strcmp(reason,"override-geometry"))return p4_message(P4_MSG_CONTROL_OVERRIDE_GEOMETRY);
    if(!strcmp(reason,"override-id"))return p4_message(P4_MSG_CONTROL_OVERRIDE_ID);
    if(!strcmp(reason,"override-pause-required"))return p4_message(P4_MSG_CONTROL_OVERRIDE_PAUSE_REQUIRED);
    if(!strcmp(reason,"override-range"))return p4_message(P4_MSG_CONTROL_OVERRIDE_RANGE);
    if(!strcmp(reason,"override-state"))return p4_message(P4_MSG_CONTROL_OVERRIDE_STATE);
    if(!strcmp(reason,"phase-timeout"))return p4_message(P4_MSG_CONTROL_PHASE_TIMEOUT);
    if(!strcmp(reason,"release-travel"))return p4_message(P4_MSG_CONTROL_RELEASE_TRAVEL);
    if(!strcmp(reason,"seek-travel"))return p4_message(P4_MSG_CONTROL_SEEK_TRAVEL);
    if(!strcmp(reason,"soft-limit"))return p4_message(P4_MSG_CONTROL_SOFT_LIMIT);
    if(!strcmp(reason,"speed-limit"))return p4_message(P4_MSG_CONTROL_SPEED_LIMIT);
    if(!strcmp(reason,"start-mismatch"))return p4_message(P4_MSG_CONTROL_START_MISMATCH);
    if(!strcmp(reason,"stream-cancelled"))return p4_message(P4_MSG_CONTROL_STREAM_CANCELLED);
    if(!strcmp(reason,"stream-fault"))return p4_message(P4_MSG_CONTROL_STREAM_FAULT);
    if(!strcmp(reason,"unstable-press"))return p4_message(P4_MSG_CONTROL_UNSTABLE_PRESS);
    if(!strcmp(reason,"unstable-release"))return p4_message(P4_MSG_CONTROL_UNSTABLE_RELEASE);
    if(!strcmp(reason,"upload-incomplete"))return p4_message(P4_MSG_CONTROL_UPLOAD_INCOMPLETE);
    if(!strcmp(reason,"upload-order"))return p4_message(P4_MSG_CONTROL_UPLOAD_ORDER);
    if(!strcmp(reason,"wrong-direction"))return p4_message(P4_MSG_CONTROL_WRONG_DIRECTION);
    if(!strcmp(reason,"external-stop"))return p4_message(P4_MSG_CONTROL_EXTERNAL_STOP);
    if(!strcmp(reason,"segment-density"))return p4_message(P4_MSG_STREAM_SEGMENT_DENSITY);
    return p4_message(P4_MSG_UNKNOWN);
}
