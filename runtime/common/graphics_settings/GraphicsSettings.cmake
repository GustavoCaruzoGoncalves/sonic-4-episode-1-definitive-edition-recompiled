# GraphicsSettings.cmake -- the graphics options shared by the runtimes.
#   sonic4_graphics_settings(<target>)   for a target that has frame_clock.c
set(SONIC4_GRAPHICS_SETTINGS_DIR "${CMAKE_CURRENT_LIST_DIR}")
function(sonic4_graphics_settings target)
    target_sources(${target} PRIVATE "${SONIC4_GRAPHICS_SETTINGS_DIR}/graphics_settings.c")
    target_include_directories(${target} PUBLIC "${SONIC4_GRAPHICS_SETTINGS_DIR}")
    target_include_directories(${target} PRIVATE "${SONIC4_GRAPHICS_SETTINGS_DIR}/../frame_timing")
endfunction()
function(sonic4_graphics_settings_tests)
    add_executable(test_graphics_settings "${SONIC4_GRAPHICS_SETTINGS_DIR}/tests/test_graphics_settings.c"
        "${SONIC4_GRAPHICS_SETTINGS_DIR}/../frame_timing/frame_clock.c")
    sonic4_graphics_settings(test_graphics_settings)
    add_test(NAME graphics_settings COMMAND test_graphics_settings)
endfunction()
