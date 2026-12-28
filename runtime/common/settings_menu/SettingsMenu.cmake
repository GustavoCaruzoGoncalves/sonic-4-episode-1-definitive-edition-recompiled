# SettingsMenu.cmake -- the in-game settings menu shared by the runtimes.
set(SONIC4_SETTINGS_MENU_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_settings_menu target)
    target_sources(${target} PRIVATE "${SONIC4_SETTINGS_MENU_DIR}/settings_menu.c")
    target_include_directories(${target} PUBLIC "${SONIC4_SETTINGS_MENU_DIR}")
    target_include_directories(${target} PRIVATE
        "${SONIC4_SETTINGS_MENU_DIR}/../graphics_settings"
        "${SONIC4_SETTINGS_MENU_DIR}/../abilities"
        "${SONIC4_SETTINGS_MENU_DIR}/../frame_timing"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/libs/font"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/libs/network")
    target_compile_definitions(${target} PUBLIC SONIC4_SETTINGS_MENU=1)
endfunction()

function(sonic4_settings_menu_tests)
    add_executable(test_settings_menu
        "${SONIC4_SETTINGS_MENU_DIR}/tests/test_settings_menu.c"
        "${SONIC4_SETTINGS_MENU_DIR}/settings_menu.c"
        "${SONIC4_SETTINGS_MENU_DIR}/../graphics_settings/graphics_settings.c"
        "${SONIC4_SETTINGS_MENU_DIR}/../frame_timing/frame_clock.c")
    target_include_directories(test_settings_menu PRIVATE
        "${SONIC4_SETTINGS_MENU_DIR}"
        "${SONIC4_SETTINGS_MENU_DIR}/../graphics_settings"
        "${SONIC4_SETTINGS_MENU_DIR}/../frame_timing"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/libs/font")
    if(UNIX)
        target_link_libraries(test_settings_menu PRIVATE m)
    endif()
    add_test(NAME settings_menu COMMAND test_settings_menu)
endfunction()
