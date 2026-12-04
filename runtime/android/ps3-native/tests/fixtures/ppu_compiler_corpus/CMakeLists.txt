cmake_minimum_required(VERSION 3.20)
project(ps3_ppu_compiler_corpus LANGUAGES C)

function(add_ppu_corpus_program target source)
    add_executable(${target} "${source}")
    set_target_properties(${target} PROPERTIES SUFFIX ".elf")
    target_compile_options(${target} PRIVATE
        -mcpu=cell
        -mhard-float
        -O0
        -g3
        -gdwarf-3
        -fno-inline
        -fno-omit-frame-pointer
        -ffreestanding
        -fno-builtin
        -fno-common
    )
    # These standalone fixtures deliberately avoid CRT and firmware imports.
    # The ELF entry is main; this is for static-analysis/lifting tests only.
    target_link_options(${target} PRIVATE -nostdlib -Wl,-e,main -Wl,--build-id=none)
endfunction()

add_ppu_corpus_program(ppu_corpus_control src/control.c)
add_ppu_corpus_program(ppu_corpus_float src/floating.c)
add_ppu_corpus_program(ppu_corpus_vmx src/vmx.c)
target_compile_options(ppu_corpus_vmx PRIVATE -maltivec)

add_ppu_corpus_program(ppu_corpus_jumptable src/jump_table.c)
target_compile_options(ppu_corpus_jumptable PRIVATE -O2)
