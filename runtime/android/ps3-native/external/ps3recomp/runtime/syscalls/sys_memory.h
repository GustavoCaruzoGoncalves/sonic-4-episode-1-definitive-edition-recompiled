/*
 * ps3recomp - Memory management syscalls
 */

#ifndef SYS_MEMORY_H
#define SYS_MEMORY_H

#include "lv2_syscall_table.h"
#include "../ppu/ppu_context.h"
#include "../../include/ps3emu/ps3types.h"
#include "../../include/ps3emu/error_codes.h"
#include "../memory/vm.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Page sizes */
#define SYS_MEMORY_PAGE_SIZE_1M   0x400
#define SYS_MEMORY_PAGE_SIZE_64K  0x200

/* Maximum tracked allocations */
#define SYS_MEMORY_ALLOC_MAX      1024
#define SYS_MEMORY_CONTAINER_MAX  16
#define SYS_MMAPPER_SHARED_MAX    4096 /* covers the user pool even with 64 KiB objects */

/* Allocation record */
typedef struct sys_mem_alloc_info {
    int      active;
    uint32_t addr;
    uint32_t size;
    int32_t  container_id;  /* 0 = main pool */
    uint32_t page_size;     /* 0x100000 (1M) or 0x10000 (64K) from the alloc flags */
    uint64_t process;
} sys_mem_alloc_info;

/* Container */
typedef struct sys_mem_container_info {
    int      active;
    uint32_t id;
    uint32_t total_size;
    uint32_t used_size;
    uint32_t parent_id;
    uint32_t reserved_size;
    uint32_t borrowers;
    uint64_t process;
} sys_mem_container_info;

/* Shared memory object */
typedef struct sys_mmapper_access {
    uint64_t authority, mask, rights;
} sys_mmapper_access;
typedef struct sys_mmapper_shared_info {
    int      active;
    uint32_t size;
    uint32_t addr;   /* mapped address, 0 if not mapped */
    uint32_t alignment;
    uint64_t key;
    uint64_t process;
    uint32_t container_id;
    uint32_t access_count;
    uint64_t creator_authority;
    sys_mmapper_access access[16];
} sys_mmapper_shared_info;

extern sys_mem_alloc_info       g_sys_mem_allocs[SYS_MEMORY_ALLOC_MAX];
extern sys_mem_container_info   g_sys_mem_containers[SYS_MEMORY_CONTAINER_MAX];
extern sys_mmapper_shared_info  g_sys_mmapper_shared[SYS_MMAPPER_SHARED_MAX];
extern uint32_t                 g_sys_mem_bump_ptr;  /* bump allocator pointer */

/* Syscall handlers */
/* More user memory than the console has, for the heap of a game with mods. */
void sys_memory_add_user_total(uint32_t bytes);
int64_t sys_memory_allocate(ppu_context* ctx);
int64_t sys_memory_free(ppu_context* ctx);
int64_t sys_memory_get_user_memory_size(ppu_context* ctx);
int64_t sys_memory_get_page_attribute(ppu_context* ctx);
int64_t sys_memory_container_create(ppu_context* ctx);
int64_t sys_memory_container_destroy(ppu_context* ctx);
int64_t sys_memory_container_get_size(ppu_context* ctx);
int64_t sys_memory_allocate_from_container(ppu_context* ctx);
int64_t sys_mmapper_allocate_address(ppu_context* ctx);
int64_t sys_mmapper_search_map_address(uint32_t start, uint32_t size, uint32_t* out);
int64_t sys_mmapper_free_address(ppu_context* ctx);
int64_t sys_mmapper_allocate_shared_memory(ppu_context* ctx);
int64_t sys_mmapper_allocate_shared_memory_ext(ppu_context* ctx);
int64_t sys_mmapper_map_shared_memory(ppu_context* ctx);
int64_t sys_mmapper_search_and_map(ppu_context* ctx);
uint32_t sys_mmapper_shared_size(uint32_t id);
int sys_memory_range_backed(uint32_t address, uint32_t size);

/* Optional loader-owned image query: return addr unchanged when [addr, end)
 * is clear, otherwise the greatest exclusive end of an overlapping PT_LOAD.
 * Install before guest threads start. The callback and its ranges must outlive
 * allocations; sys_memory_init preserves it because ELF loading precedes LV2
 * initialization in the boot harness. NULL restores the no-loader behavior. */
void sys_memory_set_image_query(uint64_t (*query)(uint64_t addr, uint64_t end));
int sys_memory_reserve_spu_contexts(uint32_t size);
/* Resident AOT images consume the original loader's verified physical budget;
 * release is for pre-publication rollback, not a guest unload operation. */
int32_t sys_memory_charge_image(uint32_t container, uint32_t size, uint32_t* token);
void sys_memory_release_image(uint32_t token);
/* Host LV2 process creation: bind the current child to an existing reservation
 * of its parent, or inherit its default with 0xFFFFFFFF. No new capacity is
 * created; borrowers share the same quota. Call before loading the child. */
int sys_memory_bind_process(uint64_t parent, uint32_t container);
/* Process destruction may detach an empty quota; live resources prevent it. */
int sys_memory_release_process(uint64_t process);

/* Registration */
void sys_memory_init(lv2_syscall_table* tbl);

#ifdef __cplusplus
}
#endif

#endif /* SYS_MEMORY_H */
