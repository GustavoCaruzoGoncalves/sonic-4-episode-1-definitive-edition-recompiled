cmake_minimum_required(VERSION 3.25)
project(ps3_native VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp")

# ---------------------------------------------------------------------------
# ps3recomp dependency verification
# ---------------------------------------------------------------------------
enable_testing()
if(NOT EXISTS "${PS3RECOMP_DIR}/VENDORED.md" OR EXISTS "${PS3RECOMP_DIR}/.git")
    find_package(Git REQUIRED)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/deps.lock.json" lock)
    string(JSON pin GET "${lock}" ps3recomp commit)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${PS3RECOMP_DIR}" rev-parse HEAD
        OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0 OR NOT actual STREQUAL pin)
        message(FATAL_ERROR "Initialize ps3recomp at the deps.lock.json revision: git submodule update --init")
    endif()
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/ps3native/dependency.py" --apply
    RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "ps3recomp adaptation verification failed")
endif()

# ---------------------------------------------------------------------------
# ps3recomp library (RSX backend, HLE, syscalls, etc.)
# ---------------------------------------------------------------------------
set(PS3RECOMP_RSX_VULKAN ON CACHE BOOL "Enable Vulkan RSX backend" FORCE)
set(PS3RECOMP_RSX_OPENGL ON CACHE BOOL "Enable OpenGL RSX backend" FORCE)
set(PS3RECOMP_ATRAC_LGPL OFF CACHE BOOL "Stub cellAtrac (LGPL)" FORCE)
set(PS3RECOMP_FIBER_BACKEND "ucontext" CACHE STRING "Fiber backend" FORCE)
set(PS3RECOMP_BUILD_TESTS ON CACHE BOOL "Build tests" FORCE)

add_subdirectory(external/ps3recomp EXCLUDE_FROM_ALL)

target_compile_definitions(ps3recomp_runtime PRIVATE PS3_NATIVE_STRICT)

# Linux-specific compile flags
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ps3recomp_runtime PRIVATE
        -Wall -Wextra -Wno-unused-parameter
        -fno-strict-aliasing
        -ffp-contract=off
        $<$<NOT:$<CONFIG:Debug>>:-O3>
    )
endif()

# ---------------------------------------------------------------------------
# Vulkan headers for the launcher (VK_USE_PLATFORM_XLIB_KHR)
# ---------------------------------------------------------------------------
find_package(Vulkan REQUIRED)
find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)

# Vulkan include dir needed by the launcher for platform headers
get_target_property(VK_INC Vulkan::Vulkan INTERFACE_INCLUDE_DIRECTORIES)
if(NOT VK_INC)
    # Fallback: query from vkConfig if cmake target doesn't expose it
    find_path(VK_INC NAMES vulkan/vulkan.h)
endif()

