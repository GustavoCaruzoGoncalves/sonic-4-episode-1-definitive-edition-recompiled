# Ultrawide.cmake -- shared aspect-ratio adaptation for the three runtimes.
#
#   sonic4_ultrawide_sources(<aot dir> <out var>)
#
# Returns the lifted PPU sources to compile: files with a hooked function are
# replaced by a rewritten copy in the build directory. The AOT directory is
# only read, so its recorded hashes keep matching.
set(SONIC4_ULTRAWIDE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(SONIC4_ULTRAWIDE_CORE
    "${SONIC4_ULTRAWIDE_DIR}/display_layout.c"
    "${SONIC4_ULTRAWIDE_DIR}/ultrawide.c")
set(SONIC4_ULTRAWIDE_HOOKS "${SONIC4_ULTRAWIDE_DIR}/guest_hooks.cpp")
# The simulation clock uses the same hook mechanism (docs/FRAME_TIMING.md).
get_filename_component(SONIC4_FRAME_TIMING_DIR "${SONIC4_ULTRAWIDE_DIR}/../frame_timing" ABSOLUTE)
list(APPEND SONIC4_ULTRAWIDE_CORE "${SONIC4_FRAME_TIMING_DIR}/frame_clock.c" "${SONIC4_FRAME_TIMING_DIR}/display_clock.c"
     "${SONIC4_FRAME_TIMING_DIR}/texture_ahead.c")
list(APPEND SONIC4_ULTRAWIDE_HOOKS "${SONIC4_FRAME_TIMING_DIR}/guest_hooks.cpp")

# Features that only some platforms have add their hook file here, from their own
# .cmake, before sonic4_ultrawide_sources runs. Never edited by hand.
set(SONIC4_EXTRA_GUEST_HOOKS "")
macro(sonic4_add_guest_hooks)
    list(APPEND SONIC4_EXTRA_GUEST_HOOKS ${ARGN})
    list(APPEND SONIC4_ULTRAWIDE_HOOKS ${ARGN})
endmacro()

function(sonic4_ultrawide_sources aot_dir out_var)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${SONIC4_ULTRAWIDE_DIR}/apply_guest_hooks.py" ${SONIC4_ULTRAWIDE_HOOKS})
    set(extra "")
    foreach(file IN LISTS SONIC4_EXTRA_GUEST_HOOKS)
        list(APPEND extra --hooks "${file}")
    endforeach()
    if(SONIC4_SCRIPT_FUNCTIONS)
        list(APPEND extra --scripts "${SONIC4_SCRIPT_FUNCTIONS}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SONIC4_SCRIPT_FUNCTIONS}")
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${SONIC4_ULTRAWIDE_DIR}/apply_guest_hooks.py"
                --aot "${aot_dir}" --out "${CMAKE_CURRENT_BINARY_DIR}/ultrawide-aot" ${extra}
        OUTPUT_VARIABLE files RESULT_VARIABLE rc OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "Ultrawide hooks could not be applied to ${aot_dir}")
    endif()
    string(REPLACE "\n" ";" files "${files}")
    set(${out_var} "${files}" PARENT_SCOPE)
endfunction()

# Layout rules and the hook tool; neither needs game files.
function(sonic4_ultrawide_tests)
    add_executable(test_display_layout
        "${SONIC4_ULTRAWIDE_DIR}/tests/test_display_layout.c" ${SONIC4_ULTRAWIDE_CORE})
    target_include_directories(test_display_layout PRIVATE "${SONIC4_ULTRAWIDE_DIR}")
    if(UNIX)
        target_link_libraries(test_display_layout PRIVATE m)
    endif()
    add_executable(test_frame_clock
        "${SONIC4_FRAME_TIMING_DIR}/tests/test_frame_clock.c" "${SONIC4_FRAME_TIMING_DIR}/frame_clock.c")
    target_include_directories(test_frame_clock PRIVATE "${SONIC4_FRAME_TIMING_DIR}")
    add_test(NAME frame_clock COMMAND test_frame_clock)
    add_executable(test_display_clock
        "${SONIC4_FRAME_TIMING_DIR}/tests/test_display_clock.c" "${SONIC4_FRAME_TIMING_DIR}/display_clock.c")
    target_include_directories(test_display_clock PRIVATE "${SONIC4_FRAME_TIMING_DIR}")
    add_test(NAME display_clock COMMAND test_display_clock)
    find_package(Threads)
    if(Threads_FOUND)
        add_executable(test_texture_ahead
            "${SONIC4_FRAME_TIMING_DIR}/tests/test_texture_ahead.c" "${SONIC4_FRAME_TIMING_DIR}/texture_ahead.c")
        target_include_directories(test_texture_ahead PRIVATE "${SONIC4_FRAME_TIMING_DIR}")
        target_link_libraries(test_texture_ahead PRIVATE Threads::Threads)
        add_test(NAME texture_ahead COMMAND test_texture_ahead)
    endif()
    # This one compiles a backend source directly, without the runtime library.
    if(TARGET test_vulkan_direct_present)
        target_sources(test_vulkan_direct_present PRIVATE ${SONIC4_ULTRAWIDE_CORE})
        target_include_directories(test_vulkan_direct_present PRIVATE "${SONIC4_ULTRAWIDE_DIR}")
    endif()
    add_test(NAME ultrawide_display_layout COMMAND test_display_layout)
    add_test(NAME ultrawide_guest_hooks COMMAND "${Python3_EXECUTABLE}" -B
        "${SONIC4_ULTRAWIDE_DIR}/tests/test_apply_guest_hooks.py")
endfunction()
