# SettingsMenu.cmake -- "Recomp Options", the screen inside the game's own menus, shared
# by the runtimes. See docs/RECOMP_OPTIONS.md.
#
#   sonic4_settings_menu(<target of the runtime library>)
#
# Include after Ultrawide.cmake: the hooks go through its mechanism.
set(SONIC4_SETTINGS_MENU_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_settings_menu target)
    target_sources(${target} PRIVATE "${SONIC4_SETTINGS_MENU_DIR}/menu_model.cpp")
    target_include_directories(${target} PUBLIC "${SONIC4_SETTINGS_MENU_DIR}")
    target_compile_definitions(${target} PRIVATE SONIC4_MENU_RUNTIME=1)
endfunction()

sonic4_add_guest_hooks("${SONIC4_SETTINGS_MENU_DIR}/guest_hooks.cpp")

function(sonic4_settings_menu_tests)
    add_executable(test_menu_model
        "${SONIC4_SETTINGS_MENU_DIR}/tests/test_menu_model.cpp"
        "${SONIC4_SETTINGS_MENU_DIR}/menu_model.cpp")
    target_include_directories(test_menu_model PRIVATE "${SONIC4_SETTINGS_MENU_DIR}")
    add_test(NAME menu_model COMMAND test_menu_model)
endfunction()
