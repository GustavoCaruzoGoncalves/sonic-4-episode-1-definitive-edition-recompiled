# ClassicPhysics.cmake -- Mega Drive or Sonic Mania physics, optional. docs/CLASSIC_PHYSICS.md.
# Linux, Windows and Android; the Switch has its own list in runtime/switch/configure.py.
#
#   sonic4_classic_physics(<target of the runtime library>)
#
# Include after Abilities.cmake: the abilities own the player's hooks and call this module.
set(SONIC4_CLASSIC_PHYSICS_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_classic_physics target)
    target_sources(${target} PRIVATE "${SONIC4_CLASSIC_PHYSICS_DIR}/classic_physics.c")
    target_include_directories(${target} PUBLIC "${SONIC4_CLASSIC_PHYSICS_DIR}")
    target_compile_definitions(${target} PUBLIC SONIC4_CLASSIC_PHYSICS=1)
endfunction()

sonic4_add_guest_hooks("${SONIC4_CLASSIC_PHYSICS_DIR}/guest_hooks.cpp")

function(sonic4_classic_physics_tests)
    add_executable(test_classic_physics "${SONIC4_CLASSIC_PHYSICS_DIR}/tests/test_classic_physics.cpp"
        "${SONIC4_CLASSIC_PHYSICS_DIR}/classic_physics.c")
    foreach(mode IN ITEMS off megadrive mania wrong bench)
        add_test(NAME classic_physics_${mode} COMMAND test_classic_physics ${mode})
    endforeach()
    # The rules against the separate reference, on random states and on whole runs.
    add_test(NAME classic_physics_reference COMMAND "${Python3_EXECUTABLE}" -B
        "${SONIC4_CLASSIC_PHYSICS_DIR}/tests/test_reference.py" "$<TARGET_FILE:test_classic_physics>")
endfunction()
