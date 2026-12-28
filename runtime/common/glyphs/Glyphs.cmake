# Glyphs.cmake -- controller icons shared by the runtimes. docs/CONTROLLER_VISUAL_SYSTEM/.
set(SONIC4_GLYPHS_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(sonic4_glyphs target)
    target_sources(${target} PRIVATE "${SONIC4_GLYPHS_DIR}/glyphs.c" "${SONIC4_GLYPHS_DIR}/glyph_prompts.c")
    target_include_directories(${target} PUBLIC "${SONIC4_GLYPHS_DIR}")
endfunction()
