# AutoGraphics.cmake -- automatic resolution and measurements (Windows, Linux, Android).
#   sonic4_auto_graphics(<target>)
# The Switch does not include this: without PS3RECOMP_AUTO_GRAPHICS the renderer leaves it out.
set(SONIC4_AUTO_GRAPHICS_DIR "${CMAKE_CURRENT_LIST_DIR}")
function(sonic4_auto_graphics target)
    target_sources(${target} PRIVATE "${SONIC4_AUTO_GRAPHICS_DIR}/auto_graphics.c"
                                     "${SONIC4_AUTO_GRAPHICS_DIR}/auto_control.c"
                                     "${SONIC4_AUTO_GRAPHICS_DIR}/auto_bench.c")
    target_include_directories(${target} PUBLIC "${SONIC4_AUTO_GRAPHICS_DIR}")
    target_compile_definitions(${target} PUBLIC PS3RECOMP_AUTO_GRAPHICS=1)
endfunction()
function(sonic4_auto_graphics_tests)
    add_executable(test_auto_graphics "${SONIC4_AUTO_GRAPHICS_DIR}/tests/test_auto_graphics.c"
        "${SONIC4_AUTO_GRAPHICS_DIR}/auto_control.c")
    target_include_directories(test_auto_graphics PRIVATE "${SONIC4_AUTO_GRAPHICS_DIR}")
    add_test(NAME auto_graphics COMMAND test_auto_graphics)
endfunction()
