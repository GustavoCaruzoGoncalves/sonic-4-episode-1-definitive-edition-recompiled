file(GLOB lifted CONFIGURE_DEPENDS "${PS3_NATIVE_RECOMP_DIR}/ppu_recomp*.c" "${PS3_NATIVE_RECOMP_DIR}/ppu_recomp*.cpp")
if(NOT lifted OR NOT EXISTS "${PS3_NATIVE_RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR "Local AOT output is missing")
endif()

# Aspect-ratio adaptation: hooked functions are compiled from rewritten copies.
sonic4_ultrawide_sources("${PS3_NATIVE_RECOMP_DIR}" lifted)
if(ANDROID)
    # Cheaper primitives for the lifted code (src/android_aot_fast.h).
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/android_aot_fast.py"
        "${PROJECT_SOURCE_DIR}/cmake/android_aot_cr.py" "${PROJECT_SOURCE_DIR}/cmake/android_aot_mem.py")
    option(PS3_NATIVE_AOT_CR_VERIFY "Check every condition register test against the original code (slow)" OFF)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/cmake/android_aot_fast.py"
            --out "${CMAKE_CURRENT_BINARY_DIR}/fast-aot" ${lifted}
        OUTPUT_VARIABLE lifted RESULT_VARIABLE fast_rc OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT fast_rc EQUAL 0)
        message(FATAL_ERROR "The lifted sources could not be prepared")
    endif()
    string(REPLACE "\n" ";" lifted "${lifted}")
    set_source_files_properties(${lifted} PROPERTIES
        COMPILE_OPTIONS "-include;${PROJECT_SOURCE_DIR}/src/android_aot_fast.h;-mtune=cortex-a53;-fno-stack-protector;-Os$<$<BOOL:${PS3_NATIVE_AOT_CR_VERIFY}>:;-DPPU_CR_VERIFY>"
        OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/src/android_aot_fast.h")
endif()
list(APPEND lifted "${SONIC4_ULTRAWIDE_HOOKS}")
set_source_files_properties(${lifted} PROPERTIES LANGUAGE CXX)
set(nids "${CMAKE_CURRENT_BINARY_DIR}/module/ppu_hle_nids.cpp")
file(GLOB_RECURSE hle_sources CONFIGURE_DEPENDS "${PS3RECOMP_DIR}/libs/*.c")
add_custom_command(OUTPUT "${nids}" COMMAND "${Python3_EXECUTABLE}" "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
    --out "${nids}" --all DEPENDS ${hle_sources} "${PS3RECOMP_DIR}/tools/gen_hle_nids.py")
set(PS3_NATIVE_MODULE_SOURCES ${lifted} "${nids}" src/native_guard.cpp src/module_hooks.cpp src/native_lle.cpp
    src/native_cri_probe.cpp
    "${PS3RECOMP_DIR}/templates/project/main.cpp"
    "${PS3RECOMP_DIR}/templates/project/port_extension.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp" "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp" "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp")
if(ANDROID)
    list(APPEND PS3_NATIVE_MODULE_SOURCES src/android_sdl_main.cpp src/android_aot_fast.cpp)
    set_property(SOURCE src/android_aot_fast.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS "$<$<BOOL:${PS3_NATIVE_AOT_CR_VERIFY}>:PPU_CR_VERIFY>")
    add_library(ps3-native-module SHARED ${PS3_NATIVE_MODULE_SOURCES})
    set_target_properties(ps3-native-module PROPERTIES OUTPUT_NAME "main")
else()
    add_executable(ps3-native-module ${PS3_NATIVE_MODULE_SOURCES})
endif()
target_include_directories(ps3-native-module PRIVATE "${PS3_NATIVE_RECOMP_DIR}"
    "${PROJECT_SOURCE_DIR}/src"
    "${PS3RECOMP_DIR}/include" "${PS3RECOMP_DIR}/runtime/ppu" "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/platform" "${PS3RECOMP_DIR}/runtime/memory" "${PS3RECOMP_DIR}/libs/spurs"
    "${PS3RECOMP_DIR}/runtime/syscalls" "${PS3RECOMP_DIR}/libs/video" "${PS3RECOMP_DIR}/libs/system")
target_compile_definitions(ps3-native-module PRIVATE PS3_NATIVE_STRICT)

set(PS3_NATIVE_FIRMWARE_DIR "" CACHE PATH "Verified original PRX AOT generation")
if(PS3_NATIVE_FIRMWARE_DIR)
    execute_process(COMMAND "${Python3_EXECUTABLE}" -c
        "import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); from ps3native.firmware import firmware_artifacts; firmware_artifacts(Path(sys.argv[2]), Path(sys.argv[3]))"
        "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}" "${PS3_NATIVE_FIRMWARE_DIR}"
        RESULT_VARIABLE firmware_rc)
    if(NOT firmware_rc EQUAL 0)
        message(FATAL_ERROR "Original PRX preparation verification failed")
    endif()
    set(firmware_source "${PS3_NATIVE_FIRMWARE_DIR}/lift/ppu_recomp.c")
    set_source_files_properties("${firmware_source}" PROPERTIES LANGUAGE CXX)
    target_sources(ps3-native-module PRIVATE "${firmware_source}" "${PS3_NATIVE_FIRMWARE_DIR}/bundle.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PS3_NATIVE_FIRMWARE_DIR}/receipt.json")
endif()

function(verified_prx_identity directory symbol output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/ps3native/prx_identity.py")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -c
        "import json,sys; sys.path.insert(0,sys.argv[1]); from ps3native.prx_identity import identity; print(json.dumps(identity(sys.argv[2])))"
        "${PROJECT_SOURCE_DIR}/src" "${directory}" OUTPUT_VARIABLE identity RESULT_VARIABLE identity_rc)
    if(NOT identity_rc EQUAL 0)
        message(FATAL_ERROR "Verified original PRX identity is invalid")
    endif()
    string(JSON filename GET "${identity}" filename)
    string(JSON supported GET "${identity}" supported)
    string(JSON exports_begin GET "${identity}" begin)
    string(JSON exports_end GET "${identity}" end)
    string(JSON guest_path GET "${identity}" guest_path)
    string(JSON memory_bytes GET "${identity}" memory_bytes)
    string(JSON stop_opd GET "${identity}" stop_opd)
    string(JSON attributes GET "${identity}" attributes)
    if(supported)
        set(supported_cpp true)
    else()
        set(supported_cpp false)
    endif()
    set(${output} "if (module == ${symbol}()) { static const NativePrxIdentity identity{module, \"${filename}\", ${supported_cpp}, ${exports_begin}u, ${exports_end}u, \"${guest_path}\", ${memory_bytes}u, ${stop_opd}u, ${attributes}u}; return &identity; }\n" PARENT_SCOPE)
endfunction()

set(PS3_NATIVE_EXTRA_FIRMWARE_DIRS "" CACHE STRING "Additional verified original PRX AOT generations")
if(PS3_NATIVE_FIRMWARE_DIR OR PS3_NATIVE_EXTRA_FIRMWARE_DIRS)
    set(registry "#include \"native_lle.h\"\n")
    set(entries "")
    set(identities "")
    if(PS3_NATIVE_FIRMWARE_DIR)
        verified_prx_identity("${PS3_NATIVE_FIRMWARE_DIR}" ps3_native_firmware_definition identity)
        string(APPEND identities "${identity}")
    endif()
    set(index 0)
    foreach(extra IN LISTS PS3_NATIVE_EXTRA_FIRMWARE_DIRS)
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c
            "import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); from ps3native.firmware import firmware_artifacts; firmware_artifacts(Path(sys.argv[2]), Path(sys.argv[3]))"
            "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}" "${extra}" RESULT_VARIABLE extra_rc)
        if(NOT extra_rc EQUAL 0)
            message(FATAL_ERROR "Additional original PRX verification failed")
        endif()
        set(extra_source "${extra}/lift/ppu_recomp.c")
        set_source_files_properties("${extra_source}" PROPERTIES LANGUAGE CXX)
        set_source_files_properties("${extra}/bundle.cpp" PROPERTIES COMPILE_DEFINITIONS "ps3_native_firmware_definition=ps3_native_extra_${index}")
        target_sources(ps3-native-module PRIVATE "${extra_source}" "${extra}/bundle.cpp")
        string(APPEND registry "extern \"C\" const NativeLleModule* ps3_native_extra_${index}(void);\n")
        string(APPEND entries "case ${index}: return ps3_native_extra_${index}();\n")
        verified_prx_identity("${extra}" ps3_native_extra_${index} identity)
        string(APPEND identities "${identity}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${extra}/receipt.json")
        math(EXPR index "${index} + 1")
    endforeach()
    string(APPEND registry "extern \"C\" const NativeLleModule* ps3_native_firmware_extra(size_t index) { switch(index) { ${entries} default: return nullptr; } }\n")
    string(APPEND registry "extern \"C\" const NativePrxIdentity* ps3_native_firmware_identity(const NativeLleModule* module) { ${identities} return nullptr; }\n")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/module/firmware_registry.cpp" CONTENT "${registry}")
    target_sources(ps3-native-module PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/module/firmware_registry.cpp")
endif()

set(PS3_NATIVE_SPU_DIR "" CACHE PATH "Verified local SPU AOT generation")
if(PS3_NATIVE_SPU_DIR)
    if(ANDROID)
        message(STATUS "Android snapshot: using existing SPU AOT without re-checking generator hashes")
    else()
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c
            "import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); from ps3native.preparation import spu_artifacts; spu_artifacts(Path(sys.argv[2]), Path(sys.argv[3]))"
            "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}" "${PS3_NATIVE_SPU_DIR}"
            RESULT_VARIABLE spu_rc)
        if(NOT spu_rc EQUAL 0)
            message(FATAL_ERROR "SPU preparation verification failed")
        endif()
    endif()
    file(READ "${PS3_NATIVE_SPU_DIR}/inventory.json" spu_inventory)
    string(JSON spu_count LENGTH "${spu_inventory}" programs)
    math(EXPR spu_last "${spu_count} - 1")
    target_sources(ps3-native-module PRIVATE "${PS3_NATIVE_SPU_DIR}/spu_workloads.c")
    foreach(i RANGE 0 ${spu_last})
        string(JSON status GET "${spu_inventory}" programs ${i} status)
        if(status STREQUAL "registered")
            string(JSON name GET "${spu_inventory}" programs ${i} name)
            set(spu_source "${PS3_NATIVE_SPU_DIR}/${name}/spu_recomp.c")
            if(ANDROID)
                execute_process(COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/cmake/android_aot_spu.py"
                    "${spu_source}" --out "${CMAKE_CURRENT_BINARY_DIR}/aot-spu/${name}"
                    RESULT_VARIABLE spu_region_rc OUTPUT_VARIABLE spu_source OUTPUT_STRIP_TRAILING_WHITESPACE)
                if(NOT spu_region_rc EQUAL 0)
                    message(FATAL_ERROR "SPU region generation failed")
                endif()
                set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/android_aot_spu.py")
                target_include_directories(ps3-native-module PRIVATE "${PS3_NATIVE_SPU_DIR}/${name}")
            endif()
            target_sources(ps3-native-module PRIVATE "${spu_source}")
        endif()
    endforeach()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PS3_NATIVE_SPU_DIR}/inventory.json")
