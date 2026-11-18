#pragma once
#include "esp_http_server.h"
#include "p4_ui_diagnostics.h"

/* Public original Pi UI protocol; no HTTP login or second motion controller.
 * Same-origin/session/observer/ready/owner/epoch/lease guards still apply. */
esp_err_t p4_ui_start(httpd_handle_t server);
esp_err_t p4_ui_ws_pre_handshake(httpd_req_t *request);
esp_err_t p4_ui_ws_handler(httpd_req_t *request);
/* Called only by the existing serialized CPU0 HTTP bulk worker. */
esp_err_t p4_ui_rpc(httpd_req_t *request);
