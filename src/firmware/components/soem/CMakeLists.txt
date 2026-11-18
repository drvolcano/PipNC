get_filename_component(PIPNC_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(SOEM_ROOT "${PIPNC_ROOT}/.local/SOEM")
if(NOT EXISTS "${SOEM_ROOT}/soem/ethercatmain.c")
  message(FATAL_ERROR "Run tools/esp32-p4/setup.sh first (pinned SOEM source missing).")
endif()
file(GLOB SOEM_SOURCES "${SOEM_ROOT}/soem/*.c")
idf_component_register(SRCS ${SOEM_SOURCES} "port/osal.c" "port/nicdrv.c" "port/p4_ethernet.c"
  INCLUDE_DIRS "port" "${SOEM_ROOT}/soem" "${SOEM_ROOT}/osal"
  REQUIRES esp_eth esp_timer esp_event esp_hw_support freertos)
# Third-party v1.4.0 has packed-member accesses and intentionally unused arguments.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-address-of-packed-member -Wno-unused-parameter)