endif()
# -O2: the previous -O1 was only there so the large lifted TUs compiled quickly.
# Frames that miss the 16.67 ms vblank by a few milliseconds become a full extra
# 33 ms present. -fwrapv and -fno-strict-aliasing stay; they are the correctness
# flags, not the speed flag. PS3_NATIVE_OPT=1 restores -O1.
if(DEFINED ENV{PS3_NATIVE_OPT} AND "$ENV{PS3_NATIVE_OPT}" STREQUAL "1")
    target_compile_options(ps3-native-module PRIVATE -O1 -fwrapv -fno-strict-aliasing)
elseif(ANDROID)
    target_compile_options(ps3-native-module PRIVATE -O3 -fwrapv -fno-strict-aliasing)
else()
    target_compile_options(ps3-native-module PRIVATE -O2 -fwrapv -fno-strict-aliasing)
endif()
if(MSVC)
    target_compile_options(ps3-native-module PRIVATE /clang:-ffp-contract=off)
else()
    target_compile_options(ps3-native-module PRIVATE -ffp-contract=off)
endif()
target_link_libraries(ps3-native-module PRIVATE ps3recomp_runtime)
if(WIN32)
    target_link_libraries(ps3-native-module PRIVATE dbghelp user32 gdi32 winmm shlwapi synchronization psapi)
    target_link_options(ps3-native-module PRIVATE /STACK:268435456)
endif()
if(ANDROID)
    find_package(SDL2 REQUIRED CONFIG)
    target_link_libraries(ps3-native-module PRIVATE SDL2::SDL2 android log)
endif()
