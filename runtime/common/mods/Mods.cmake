# Mods.cmake -- what mods of the PC version need from the runtime. docs/MODS.md
#   after Ultrawide.cmake
#
#   sonic4_mods(<target of the runtime library>)
set(SONIC4_MODS_DIR "${CMAKE_CURRENT_LIST_DIR}")
sonic4_add_guest_hooks("${SONIC4_MODS_DIR}/guest_memory.cpp" "${SONIC4_MODS_DIR}/script.cpp")
set(SONIC4_SCRIPT_FUNCTIONS "${SONIC4_MODS_DIR}/functions.txt")

function(sonic4_mods target)
    file(GLOB lua CONFIGURE_DEPENDS "${SONIC4_MODS_DIR}/lua/*.c")
    target_sources(${target} PRIVATE ${lua})
    set_property(SOURCE "${SONIC4_MODS_DIR}/script.cpp" APPEND PROPERTY OBJECT_DEPENDS "${SONIC4_MODS_DIR}/prelude.inc")
    if(NOT MSVC)
        # An error of a script passes over functions of the game, which are C++.
        set_property(SOURCE ${lua} APPEND PROPERTY COMPILE_OPTIONS -fexceptions -w)
    endif()
    target_compile_definitions(${target} PUBLIC SONIC4_MODS=1)
endfunction()
