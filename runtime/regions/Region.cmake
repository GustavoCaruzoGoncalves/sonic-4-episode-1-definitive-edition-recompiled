# Region.cmake -- which edition of the game this runtime is for. docs/REGIONS.md
#
#   SONIC4_REGION_MAP   empty: the EU edition, compiled from runtime/common as it is.
#                       runtime/regions/<title id>.json: another edition. runtime/common is copied to
#                       the build folder with the EU addresses changed to those of that edition.
#
# Sets SONIC4_COMMON_DIR, where the shared modules are taken from. Include before any of them.
set(SONIC4_REGION_MAP "" CACHE FILEPATH "Address map of a region other than the EU")
get_filename_component(SONIC4_COMMON_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../common" ABSOLUTE)
get_filename_component(SONIC4_REGION_TOOL "${CMAKE_CURRENT_LIST_DIR}/../../tools/regions/region_sources.py" ABSOLUTE)
set(SONIC4_COMMON_DIR "${SONIC4_COMMON_SOURCE}")
if(SONIC4_REGION_MAP)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(SONIC4_COMMON_DIR "${CMAKE_CURRENT_BINARY_DIR}/region/common")
    file(GLOB_RECURSE region_inputs CONFIGURE_DEPENDS "${SONIC4_COMMON_SOURCE}/*")
    list(FILTER region_inputs EXCLUDE REGEX "/(__pycache__|build)/")
    get_filename_component(SONIC4_TITLE_ID "${SONIC4_REGION_MAP}" NAME_WE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${SONIC4_REGION_MAP}" "${SONIC4_REGION_TOOL}" ${region_inputs})
    execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${SONIC4_REGION_TOOL}" --map "${SONIC4_REGION_MAP}"
            --tree "${SONIC4_COMMON_SOURCE}" --out "${SONIC4_COMMON_DIR}"
        RESULT_VARIABLE rc OUTPUT_VARIABLE region_title OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "The shared sources could not be moved to the region of ${SONIC4_REGION_MAP}")
    endif()
    message(STATUS "Region: ${region_title}")
    add_compile_definitions(SONIC4_OTHER_REGION=1 SONIC4_TITLE_ID="${SONIC4_TITLE_ID}")
endif()
