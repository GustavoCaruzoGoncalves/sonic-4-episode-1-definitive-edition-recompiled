# PerfOverlay.cmake -- the performance overlay shared by the three runtimes.
# See docs/PERFORMANCE_OVERLAY.md.
#
#   sonic4_perf_overlay(<target>)   adds it to a target that has the Vulkan and
#                                   stb_truetype headers
set(SONIC4_PERF_OVERLAY_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_perf_overlay target)
    target_sources(${target} PRIVATE
        "${SONIC4_PERF_OVERLAY_DIR}/perf_panel.c"
        "${SONIC4_PERF_OVERLAY_DIR}/perf_metrics.c"
        "${SONIC4_PERF_OVERLAY_DIR}/perf_overlay.c"
        "${SONIC4_PERF_OVERLAY_DIR}/perf_overlay_vk.c")
    target_include_directories(${target} PUBLIC "${SONIC4_PERF_OVERLAY_DIR}")
    target_include_directories(${target} PUBLIC "${SONIC4_PERF_OVERLAY_DIR}/../settings_menu")
    target_include_directories(${target} PRIVATE "${SONIC4_PERF_OVERLAY_DIR}/../frame_timing"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/libs/font")
endfunction()

function(sonic4_perf_overlay_tests)
    add_executable(test_perf_overlay "${SONIC4_PERF_OVERLAY_DIR}/tests/test_perf_overlay.c")
    target_include_directories(test_perf_overlay PRIVATE "${SONIC4_PERF_OVERLAY_DIR}"
        "${SONIC4_PERF_OVERLAY_DIR}/../frame_timing"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/libs/font")
    if(UNIX)
        target_link_libraries(test_perf_overlay PRIVATE m pthread ${CMAKE_DL_LIBS})
    endif()
    # This one compiles a backend source directly, without the runtime library.
    if(TARGET test_vulkan_direct_present)
        sonic4_perf_overlay(test_vulkan_direct_present)
    endif()
    add_test(NAME perf_overlay COMMAND test_perf_overlay)
endfunction()
