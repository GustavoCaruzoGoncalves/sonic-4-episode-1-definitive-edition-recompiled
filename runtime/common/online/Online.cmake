# Online.cmake -- results and rankings on the project's server, shared by the runtimes.
#   sonic4_online(<target>)   after Ultrawide.cmake, before NativeModule.cmake
# The network code is a separate library loaded at run time; nothing new is linked here.
set(SONIC4_ONLINE_DIR "${CMAKE_CURRENT_LIST_DIR}")
get_filename_component(SONIC4_ONLINE_ABI "${SONIC4_ONLINE_DIR}/../../../online-client/game-bridge/include" ABSOLUTE)
sonic4_add_guest_hooks("${SONIC4_ONLINE_DIR}/guest_hooks.cpp" "${SONIC4_ONLINE_DIR}/title_hooks.cpp")
function(sonic4_online target)
    target_sources(${target} PRIVATE "${SONIC4_ONLINE_DIR}/online_ranking.c" "${SONIC4_ONLINE_DIR}/online_rules.c"
        "${SONIC4_ONLINE_DIR}/online_text.c")
    target_include_directories(${target} PUBLIC "${SONIC4_ONLINE_DIR}" "${SONIC4_ONLINE_ABI}")
    if(UNIX)
        target_link_libraries(${target} PUBLIC ${CMAKE_DL_LIBS})
    endif()
endfunction()
function(sonic4_online_tests)
    add_executable(test_online_rules "${SONIC4_ONLINE_DIR}/tests/test_online_rules.c" "${SONIC4_ONLINE_DIR}/online_rules.c")
    target_include_directories(test_online_rules PRIVATE "${SONIC4_ONLINE_DIR}" "${SONIC4_ONLINE_ABI}")
    add_test(NAME online_rules COMMAND test_online_rules)
endfunction()
