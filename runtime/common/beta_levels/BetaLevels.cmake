# BetaLevels.cmake -- the prototype's second acts of Casino Street and Lost Labyrinth. docs/BETA_LEVELS.md
#   sonic4_beta_levels(<target of the runtime library>)   after Ultrawide.cmake
set(SONIC4_BETA_LEVELS_DIR "${CMAKE_CURRENT_LIST_DIR}")
sonic4_add_guest_hooks("${SONIC4_BETA_LEVELS_DIR}/guest_hooks.cpp")
function(sonic4_beta_levels target)
    target_sources(${target} PRIVATE "${SONIC4_BETA_LEVELS_DIR}/beta_levels.c")
    target_include_directories(${target} PUBLIC "${SONIC4_BETA_LEVELS_DIR}")
    target_compile_definitions(${target} PUBLIC SONIC4_BETA_LEVELS=1)
endfunction()
