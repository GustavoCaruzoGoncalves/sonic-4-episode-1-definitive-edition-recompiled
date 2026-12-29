# Abilities.cmake -- Drop Dash, Peel Out and the Super Sonic music option.
# Linux, Windows and Android; the Switch has its own list in runtime/switch/configure.py. docs/NEW_SONIC_ABILITIES/.
#
#   sonic4_abilities(<target of the runtime library>)
#
# Include after Ultrawide.cmake: the hooks go through its mechanism.
set(SONIC4_ABILITIES_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_abilities target)
    target_sources(${target} PRIVATE "${SONIC4_ABILITIES_DIR}/abilities.c")
    target_include_directories(${target} PUBLIC "${SONIC4_ABILITIES_DIR}")
    target_compile_definitions(${target} PUBLIC SONIC4_ABILITIES=1)
    if(SONIC4_ABILITIES_LAB)
        target_compile_definitions(${target} PRIVATE SONIC4_ABILITIES_LAB=1)
    endif()
endfunction()

sonic4_add_guest_hooks("${SONIC4_ABILITIES_DIR}/guest_hooks.cpp")
# Scripted play with a trace per step, only for the tests of this module.
option(SONIC4_ABILITIES_LAB "Build the ability test driver into the game" OFF)
if(SONIC4_ABILITIES_LAB)
    sonic4_add_guest_hooks("${SONIC4_ABILITIES_DIR}/tests/lab_hooks.cpp")
    add_compile_definitions(SONIC4_ABILITIES_LAB=1)
endif()

function(sonic4_abilities_tests)
    add_executable(test_abilities "${SONIC4_ABILITIES_DIR}/tests/test_abilities.cpp"
        "${SONIC4_ABILITIES_DIR}/abilities.c")
    foreach(mode IN ITEMS on jump off bench wrong)
        add_test(NAME abilities_${mode} COMMAND test_abilities ${mode})
    endforeach()
endfunction()
