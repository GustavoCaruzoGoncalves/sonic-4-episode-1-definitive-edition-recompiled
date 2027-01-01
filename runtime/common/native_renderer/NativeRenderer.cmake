# NativeRenderer.cmake -- meshes drawn without RSX commands. README.md
#   after Ultrawide.cmake
#
#   sonic4_native_renderer(<target of the runtime library>)
set(SONIC4_NATIVE_RENDERER_DIR "${CMAKE_CURRENT_LIST_DIR}")
sonic4_add_guest_hooks("${SONIC4_NATIVE_RENDERER_DIR}/guest_hooks.cpp")

function(sonic4_native_renderer target)
    target_sources(${target} PRIVATE "${SONIC4_NATIVE_RENDERER_DIR}/nr_list.c")
    target_include_directories(${target} PRIVATE "${SONIC4_NATIVE_RENDERER_DIR}")
    target_compile_definitions(${target} PRIVATE SONIC4_NATIVE_DRAW=1)
    # The engine includes these two.
    set_property(SOURCE "${PS3RECOMP_DIR}/libs/video/rsx_draw_engine.c" TARGET_DIRECTORY ${target} APPEND PROPERTY OBJECT_DEPENDS
        "${SONIC4_NATIVE_RENDERER_DIR}/nr_play.inc" "${SONIC4_NATIVE_RENDERER_DIR}/nr_direct.inc" "${SONIC4_NATIVE_RENDERER_DIR}/nr_list.h")
endfunction()
