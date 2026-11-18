#pragma once
/* CPU0 wrapper; the SDK-free serializer is shared with browser WASM. */
#include "../../backend/diagnostic_json.h"
static inline cJSON *p4_diagnostic_json(PipNcDiagnostic diagnostic){return pipnc_diagnostic_json(&diagnostic);}
