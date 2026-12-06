idf_component_register(SRCS "p4_main.c" "p4_master.c" "p4_cyclic.c" "p4_benchmark.c" "p4_web.c" "p4_settings.c" "p4_storage.c" "p4_file_service.c"
  "p4_control.c" "p4_config.c" "p4_program.c" "p4_stream.c" "p4_plan_benchmark.c" "p4_shadow.c" "p4_files.c" "../../backend/programs.c"
  "p4_assets.c" "p4_hmi.c" "p4_ui_http.c" "p4_ui.c" "p4_ui_commands.c" "p4_ui_state.c" "p4_ui_queries.c" "p4_ui_program.c" "p4_hosted_cpu0.c"
  INCLUDE_DIRS "." "compat"
  REQUIRES soem esp_http_server esp_netif esp_event nvs_flash esp_wifi esp_wifi_remote esp_hosted
           esp_timer esp_driver_gptimer esp_system app_update bootloader_support json mbedtls
           fatfs sdmmc esp_driver_sdmmc esp_driver_gpio spiffs mdns)
# IDF also reads this file in script mode to discover component requirements.
# Asset generation belongs only to the real configure pass.
if(CMAKE_SCRIPT_MODE_FILE)
  return()
endif()
get_filename_component(P4_REPOSITORY "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
# Bound compiler frames on the MCU; large workspaces belong to its heap Ctx.
# Keep the limit source-scoped so existing SDK/RT task budgets stay independent.
set_property(SOURCE "${P4_REPOSITORY}/src/backend/programs.c" APPEND PROPERTY COMPILE_OPTIONS
  "-Wframe-larger-than=4096" "-Werror=frame-larger-than=4096" "-fstack-usage")
include("${P4_REPOSITORY}/tools/esp32-p4/hosted_cpu0_guard.cmake")
idf_component_get_property(P4_HOSTED_COMPONENT_DIR espressif__esp_hosted COMPONENT_DIR)
p4_hosted_cpu0_guard("${P4_HOSTED_COMPONENT_DIR}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE P4_HOSTED_CPU0_ABI_VERIFIED=21211)
set(P4_ASSETS_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ui-assets")
idf_build_get_property(P4_ASSETS_PYTHON PYTHON)
idf_build_get_property(P4_ASSETS_VERSION PROJECT_VER)
set(P4_PREVIEW_ROOT "${P4_REPOSITORY}/tools/browser-preview")
set(P4_PREVIEW_MBEDTLS "${P4_REPOSITORY}/.local/esp-idf/components/mbedtls/mbedtls")
file(GLOB_RECURSE P4_PREVIEW_HEADERS CONFIGURE_DEPENDS
  "${P4_PREVIEW_ROOT}/*.h" "${P4_PREVIEW_MBEDTLS}/include/*.h"
  "${P4_PREVIEW_MBEDTLS}/library/*.h")
set(P4_PREVIEW_INPUTS ${P4_PREVIEW_HEADERS}
  "${P4_PREVIEW_ROOT}/build.py" "${P4_PREVIEW_ROOT}/preview.c"
  "${P4_PREVIEW_ROOT}/THIRD-PARTY-NOTICES.txt"
  "${P4_REPOSITORY}/src/backend/programs.c" "${P4_REPOSITORY}/src/backend/programs.h"
  "${P4_REPOSITORY}/src/backend/program_ir.h"
  "${P4_REPOSITORY}/src/backend/diagnostic.h" "${P4_REPOSITORY}/src/backend/diagnostic_json.h"
  "${P4_REPOSITORY}/.local/esp-idf/components/json/cJSON/cJSON.c"
  "${P4_REPOSITORY}/.local/esp-idf/components/json/cJSON/cJSON.h"
  "${P4_PREVIEW_MBEDTLS}/library/sha256.c"
  "${P4_PREVIEW_MBEDTLS}/library/platform_util.c")
execute_process(COMMAND "${P4_ASSETS_PYTHON}" "${P4_PREVIEW_ROOT}/build.py"
  RESULT_VARIABLE P4_PREVIEW_RESULT ERROR_VARIABLE P4_PREVIEW_ERROR OUTPUT_QUIET)
if(NOT P4_PREVIEW_RESULT EQUAL 0)
  message(FATAL_ERROR "PipNC browser preview build failed: ${P4_PREVIEW_ERROR}")
endif()
file(GLOB_RECURSE P4_FRONTEND_INPUTS CONFIGURE_DEPENDS "${P4_REPOSITORY}/src/frontend/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${P4_FRONTEND_INPUTS} ${P4_PREVIEW_INPUTS} "${CMAKE_CURRENT_SOURCE_DIR}/p4_hmi_layout.def" "${P4_REPOSITORY}/tools/esp32-p4/assets.py")
execute_process(COMMAND "${P4_ASSETS_PYTHON}" "${P4_REPOSITORY}/tools/esp32-p4/assets.py"
  --frontend "${P4_REPOSITORY}/src/frontend" --output "${P4_ASSETS_OUTPUT}"
  --generated "${P4_REPOSITORY}/build/browser-preview" --version "${P4_ASSETS_VERSION}"
  RESULT_VARIABLE P4_ASSETS_RESULT ERROR_VARIABLE P4_ASSETS_ERROR OUTPUT_QUIET)
if(NOT P4_ASSETS_RESULT EQUAL 0)
  message(FATAL_ERROR "PipNC GUI asset generation failed: ${P4_ASSETS_ERROR}")
endif()
target_include_directories(${COMPONENT_LIB} PRIVATE "${P4_ASSETS_OUTPUT}")
target_add_binary_data(${COMPONENT_LIB} "${P4_ASSETS_OUTPUT}/pipnc_assets.bin"
                       BINARY RENAME_TO pipnc_assets_bin)