# ---------------------------------------------------------------------------
# Sonic 4 native glue code (compiled into ps3recomp_runtime)
# ---------------------------------------------------------------------------
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_stop.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_storage.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_system_manager.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_usb.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_scheduler.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_rsxaudio.cpp")
target_include_directories(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_config.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_input.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/native_gpu_memory.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/ppu_recomp_stubs.cpp")
target_sources(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/ps3native/port_extension.cpp")
target_include_directories(ps3recomp_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/ps3native")

# Aspect-ratio adaptation shared with Windows and Android.
include("${CMAKE_CURRENT_SOURCE_DIR}/../../regions/Region.cmake")
include("${SONIC4_COMMON_DIR}/ultrawide/Ultrawide.cmake")
target_sources(ps3recomp_runtime PRIVATE ${SONIC4_ULTRAWIDE_CORE})
target_include_directories(ps3recomp_runtime PUBLIC "${SONIC4_ULTRAWIDE_DIR}")
sonic4_ultrawide_tests()
# Performance overlay, likewise shared.
include("${SONIC4_COMMON_DIR}/perf_overlay/PerfOverlay.cmake")
sonic4_perf_overlay(ps3recomp_runtime)
# Graphics options, likewise shared.
include("${SONIC4_COMMON_DIR}/graphics_settings/GraphicsSettings.cmake")
sonic4_graphics_settings(ps3recomp_runtime)
sonic4_graphics_settings_tests()
include("${SONIC4_COMMON_DIR}/settings_menu/SettingsMenu.cmake")
sonic4_settings_menu(ps3recomp_runtime)
sonic4_settings_menu_tests()
include("${SONIC4_COMMON_DIR}/auto_graphics/AutoGraphics.cmake")
sonic4_auto_graphics(ps3recomp_runtime)
sonic4_auto_graphics_tests()
# Motion controls, likewise shared.
include("${SONIC4_COMMON_DIR}/motion/Motion.cmake")
sonic4_motion(ps3recomp_runtime)
sonic4_motion_tests()
# Controller icons, likewise shared.
include("${SONIC4_COMMON_DIR}/glyphs/Glyphs.cmake")
sonic4_glyphs(ps3recomp_runtime)
# Drop Dash, Peel Out and the Super Sonic music option (PC only).
include("${SONIC4_COMMON_DIR}/abilities/Abilities.cmake")
sonic4_abilities(ps3recomp_runtime)
# Sonic Mania physics, likewise shared; the abilities call it.
include("${SONIC4_COMMON_DIR}/classic_physics/ClassicPhysics.cmake")
sonic4_classic_physics(ps3recomp_runtime)
include("${SONIC4_COMMON_DIR}/beta_levels/BetaLevels.cmake")
sonic4_beta_levels(ps3recomp_runtime)
include("${SONIC4_COMMON_DIR}/mods/Mods.cmake")
sonic4_mods(ps3recomp_runtime)
# Meshes drawn without RSX commands, likewise shared.
include("${SONIC4_COMMON_DIR}/native_renderer/NativeRenderer.cmake")
sonic4_native_renderer(ps3recomp_runtime)
sonic4_abilities_tests()
sonic4_classic_physics_tests()
# Results and rankings on the project's server, likewise shared.
include("${SONIC4_COMMON_DIR}/online/Online.cmake")
sonic4_online(ps3recomp_runtime)
sonic4_online_tests()
sonic4_perf_overlay_tests()

# ---------------------------------------------------------------------------
# Build configuration
# ---------------------------------------------------------------------------
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/deps.lock.json")

# ---------------------------------------------------------------------------
# Launcher executable
# ---------------------------------------------------------------------------
configure_file(src/launcher_config.h.in generated/launcher_config.h @ONLY)

# HLE NID table: maps syscall NIDs to handler functions. Shared with the
# boot scaffold files (ppu_hle.cpp) that are compiled into the launcher.
set(LAUNCHER_GEN "${CMAKE_CURRENT_BINARY_DIR}/launcher_gen")
file(MAKE_DIRECTORY "${LAUNCHER_GEN}")

set(LAUNCHER_NIDS "${LAUNCHER_GEN}/ppu_hle_nids.cpp")
# The table is made from the declarations in these headers: without them here, a call added to one
# would stay out of an existing build, and the game would get CELL_OK for it.
file(GLOB_RECURSE LAUNCHER_NID_HEADERS CONFIGURE_DEPENDS "${PS3RECOMP_DIR}/libs/*.h")
add_custom_command(
    OUTPUT "${LAUNCHER_NIDS}"
    COMMAND "${Python3_EXECUTABLE}"
            "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
            --out "${LAUNCHER_NIDS}" --all
    DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
            "${PS3RECOMP_DIR}/tools/nid_database.py"
            ${LAUNCHER_NID_HEADERS}
    COMMENT "Generating HLE NID table for launcher"
)

add_executable(ps3-native
    src/launcher.cpp
    src/native_stubs.cpp
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
    "${LAUNCHER_NIDS}"
)
target_include_directories(ps3-native PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ps3native"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/platform"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/ppu"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/memory"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/syscalls"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/spu"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/ps3recomp/runtime/host"
    "${LAUNCHER_GEN}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/nlohmann"
)

target_link_libraries(ps3-native PRIVATE
    ps3recomp_runtime
    SDL2::SDL2
    Vulkan::Vulkan
    Threads::Threads
)

# ---------------------------------------------------------------------------
# AOT module (optional, set by build script)
# ---------------------------------------------------------------------------
set(PS3_NATIVE_RECOMP_DIR "" CACHE PATH "Verified local PPU AOT generation")
set(PS3_NATIVE_SPU_DIR "" CACHE PATH "Verified local SPU AOT generation")
if(PS3_NATIVE_RECOMP_DIR)
    include(cmake/NativeModule.cmake)
endif()
