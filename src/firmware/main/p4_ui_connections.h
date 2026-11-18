#pragma once
#include <stdbool.h>
#include <stdint.h>

#define P4_UI_CONNECTION_LIMIT 4U
#define P4_UI_CONNECTION_IP_BYTES 46U
#define P4_UI_CONNECTION_AGENT_BYTES 121U
typedef struct {
    uint32_t id,generation,requested_ui_version;
    char ip[P4_UI_CONNECTION_IP_BYTES],user_agent[P4_UI_CONNECTION_AGENT_BYTES],view[8];
    bool observer,owns_control,ready,ui_version_mismatch;
    uint64_t heartbeat_us,pending_sequence,pending_since_us,ack_sequence,ack_us;
} P4UiConnection;
typedef struct {uint32_t count;P4UiConnection entries[P4_UI_CONNECTION_LIMIT];} P4UiConnections;

/* CPU0-only bounded snapshot of active GUI WebSockets, not LAN discovery.
 * IP/agent are captured once at handshake, with no DNS. Non-ASCII/control
 * agent bytes are rendered as '?' to keep the WS text valid and bounded.
 * Public IDs are boot-lifetime monotone; no fd, HTTP/native token or credential
 * is copied. Native ownership is read outside ui_lock and connection-bound
 * again before publication. No allocation, task/lease change or RT access. */
void p4_ui_connections_snapshot(P4UiConnections *out);
