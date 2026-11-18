# Fail closed before compiling the application OS-table adapter. This checks
# only the pinned component; it never modifies managed components or the SDK.
function(p4_hosted_cpu0_guard component_dir)
    if(NOT EXISTS "${component_dir}/idf_component.yml")
        message(FATAL_ERROR "ESP-Hosted component manifest missing")
    endif()
    file(STRINGS "${component_dir}/idf_component.yml" p4_hosted_version REGEX "^version:")
    if(NOT p4_hosted_version STREQUAL "version: 2.12.11")
        message(FATAL_ERROR "Hosted CPU0 adapter requires exact ESP-Hosted 2.12.11")
    endif()
    set(p4_hosted_files
        "host/esp_hosted_os_abstraction.h"
        "host/port/esp/freertos/src/port_esp_hosted_host_os.c"
        "host/port/esp/freertos/src/port_esp_hosted_host_init.c")
    set(p4_hosted_hashes
        "13ffd0f11a6c1d89f7fd2cab1f3cf6308a491e03968366915a9f7d18ed245c75"
        "a64de9aa2032d37a0e6d6fa928f05979375642ab5e3a510e2dc1c7367606af77"
        "232225d570d8c9546b11030d515f7e1b9aa92688d8493d0f6d0e1c54a9c8a618")
    foreach(p4_hosted_i RANGE 0 2)
        list(GET p4_hosted_files ${p4_hosted_i} p4_hosted_file)
        list(GET p4_hosted_hashes ${p4_hosted_i} p4_hosted_expected)
        if(NOT EXISTS "${component_dir}/${p4_hosted_file}")
            message(FATAL_ERROR "Hosted CPU0 ABI source missing: ${p4_hosted_file}")
        endif()
        file(SHA256 "${component_dir}/${p4_hosted_file}" p4_hosted_actual)
        if(NOT p4_hosted_actual STREQUAL p4_hosted_expected)
            message(FATAL_ERROR "Hosted CPU0 ABI source changed: ${p4_hosted_file}; review before enabling")
        endif()
    endforeach()
endfunction()
