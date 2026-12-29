# Glyphs.cmake -- controller icons shared by the runtimes. docs/CONTROLLER_VISUAL_SYSTEM/.
set(SONIC4_GLYPHS_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_glyphs target)
    target_sources(${target} PRIVATE "${SONIC4_GLYPHS_DIR}/glyphs.c" "${SONIC4_GLYPHS_DIR}/glyph_prompts.c"
        "${SONIC4_GLYPHS_DIR}/glyph_pad_map.c" "${SONIC4_GLYPHS_DIR}/../controls/pad_map.c")
    target_include_directories(${target} PUBLIC "${SONIC4_GLYPHS_DIR}" "${SONIC4_GLYPHS_DIR}/../controls")
endfunction()
