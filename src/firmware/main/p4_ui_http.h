#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

/* Optional existing admin-key authentication for privileged maintenance APIs.
 * Normal GUI assets, WebSocket and session-bound GUI RPC do not require it. */
bool p4_ui_basic_authenticated(httpd_req_t *request);
bool p4_ui_same_origin(httpd_req_t *request);
bool p4_ui_observer_uri(const char *uri);
esp_err_t p4_ui_asset_response(httpd_req_t *request);
esp_err_t p4_ui_assets_start(void);
esp_err_t p4_ui_asset_handler(httpd_req_t *request);
