# NativeModule.cmake -- AOT module integration for Sonic 4 Linux
#
# When PS3_NATIVE_RECOMP_DIR is set, this module adds the lifted PPU and SPU
# sources to the ps3-native executable target.
#
# Usage:
#   cmake -B build -G Ninja \
#     -DPS3_NATIVE_RECOMP_DIR=/path/to/ppu/boot \
#     -DPS3_NATIVE_SPU_DIR=/path/to/spu/output

if(NOT PS3_NATIVE_RECOMP_DIR)
    message(STATUS "PS3_NATIVE_RECOMP_DIR not set -- skipping AOT module integration")
    return()
endif()

if(NOT EXISTS "${PS3_NATIVE_RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR "PS3_NATIVE_RECOMP_DIR does not contain ppu_recomp.h: ${PS3_NATIVE_RECOMP_DIR}")
endif()

message(STATUS "PPU AOT directory: ${PS3_NATIVE_RECOMP_DIR}")

# Add lifted PPU sources (the boot slice: ppu_recomp_boot_aXXXX.cpp + table).
# The stub ppu_recomp_stubs.cpp is still compiled into ps3recomp_runtime, but
# its weak symbols are overridden by the strong definitions here.
file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${PS3_NATIVE_RECOMP_DIR}/*.c"
    "${PS3_NATIVE_RECOMP_DIR}/*.cpp"
)
# Aspect-ratio adaptation: hooked functions are compiled from rewritten copies.
if(RECOMP_SOURCES)
    sonic4_ultrawide_sources("${PS3_NATIVE_RECOMP_DIR}" RECOMP_SOURCES)
    target_sources(ps3-native PRIVATE ${SONIC4_ULTRAWIDE_HOOKS})
endif()

if(RECOMP_SOURCES)
    list(LENGTH RECOMP_SOURCES RECOMP_SOURCE_COUNT)
    message(STATUS "Lifted PPU sources: ${RECOMP_SOURCE_COUNT} file(s)")
    target_sources(ps3-native PRIVATE ${RECOMP_SOURCES})
    # MUST take precedence over src/ppu_recomp.h (the no-AOT stub header): the
    # lifted sources, ppu_loader.cpp and launcher.cpp must all see the real
    # generated ppu_recomp.h with the same ppu_context/function_table decls.
    target_include_directories(ps3-native BEFORE PRIVATE "${PS3_NATIVE_RECOMP_DIR}")
else()
    message(WARNING "No lifted sources found in ${PS3_NATIVE_RECOMP_DIR}")
endif()

# Lifted sources get per-file compile options. The generated code is huge and
# noisy; -w silences warnings, -ffp-contract=off keeps PPC FP semantics.
if(RECOMP_SOURCES)
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;-O2;-fwrapv;-fno-strict-aliasing;-ffp-contract=off"
    )
endif()

# SPU sources (optional)
if(PS3_NATIVE_SPU_DIR AND EXISTS "${PS3_NATIVE_SPU_DIR}")
    message(STATUS "SPU AOT directory: ${PS3_NATIVE_SPU_DIR}")

    file(GLOB SPU_LIFTED CONFIGURE_DEPENDS
        "${PS3_NATIVE_SPU_DIR}/*/spu_recomp.c"
    )

    set(SPU_SOURCES "")
    if(SPU_LIFTED)
        list(APPEND SPU_SOURCES ${SPU_LIFTED})
        list(APPEND SPU_SOURCES
            "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
    endif()
    if(EXISTS "${PS3_NATIVE_SPU_DIR}/spu_workloads.c")
        list(APPEND SPU_SOURCES "${PS3_NATIVE_SPU_DIR}/spu_workloads.c")
    endif()

    if(SPU_SOURCES)
        list(LENGTH SPU_SOURCES SPU_SOURCE_COUNT)
        message(STATUS "Lifted SPU sources: ${SPU_SOURCE_COUNT} file(s)")
        target_sources(ps3-native PRIVATE ${SPU_SOURCES})
        target_include_directories(ps3-native PRIVATE
            "${PS3_NATIVE_SPU_DIR}"
            "${PS3RECOMP_DIR}/runtime/spu")
        set_source_files_properties(${SPU_SOURCES} PROPERTIES
            COMPILE_OPTIONS "-w;-O2;-fwrapv;-fno-strict-aliasing;-ffp-contract=off"
            COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT)
    else()
        message(STATUS "SPU workloads: not found (${PS3_NATIVE_SPU_DIR}/spu_workloads.c)")
    endif()
endif()
