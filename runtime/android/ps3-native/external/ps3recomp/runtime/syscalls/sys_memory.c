_Noreturn void ps3_native_stop(void);
/*
 * ps3recomp - Memory management syscalls (implementation)
 */

#include "sys_memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../include/ps3emu/log_first.h"   /* relative: tools/test_*memory*.py compile this file alone */

/* ---------------------------------------------------------------------------
 * Globals
 * -----------------------------------------------------------------------*/
sys_mem_alloc_info       g_sys_mem_allocs[SYS_MEMORY_ALLOC_MAX];
sys_mem_container_info   g_sys_mem_containers[SYS_MEMORY_CONTAINER_MAX];
sys_mmapper_shared_info  g_sys_mmapper_shared[SYS_MMAPPER_SHARED_MAX];
/* One past the highest slot ever activated (under bump_lock); hot range scans stop here. */
static int s_allocs_used, s_shared_used;

/* Bump allocator for main memory pool.
 * Starts after a reasonable offset to avoid the low addresses used by ELF. */
uint32_t g_sys_mem_bump_ptr = 0;

/* Total user memory size (default 213 MB, after kernel reservation) */
#define SYS_MEM_USER_TOTAL  (213 * 1024 * 1024)
#define SYS_MEMORY_CONTAINER_DEFAULT 0xFFFFFFFFu   /* SYS_MEMORY_CONTAINER_ID_INVALID: the default container */

/* LV2 user memory and mapper reservations occupy separate address domains.
 * User allocations start above the executable region. Mapper addresses may
 * carry high address bits; ordinary user allocations must not inherit them. */
#define SYS_MEM_ALLOC_BASE  0x10000000u
#define SYS_MEM_ALLOC_END   0x20000000u
#define SYS_MAPPER_BASE     0x40000000u
#define SYS_MAPPER_END      0xC0000000u
static uint32_t s_mapper_bump_ptr = SYS_MAPPER_BASE;
typedef struct mapper_reservation {
    uint32_t start, end, next;
    uint64_t process;
} mapper_reservation;
static mapper_reservation s_mapper_reservations[SYS_MEMORY_ALLOC_MAX];


static sys_mem_container_info s_root_budget = { .active = 1, .total_size = SYS_MEM_USER_TOTAL };
typedef struct process_memory_binding {
    uint64_t process;
    uint32_t container, spu_reserved;
} process_memory_binding;
static process_memory_binding s_process_memory[64];
static uint32_t s_root_spu_reserved;
typedef struct image_charge { uint32_t size, container; uint64_t process; } image_charge;
static image_charge s_image_charges[SYS_MEMORY_ALLOC_MAX];
static int s_root_quota_known = 1;
static uint64_t (*s_image_query)(uint64_t addr, uint64_t end);

/* Counts every change that can make a backed address stop being backed: a freed allocation,
 * an unloaded image, a session reset. A positive answer of sys_memory_range_backed stays true
 * until it moves. New allocations do not move it: negative answers are never remembered. */
static unsigned s_backed_generation = 1;
void sys_memory_backing_removed(void) { __atomic_fetch_add(&s_backed_generation, 1u, __ATOMIC_SEQ_CST); }

void sys_memory_set_image_query(uint64_t (*query)(uint64_t addr, uint64_t end))
{
    s_image_query = query;
    sys_memory_backing_removed();
}

/* Guest threads are real host threads; serialize the bump allocator. */
#ifdef _WIN32
static SRWLOCK s_bump_lock = SRWLOCK_INIT;
static void bump_lock(void)   { AcquireSRWLockExclusive(&s_bump_lock); }
static void bump_unlock(void) { ReleaseSRWLockExclusive(&s_bump_lock); }
#else
#include <pthread.h>
static pthread_mutex_t s_bump_mtx = PTHREAD_MUTEX_INITIALIZER;
static void bump_lock(void)   { pthread_mutex_lock(&s_bump_mtx); }
static void bump_unlock(void) { pthread_mutex_unlock(&s_bump_mtx); }
#endif

#ifdef PS3_NATIVE_STRICT
extern uint64_t guest_process_current(void);
extern uint8_t* guest_process_base(void);
extern int guest_process_map_private(uint32_t, uint64_t);
extern int guest_process_unmap(uint32_t, uint64_t);
extern int guest_process_range_backed(uint32_t, uint64_t);
extern int ps3_native_guest_range_backed(uint32_t, uint32_t);
extern void ppu_write_coherent(uint32_t, const void*, uint32_t);
extern uint64_t ppu_process_own_authority(void);
#endif
static uint64_t memory_process(void) {
#ifdef PS3_NATIVE_STRICT
    return guest_process_current();
#else
    return 0;
#endif
}
static uint8_t* memory_base(void) {
#ifdef PS3_NATIVE_STRICT
    if (memory_process()) return guest_process_base();
#endif
    return vm_base;
}
static int32_t memory_commit(uint32_t address, uint32_t size) {
#ifdef PS3_NATIVE_STRICT
    if (memory_process()) return guest_process_map_private(address, size) ? CELL_OK : (int32_t)CELL_ENOMEM;
#endif
    return vm_commit(address, size);
}
static int memory_output_valid(uint64_t address, uint32_t size) {
    if (!address || address > UINT32_MAX || size > UINT64_C(0x100000000) - address) return 0;
#ifdef PS3_NATIVE_STRICT
    return ps3_native_guest_range_backed((uint32_t)address, size);
#else
    return 1;
#endif
}
void sys_memory_add_user_total(uint32_t bytes)
{
    bump_lock(); s_root_budget.total_size += bytes; bump_unlock();
}

static void write_be32(uint32_t addr, uint32_t val)
{
    uint8_t bytes[4] = {(uint8_t)(val >> 24), (uint8_t)(val >> 16), (uint8_t)(val >> 8), (uint8_t)val};
#ifdef PS3_NATIVE_STRICT
    ppu_write_coherent(addr, bytes, 4);
#else
    memcpy(vm_to_host(addr), bytes, 4);
#endif
}
static uint32_t s_next_container_id = 1;
static sys_mem_container_info* container_find_locked(uint32_t id) {
    for (int i = 0; i < SYS_MEMORY_CONTAINER_MAX; ++i)
        if (g_sys_mem_containers[i].active && g_sys_mem_containers[i].id == id) return &g_sys_mem_containers[i];
    return NULL;
}
static sys_mem_container_info* default_budget_locked(void) {
    const uint64_t process = memory_process();
    if (!process) return &s_root_budget;
    for (unsigned i=0; i<64; ++i)
        if (s_process_memory[i].process == process) {
            sys_mem_container_info* ct = s_process_memory[i].container ?
                container_find_locked(s_process_memory[i].container) : &s_root_budget;
            if (ct) return ct;
            break;
        }
    fprintf(stderr, "[native-blocked] process memory has no original parent-container binding\n");
    fflush(stderr); ps3_native_stop(); return NULL;
}
int sys_memory_bind_process(uint64_t parent, uint32_t container) {
    const uint64_t child = memory_process();
    if (!child || child == parent) return 0;
    bump_lock();
    sys_mem_container_info* inherited = parent ? NULL : &s_root_budget;
    for (unsigned i=0; i<64; ++i) if (s_process_memory[i].process == parent && parent) {
        inherited = s_process_memory[i].container ? container_find_locked(s_process_memory[i].container) : &s_root_budget;
        break;
    }
    sys_mem_container_info* ct = container == SYS_MEMORY_CONTAINER_DEFAULT ? inherited : container_find_locked(container);
    if (!ct || (ct->process != parent && ct != inherited)) { bump_unlock(); return 0; }
    int slot = -1;
    for (unsigned i=0; i<64; ++i) {
        if (s_process_memory[i].process == child) { bump_unlock(); return 0; }
        if (!s_process_memory[i].process && slot < 0) slot = (int)i;
    }
    if (slot < 0) { bump_unlock(); return 0; }
    s_process_memory[slot] = (process_memory_binding){child, ct->id, 0};
    ++ct->borrowers;
    bump_unlock(); return 1;
}
int sys_memory_release_process(uint64_t process) {
    if (!process) return 0;
    bump_lock();
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i)
        if (g_sys_mem_allocs[i].active && g_sys_mem_allocs[i].process == process) { bump_unlock(); return 0; }
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i)
        if (s_image_charges[i].size && s_image_charges[i].process == process) { bump_unlock(); return 0; }
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i)
        if (s_mapper_reservations[i].start && s_mapper_reservations[i].process == process) { bump_unlock(); return 0; }
    for (int i=0; i<SYS_MEMORY_CONTAINER_MAX; ++i)
        if (g_sys_mem_containers[i].active && g_sys_mem_containers[i].process == process) { bump_unlock(); return 0; }
    for (int i=0; i<SYS_MMAPPER_SHARED_MAX; ++i)
        if (g_sys_mmapper_shared[i].active && g_sys_mmapper_shared[i].process == process) { bump_unlock(); return 0; }
    for (unsigned i=0; i<64; ++i) if (s_process_memory[i].process == process) {
        if (s_process_memory[i].spu_reserved) { bump_unlock(); return 0; }
        sys_mem_container_info* ct = s_process_memory[i].container ?
            container_find_locked(s_process_memory[i].container) : &s_root_budget;
        if (!ct || !ct->borrowers) { bump_unlock(); return 0; }
        --ct->borrowers; memset(&s_process_memory[i],0,sizeof(s_process_memory[i]));
        break;
    }
    bump_unlock(); return 1;
}
static uint32_t default_total_locked(void) {
    const sys_mem_container_info* ct = default_budget_locked();
    return ct->total_size - ct->reserved_size;
}
static void require_known_quota_locked(const sys_mem_container_info* ct) {
    if (ct == &s_root_budget && !s_root_quota_known) {
        bump_unlock();
        fprintf(stderr,"[native-blocked] original system boot memory quota is unavailable; verified boot allocation required\n");
        fflush(stderr); ps3_native_stop();
    }
}
static uint32_t default_available_locked(void) {
    const sys_mem_container_info* ct = default_budget_locked();
    if (ct->used_size > ct->total_size || ct->reserved_size > ct->used_size) {
        fprintf(stderr, "[native-blocked] LV2 memory-container accounting invariant\n");
        fflush(stderr); ps3_native_stop();
    }
    return ct->total_size - ct->used_size;
}

int sys_memory_reserve_spu_contexts(uint32_t size)
{
    bump_lock();
    if (size > default_available_locked()) {
        require_known_quota_locked(default_budget_locked()); bump_unlock(); return 0;
    }
    default_budget_locked()->used_size += size;
    if (!memory_process()) s_root_spu_reserved += size;
    else for (unsigned i=0; i<64; ++i)
        if (s_process_memory[i].process == memory_process()) s_process_memory[i].spu_reserved += size;
    bump_unlock();
    return 1;
}

int32_t sys_memory_charge_image(uint32_t container, uint32_t size, uint32_t* token)
{
    if (!token || !size || (size & 0xFFFF)) return (int32_t)CELL_EINVAL;
    bump_lock();
    sys_mem_container_info* ct=container ? container_find_locked(container) : default_budget_locked();
    if (!ct) { bump_unlock(); return (int32_t)CELL_ESRCH; }
    if (size > ct->total_size-ct->used_size) {
        require_known_quota_locked(ct); bump_unlock(); return (int32_t)CELL_ENOMEM;
    }
    int slot=-1;
    for (int i=0;i<SYS_MEMORY_ALLOC_MAX;++i) if (!s_image_charges[i].size) { slot=i; break; }
    if (slot<0) { bump_unlock(); return (int32_t)CELL_ENOMEM; }
    s_image_charges[slot]=(image_charge){size,ct->id,memory_process()};
    ct->used_size+=size; *token=(uint32_t)slot+1;
    bump_unlock(); return CELL_OK;
}
void sys_memory_release_image(uint32_t token)
{
    bump_lock();
    image_charge* charge=token && token<=SYS_MEMORY_ALLOC_MAX ? &s_image_charges[token-1] : NULL;
    sys_mem_container_info* ct=charge && charge->container ? container_find_locked(charge->container) : &s_root_budget;
    if (!charge || !charge->size || charge->process!=memory_process() || !ct || ct->used_size<charge->size) {
        bump_unlock(); fprintf(stderr,"[native-blocked] invalid original image memory release\n");
        fflush(stderr); ps3_native_stop();
    }
    ct->used_size-=charge->size; memset(charge,0,sizeof(*charge));
    bump_unlock();
}

/* ---------------------------------------------------------------------------
 * sys_memory_allocate
 *
 * r3 = size
 * r4 = flags (page size)
 * r5 = pointer to receive allocated address (u32*)
 * -----------------------------------------------------------------------*/
/* Find an aligned gap among live user allocations. Freed blocks are reusable.
 * The small runtime-injected window is reserved even when a port relocates it
 * into this domain, and loaded ELF data/BSS remain owned by the image.
 * Use 64-bit arithmetic for every exclusive range end. */
static uint32_t user_address(uint32_t size, uint32_t alignment)
{
    uint64_t candidate = SYS_MEM_ALLOC_BASE;
    for (;;) {
        candidate = (candidate + alignment - 1u) & ~(uint64_t)(alignment - 1u);
        if (candidate + size > SYS_MEM_ALLOC_END) return 0;
        uint64_t next = s_image_query ? s_image_query(candidate, candidate + size) : candidate;
        uint64_t injected = VM_HLE_INJECT_BASE;
        if (candidate < injected + VM_HLE_INJECT_SIZE && injected < candidate + size &&
            injected + VM_HLE_INJECT_SIZE > next)
            next = injected + VM_HLE_INJECT_SIZE;
        if (candidate < (uint64_t)VM_PPU_TLS_BASE + VM_PPU_TLS_SIZE &&
            VM_PPU_TLS_BASE < candidate + size && (uint64_t)VM_PPU_TLS_BASE + VM_PPU_TLS_SIZE > next)
            next = (uint64_t)VM_PPU_TLS_BASE + VM_PPU_TLS_SIZE;
        for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; ++i) {
            const sys_mem_alloc_info* a = &g_sys_mem_allocs[i];
            uint64_t end = (uint64_t)a->addr + a->size;
            if (a->active && a->process == memory_process() && candidate < end && a->addr < candidate + size && end > next)
                next = end;
        }
        if (next == candidate) return (uint32_t)candidate;
        candidate = next;
    }
}

/* sys_memory_allocate and sys_memory_allocate_from_container share this. cid 0
 * is the process's main pool. A container's memory already came out of that
 * pool when it was created, so its allocations are charged to the container
 * alone (its used_size), checked against its total. */
static int64_t memory_allocate(uint64_t requested, uint64_t flags, uint32_t cid, uint64_t addr_out)
{
    uint32_t alignment = flags == SYS_MEMORY_PAGE_SIZE_1M || flags == 0 ? 0x100000u :
                         flags == SYS_MEMORY_PAGE_SIZE_64K ? 0x10000u : 0;
    if (!alignment) return (int64_t)(int32_t)CELL_EINVAL;
    if (!requested || requested % alignment) return (int64_t)(int32_t)CELL_EALIGN;
    if (requested > UINT32_MAX) return (int64_t)(int32_t)CELL_ENOMEM;
    if (!memory_output_valid(addr_out, 4)) return (int64_t)(int32_t)CELL_EFAULT;
    uint32_t size = (uint32_t)requested;
    bump_lock();
    (void)default_budget_locked();
    sys_mem_container_info* ct = cid ? container_find_locked(cid) : default_budget_locked();
    if (!ct) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    const uint32_t available = ct->total_size - ct->used_size;
    if (size > available) {
        require_known_quota_locked(ct); bump_unlock(); return (int64_t)(int32_t)CELL_ENOMEM;
    }
    int slot = -1;
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; ++i)
        if (!g_sys_mem_allocs[i].active) { slot = i; break; }
    uint32_t addr = slot < 0 ? 0 : user_address(size, alignment);
    if (!addr || memory_commit(addr, size) != CELL_OK) {
        bump_unlock(); return (int64_t)(int32_t)CELL_ENOMEM;
    }
    memset(memory_base() + addr, 0, size);
    sys_mem_alloc_info* a = &g_sys_mem_allocs[slot];
    a->active = 1; a->addr = addr; a->size = size;
    if (slot >= s_allocs_used) s_allocs_used = slot + 1;
    a->container_id = (int32_t)ct->id; a->page_size = alignment; a->process = memory_process();
    ct->used_size += size;
    if (addr + size > g_sys_mem_bump_ptr) g_sys_mem_bump_ptr = addr + size;
    bump_unlock();
    fprintf(stderr, "[sys_memory] allocate(size=0x%X, flags=0x%X, cid=%u) -> 0x%08X\n", size, (unsigned)flags, cid, addr);
    if (addr_out) write_be32(addr_out, addr);
    return CELL_OK;
}

int64_t sys_memory_allocate(ppu_context* ctx)
{
    return memory_allocate(LV2_ARG_U64(ctx, 0), LV2_ARG_U64(ctx, 1), 0, LV2_ARG_U64(ctx, 2));
}

/* ---------------------------------------------------------------------------
 * sys_memory_allocate_from_container (syscall 350)
 *
 * r3 = size, r4 = container id, r5 = flags, r6 = pointer to receive the address
 *
 * Was unregistered. MLB The Show 16 builds its animation and movie buffer pools
 * ("SharedMemContAnim", "SharedMemContMovie") in containers carved from the
 * default one; with no allocation the pool stayed empty and loading a match
 * called a method on a NULL buffer.
 * -----------------------------------------------------------------------*/
int64_t sys_memory_allocate_from_container(ppu_context* ctx)
{
    uint32_t cid = LV2_ARG_U32(ctx, 1);
    if (cid == SYS_MEMORY_CONTAINER_DEFAULT)
        return memory_allocate(LV2_ARG_U64(ctx, 0), LV2_ARG_U64(ctx, 2), 0, LV2_ARG_U64(ctx, 3));
    if (!cid) return (int64_t)(int32_t)CELL_ESRCH;
    return memory_allocate(LV2_ARG_U64(ctx, 0), LV2_ARG_U64(ctx, 2), cid, LV2_ARG_U64(ctx, 3));
}

/* ---------------------------------------------------------------------------
 * sys_memory_free
 *
 * r3 = address
 * -----------------------------------------------------------------------*/
int64_t sys_memory_free(ppu_context* ctx)
{
    uint32_t addr = LV2_ARG_U32(ctx, 0);
    bump_lock();
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; i++) {
        if (g_sys_mem_allocs[i].active && g_sys_mem_allocs[i].process == memory_process() && g_sys_mem_allocs[i].addr == addr) {
            /* The container is still active: one with live allocations
             * cannot be destroyed. */
            const int32_t cid = g_sys_mem_allocs[i].container_id;
            sys_mem_container_info* ct = cid > 0 ? container_find_locked((uint32_t)cid) : &s_root_budget;
            if (!ct || ct->used_size < g_sys_mem_allocs[i].size) { bump_unlock(); return (int32_t)CELL_EINVAL; }
#ifdef PS3_NATIVE_STRICT
            if (memory_process() && !guest_process_unmap(addr, g_sys_mem_allocs[i].size)) {
                bump_unlock(); return (int32_t)CELL_EBUSY;
            }
#endif
            ct->used_size -= g_sys_mem_allocs[i].size;
            g_sys_mem_allocs[i].active = 0;
            sys_memory_backing_removed();
            bump_unlock(); return CELL_OK;
        }
    }
    bump_unlock();
    return (int64_t)(int32_t)CELL_EINVAL;
}

/* ---------------------------------------------------------------------------
 * sys_memory_get_user_memory_size
 *
 * r3 = pointer to output struct: { u32 total, u32 available }
 * -----------------------------------------------------------------------*/
int64_t sys_memory_get_user_memory_size(ppu_context* ctx)
{
    uint64_t out = LV2_ARG_U64(ctx, 0);
    if (!memory_output_valid(out, 8)) return (int64_t)(int32_t)CELL_EFAULT;
    bump_lock();
    require_known_quota_locked(default_budget_locked());
    write_be32((uint32_t)out, default_total_locked());
    write_be32((uint32_t)out + 4, default_available_locked());
    bump_unlock();
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_memory_get_page_attribute (syscall 351 / 0x15F)
 *
 * r3 = address to query
 * r4 = pointer to sys_page_attribute_t:
 *        +0x00 attribute   (u64)
 *        +0x08 access_right(u64)
 *        +0x10 page_size   (u32)   <- the field titles actually check
 *        +0x14 pad         (u32)
 *
 * Was unimplemented (fell through to the return-0 stub), so the output struct
 * was never filled -> callers reading page_size got stack garbage. Dantelion2's
 * graphics init (func_009F6D40) queries a 1MB-page buffer and only proceeds to
 * construct a sub-object when page_size == 0x100000; the stub made it take the
 * failure path, leaving that sub-object NULL -> later null-deref crash.
 * -----------------------------------------------------------------------*/
int64_t sys_memory_get_page_attribute(ppu_context* ctx)
{
    uint32_t addr     = LV2_ARG_U32(ctx, 0);
    uint32_t attr_out = LV2_ARG_PTR(ctx, 1);

    /* Report the page size of the allocation containing addr. */
    uint32_t page_size = 0x10000;  /* default 64K */
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; i++) {
        if (g_sys_mem_allocs[i].active && g_sys_mem_allocs[i].process == memory_process() &&
            addr >= g_sys_mem_allocs[i].addr &&
            addr <  g_sys_mem_allocs[i].addr + g_sys_mem_allocs[i].size) {
            page_size = g_sys_mem_allocs[i].page_size ? g_sys_mem_allocs[i].page_size : 0x10000;
            break;
        }
    }

    if (attr_out != 0) {
        write_be32(attr_out + 0x00, 0);          /* attribute    (hi) */
        write_be32(attr_out + 0x04, 0x00040000); /* attribute    (lo) PROT_READ_WRITE-ish */
        write_be32(attr_out + 0x08, 0);          /* access_right (hi) */
        write_be32(attr_out + 0x0C, 0x00000008); /* access_right (lo) PPU_THREAD-ish */
        write_be32(attr_out + 0x10, page_size);  /* page_size */
        write_be32(attr_out + 0x14, 0);          /* pad */
    }
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_memory_container_create
 *
 * r3 = pointer to receive container ID (u32*)
 * r4 = size
 *
 * The container's memory is taken out of the default pool here, as LV2 does:
 * what the title reads back as the default pool's free size drops by it, and
 * the pool answers ENOMEM when it does not have that much left.
 * -----------------------------------------------------------------------*/
int64_t sys_memory_container_create(ppu_context* ctx)
{
    const uint64_t out = LV2_ARG_U64(ctx, 0);
    /* Original LV2 rounds container reservations down to complete 1 MiB units. */
    const uint64_t size = LV2_ARG_U64(ctx, 1) & ~UINT64_C(0xFFFFF);
    if (!size || size > UINT32_MAX) return (int64_t)(int32_t)CELL_ENOMEM;
    if (!memory_output_valid(out, 4)) return (int64_t)(int32_t)CELL_EFAULT;
    bump_lock();
#ifdef PS3_NATIVE_STRICT
    unsigned created = 0;
    for (int i=0; i<SYS_MEMORY_CONTAINER_MAX; ++i)
        created += g_sys_mem_containers[i].active && g_sys_mem_containers[i].process == memory_process();
    if (created >= 10) {
        bump_unlock();
        // 4.93 0x79AB8..0x79B24 consults a privilege policy before its limit of ten.
        fprintf(stderr,"[native-blocked] memory-container resource-limit privilege policy requires audit\n");
        fflush(stderr); ps3_native_stop();
    }
#endif
    if (size > default_available_locked()) {
        require_known_quota_locked(default_budget_locked()); bump_unlock(); return (int64_t)(int32_t)CELL_ENOMEM;
    }
    // 4.93 0x272664..0x2727B8 uses slots 1..15 and type 0x3F.
    // Slot numbers can be reused after destruction; lookup at 0x270770 has no generation.
    int slot = -1;
    for (unsigned i=0; i<15; ++i) {
        const unsigned candidate = (s_next_container_id-1+i)%15;
        if (!g_sys_mem_containers[candidate].active) { slot = (int)candidate; break; }
    }
    if (slot < 0) { bump_unlock(); return (int64_t)(int32_t)CELL_EAGAIN; }
    sys_mem_container_info* ct = &g_sys_mem_containers[slot];
    sys_mem_container_info* parent = default_budget_locked();
    memset(ct, 0, sizeof(*ct));
    ct->id = 0x3F000001u + (uint32_t)slot;
    s_next_container_id = ((uint32_t)slot+1)%15+1;
    ct->total_size = (uint32_t)size; ct->used_size = 0; ct->active = 1;
    ct->parent_id = parent->id; ct->process = memory_process();
    parent->used_size += (uint32_t)size; parent->reserved_size += (uint32_t)size;
    write_be32((uint32_t)out, ct->id);
    bump_unlock();
    return CELL_OK;
}

int64_t sys_memory_container_destroy(ppu_context* ctx)
{
    bump_lock();
    sys_mem_container_info* ct = container_find_locked(LV2_ARG_U32(ctx, 0));
    if (!ct) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    if (ct->used_size || ct->borrowers) { bump_unlock(); return (int64_t)(int32_t)CELL_EBUSY; }
    sys_mem_container_info* parent = ct->parent_id ? container_find_locked(ct->parent_id) : &s_root_budget;
    if (!parent || parent->used_size < ct->total_size || parent->reserved_size < ct->total_size) {
        bump_unlock(); return (int64_t)(int32_t)CELL_EBUSY;
    }
    parent->used_size -= ct->total_size; parent->reserved_size -= ct->total_size;
    ct->active = 0;
    bump_unlock();
    return CELL_OK;
}

int64_t sys_memory_container_get_size(ppu_context* ctx)
{
    const uint64_t out = LV2_ARG_U64(ctx, 0);
    const uint32_t cid = LV2_ARG_U32(ctx, 1);
    const int output_valid = memory_output_valid(out, 8);
    bump_lock();
    sys_mem_container_info* ct = container_find_locked(cid);
    if (cid != SYS_MEMORY_CONTAINER_DEFAULT && !ct) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    if (!output_valid) { bump_unlock(); return (int64_t)(int32_t)CELL_EFAULT; }
    if (!ct) require_known_quota_locked(default_budget_locked());
    write_be32((uint32_t)out, ct ? ct->total_size - ct->reserved_size : default_total_locked());
    write_be32((uint32_t)out + 4, ct ? ct->total_size - ct->used_size : default_available_locked());
    bump_unlock();
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_allocate_address
 *
 * r3 = size
 * r4 = flags
 * r5 = alignment
 * r6 = pointer to receive address (u32*)
 * -----------------------------------------------------------------------*/
/* Mapper reservation and legacy direct mapping share their own cursor.
 * Called with the allocator lock held. */
static uint32_t mapper_address(uint64_t requested, uint64_t alignment)
{
    if (!requested || requested > UINT32_MAX || !alignment ||
        alignment > UINT32_MAX || (alignment & (alignment - 1u))) return 0;
    uint64_t addr = ((uint64_t)SYS_MAPPER_BASE + alignment - 1u) & ~(alignment - 1u);
    uint64_t size = (requested + VM_PAGE_SIZE - 1u) & ~(uint64_t)(VM_PAGE_SIZE - 1u);
    /* A reservation owns its entire aligned span. Recheck after every skip:
     * an alignment adjustment can move it into another runtime-owned window. */
    const uint64_t reserved[][2] = {
        { VM_HLE_HEAP_BASE, (uint64_t)VM_HLE_HEAP_BASE + VM_HLE_HEAP_SIZE },
        { VM_AUDIO_BASE, (uint64_t)VM_AUDIO_BASE + VM_AUDIO_SIZE },
        { VM_RSX_DEVICE_BASE, (uint64_t)VM_RSX_DEVICE_BASE + VM_RSX_DEVICE_SIZE },
        { VM_RSX_CONTEXT_BASE, (uint64_t)VM_RSX_CONTEXT_BASE + VM_RSX_CONTEXT_SIZE },
        { VM_SYS_VM_BASE, (uint64_t)VM_SYS_VM_BASE + VM_SYS_VM_SIZE },
        { VM_HLE_INJECT_BASE, (uint64_t)VM_HLE_INJECT_BASE + VM_HLE_INJECT_SIZE }
    };
    for (;;) {
        uint64_t next = s_image_query ? s_image_query(addr, addr + size) : addr;
        for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i) {
            const mapper_reservation* r = &s_mapper_reservations[i];
            if (r->start && r->process == memory_process() && addr < r->end && r->start < addr+size && r->end > next)
                next = r->end;
        }
        for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); ++i)
            if (addr < reserved[i][1] && reserved[i][0] < addr + size &&
                reserved[i][1] > next) next = reserved[i][1];
        if (next == addr) break;
        addr = (next + alignment - 1u) & ~(alignment - 1u);
    }
    if (!size || addr + size > SYS_MAPPER_END)
        return 0;
#ifndef PS3_NATIVE_STRICT
    if (memory_commit((uint32_t)addr, (uint32_t)size) != CELL_OK) return 0;
#endif
    s_mapper_bump_ptr = (uint32_t)(addr + size);
    return (uint32_t)addr;
}

int64_t sys_mmapper_allocate_address(ppu_context* ctx)
{
    uint64_t size = LV2_ARG_U64(ctx, 0);
    uint64_t alignment = LV2_ARG_U64(ctx, 2);
    uint32_t out = LV2_ARG_PTR(ctx, 3);
    if (!out || out > UINT32_MAX - 3u) return (int64_t)(int32_t)CELL_EFAULT;
    if (!size) return (int64_t)(int32_t)CELL_EINVAL;
    if (size & 0xFFFFFFFu) return (int64_t)(int32_t)CELL_EALIGN;
    if (size > UINT32_MAX) return (int64_t)(int32_t)CELL_ENOMEM;
    if (!alignment) alignment = 0x10000000u;
    if (alignment != 0x10000000u && alignment != 0x20000000u &&
        alignment != 0x40000000u && alignment != 0x80000000u)
        return (int64_t)(int32_t)CELL_EALIGN;
    bump_lock();
    int slot = -1;
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; ++i)
        if (!s_mapper_reservations[i].start) { slot = i; break; }
    uint32_t addr = slot < 0 ? 0 : mapper_address(size, alignment);
    if (addr) {
        mapper_reservation* r = &s_mapper_reservations[slot];
        r->start = r->next = addr; r->end = s_mapper_bump_ptr;
        r->process = memory_process();
    }
    bump_unlock();
    if (!addr) return (int64_t)(int32_t)CELL_ENOMEM;
    if (out) write_be32(out, addr);
    return CELL_OK;
}

/* Claim a mapped block inside the caller's existing reservation. The loader's
 * search-and-map bridge and the allocator share this ownership bookkeeping,
 * so an unsuccessful request leaves all reservation cursors unchanged. */
int64_t sys_mmapper_search_map_address(uint32_t start, uint32_t size, uint32_t* out)
{
    if (!out || !size) return (int64_t)(int32_t)CELL_EINVAL;
    bump_lock();
    mapper_reservation* found = NULL;
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; ++i) {
        mapper_reservation* r = &s_mapper_reservations[i];
        if (r->start && r->process == memory_process() && ((!start && !found) || (start >= r->start && start < r->end))) {
            found = r; if (start) break;
        }
    }
    if (!found) {
        bump_unlock(); return (int64_t)(int32_t)CELL_EINVAL;
    }
    uint64_t addr = found->next;
    if (start > addr) addr = start;
    addr = (addr + 0xFFFFFu) & ~0xFFFFFull;
    uint64_t end = (addr + size + 0xFFFFFu) & ~0xFFFFFull;
    if (end > found->end || memory_commit((uint32_t)addr, size) != CELL_OK) {
        bump_unlock(); return (int64_t)(int32_t)CELL_ENOMEM;
    }
    found->next = (uint32_t)end;
    *out = (uint32_t)addr;
    bump_unlock(); return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_free_address
 *
 * r3 = address
 * -----------------------------------------------------------------------*/
int64_t sys_mmapper_free_address(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    // Retail 4.93 0x78720 truncates the address; 0x78698 rejects absent regions.
    const uint32_t address = LV2_ARG_U32(ctx,0);
    bump_lock();
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i) {
        mapper_reservation* r = &s_mapper_reservations[i];
        if (r->start != address || !r->start || r->process != memory_process()) continue;
        int mapped = r->next != r->start;
        for (int j=0; j<SYS_MMAPPER_SHARED_MAX; ++j) {
            const sys_mmapper_shared_info* s = &g_sys_mmapper_shared[j];
            mapped |= s->active && s->process == memory_process() && s->addr >= r->start && s->addr < r->end;
        }
        if (mapped) {
            bump_unlock();
            fprintf(stderr,"[native-blocked] mapper reservation release requires verified unmap of live backing\n");
            fflush(stderr); ps3_native_stop();
        }
        memset(r,0,sizeof(*r)); bump_unlock(); return CELL_OK;
    }
    bump_unlock(); return (int32_t)CELL_EINVAL;
#else
    /* uint32_t addr = LV2_ARG_U32(ctx, 0); */
    (void)ctx;
    /* In our bump allocator we don't actually free, just acknowledge */
    return CELL_OK;
#endif
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_allocate_shared_memory
 *
 * r3 = key
 * r4 = size
 * r5 = flags
 * r6 = pointer to receive shared mem ID (u32*)
 * -----------------------------------------------------------------------*/
static int64_t mapper_allocate_shared(ppu_context* ctx, const sys_mmapper_access* access, uint32_t count)
{
    uint64_t creator_authority = 0;
#ifdef PS3_NATIVE_STRICT
    if (count) creator_authority = ppu_process_own_authority();
#endif
    uint64_t key      = LV2_ARG_U64(ctx, 0);
    uint64_t size64   = LV2_ARG_U64(ctx, 1);
    uint64_t flags    = LV2_ARG_U64(ctx, 2);
    uint32_t id_out   = LV2_ARG_PTR(ctx, 3);
    if (!id_out || id_out > UINT32_MAX - 3u) return (int64_t)(int32_t)CELL_EFAULT;
    uint32_t page = (flags & 0xF00u) == 0x200 ? 0x10000u : 0x100000u;
    if ((flags & ~0xCF0Full) || ((flags & 0xF00u) != 0 && (flags & 0xF00u) != 0x200 && (flags & 0xF00u) != 0x400))
        return (int64_t)(int32_t)CELL_EINVAL;
    if (!size64 || size64 % page) return (int64_t)(int32_t)CELL_EALIGN;
    if (size64 > UINT32_MAX) return (int64_t)(int32_t)CELL_ENOMEM;
#ifdef PS3_NATIVE_STRICT
    if ((flags & 0xF) != 0 && (flags & 0xF) != 0xF) {
        fprintf(stderr, "[native-blocked] restricted shared-memory access rights are unsupported\n"); fflush(stderr); ps3_native_stop();
    }
#endif
    uint32_t size = (uint32_t)size64;
    bump_lock();
    if (key != 0xFFFF000000000000ull) {
        for (int i = 0; i < SYS_MMAPPER_SHARED_MAX; ++i) {
            const sys_mmapper_shared_info* old = &g_sys_mmapper_shared[i];
            if (!old->active || old->key != key) continue;
            /* LV2 rejects exclusive creation first, then checks the existing
             * object's geometry. This process already holds its public ID. */
            int64_t result = (flags & 0xC000u) == 0xC000u ? (int32_t)CELL_EEXIST :
                old->size != size || old->alignment != page ? (int32_t)CELL_EPERM : (int32_t)CELL_EEXIST;
            bump_unlock(); return result;
        }
        /* LV2 7B1BC: absent names require creation bit 0x8000; otherwise ESRCH.
         * A missing system-service object is never replaced with a zero page. */
        if (!(flags & 0x8000u)) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    }
    if (size > default_available_locked()) {
        require_known_quota_locked(default_budget_locked()); bump_unlock(); return (int64_t)(int32_t)CELL_ENOMEM;
    }
    int slot = -1;
    for (int i = 0; i < SYS_MMAPPER_SHARED_MAX; i++) {
        if (!g_sys_mmapper_shared[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        bump_unlock();
        return (int64_t)(int32_t)CELL_EAGAIN;
    }

    sys_mmapper_shared_info* s = &g_sys_mmapper_shared[slot];
    s->active = 1;
    if (slot >= s_shared_used) s_shared_used = slot + 1;
    s->size   = size;
    s->alignment = page;
    s->key    = key;
    s->addr   = 0;
    s->process = memory_process(); s->container_id = default_budget_locked()->id;
    s->access_count = count;
    s->creator_authority = creator_authority;
    if (count) memcpy(s->access, access, count * sizeof(*access));
    default_budget_locked()->used_size += size;
    bump_unlock();

    uint32_t shm_id = (uint32_t)(slot + 1);
    if (id_out != 0) {
        write_be32(id_out, shm_id);
    }

    return CELL_OK;
}

int64_t sys_mmapper_allocate_shared_memory(ppu_context* ctx) { return mapper_allocate_shared(ctx, NULL, 0); }

int64_t sys_mmapper_allocate_shared_memory_ext(ppu_context* ctx)
{
    // Retail 4.93 0x7BC80: key, size, page flags, 24-byte ACL array,
    // signed count (1..16), output ID. 0x78458 validates the permission codes.
    const uint64_t flags = LV2_ARG_U64(ctx, 2), input = LV2_ARG_U64(ctx, 3);
    const int32_t count = (int32_t)LV2_ARG_U32(ctx, 4);
    const uint64_t output = LV2_ARG_U64(ctx, 5);
    if (!LV2_ARG_U64(ctx, 1)) return (int32_t)CELL_EALIGN;
    if (flags != 0 && flags != 0x200 && flags != 0x400) return (int32_t)CELL_EINVAL;
    const uint32_t page = flags == 0x200 ? 0x10000u : 0x100000u;
    if (LV2_ARG_U64(ctx, 1) % page) return (int32_t)CELL_EALIGN;
    if (count <= 0 || count > 16) return (int32_t)CELL_EINVAL;
    if (!memory_output_valid(input, (uint32_t)count * 24) || !memory_output_valid(output, 4)) return (int32_t)CELL_EFAULT;
    sys_mmapper_access access[16];
    for (int i=0; i<count; ++i) {
        uint64_t words[3] = {0,0,0};
        const uint8_t* bytes = memory_base() + (uint32_t)input + i*24;
        for (int j=0; j<24; ++j) words[j/8] = (words[j/8] << 8) | bytes[j];
        access[i].authority=words[0]; access[i].mask=words[1]; access[i].rights=words[2];
        if (words[2] != 0 && words[2] != 1 && words[2] != 3 && words[2] != 5) return (int32_t)CELL_EPERM;
        if (words[2] == 5) {
            fprintf(stderr,"[native-blocked] shared-memory ACL mode 5 needs the original process privilege check\n");
            fflush(stderr); ps3_native_stop();
        }
    }
    ppu_context request = *ctx;
    request.gpr[5] = flags | 0xC000u;
    request.gpr[6] = output;
    return mapper_allocate_shared(&request, access, (uint32_t)count);
}

uint32_t sys_mmapper_shared_size(uint32_t id)
{
    bump_lock();
    uint32_t size = id && id <= SYS_MMAPPER_SHARED_MAX && g_sys_mmapper_shared[id - 1].active
        ? g_sys_mmapper_shared[id - 1].size : 0;
    bump_unlock();
    return size;
}

int sys_memory_range_backed(uint32_t address, uint32_t size)
{
    uint64_t cursor = address, end = cursor + size;
    if (!size || end > 0x100000000ull) return 0;
    const uint64_t process = memory_process();
#ifdef __ANDROID__
    /* The game's own locks are checked here on every call, always at the same few addresses. */
    static _Thread_local struct { uint32_t address, size; unsigned generation; } remembered[64];
    const unsigned generation = __atomic_load_n(&s_backed_generation, __ATOMIC_ACQUIRE);
    const unsigned slot = (address >> 2 ^ address >> 8) & 63u;
    if (!process && remembered[slot].generation == generation && remembered[slot].address == address &&
        remembered[slot].size == size) return 1;
#endif
    bump_lock();
    while (cursor < end) {
        uint64_t covered = s_image_query ? s_image_query(cursor, cursor + 1) : cursor;
        for (int i = 0; i < s_allocs_used; ++i) {
            const sys_mem_alloc_info* a = &g_sys_mem_allocs[i];
            uint64_t limit = (uint64_t)a->addr + a->size;
            if (a->active && a->process == process && a->addr <= cursor && cursor < limit && limit > covered) covered = limit;
        }
        for (int i = 0; i < s_shared_used; ++i) {
            const sys_mmapper_shared_info* a = &g_sys_mmapper_shared[i];
            uint64_t limit = (uint64_t)a->addr + a->size;
            if (a->active && a->process == process && a->addr && a->addr <= cursor && cursor < limit && limit > covered) covered = limit;
        }
        if (covered <= cursor) { bump_unlock(); return 0; }
        cursor = covered;
    }
    bump_unlock();
#ifdef __ANDROID__
    if (!process) { remembered[slot].address = address; remembered[slot].size = size; remembered[slot].generation = generation; }
#endif
    return 1;
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_allocate_memory (lv2 341)
 *
 * r3 = pointer to receive the allocated address (u32*)
 * r4 = size
 *
 * The ABI here was read off the caller rather than a header. GT5P's PDI device
 * worker calls this the moment it starts -- func_00941808 loads r3 with a
 * pointer and r4 with 0x300000, issues the syscall, retries on any non-zero
 * result, and on success immediately does `lwz r29, 0(r29)`, reading back
 * through the pointer it passed in r3.
 *
 * Answering CELL_OK without writing anything is the worst of both worlds: the
 * worker believes it has three megabytes, reads a null buffer back, and exits
 * on the spot -- which leaves the packed-filesystem device with no worker at
 * all and stalls asset loading. Answering an error is worse still, because the
 * caller retries forever.
 *
 * The flat VM has no distinction between reserving and mapping, so this hands
 * back committed guest memory directly and sys_mmapper_allocate_memory_from_
 * container below accepts it as already mapped.
 * -----------------------------------------------------------------------*/
int64_t sys_mmapper_allocate_memory(ppu_context* ctx)
{
    uint32_t addr_out = LV2_ARG_PTR(ctx, 0);
    uint32_t size     = LV2_ARG_U32(ctx, 1);

    if (size == 0)
        return (int64_t)(int32_t)CELL_EINVAL;

    bump_lock();
    uint32_t addr = mapper_address(size, VM_PAGE_SIZE);
    bump_unlock();
    if (!addr) return (int64_t)(int32_t)CELL_ENOMEM;

    if (addr_out != 0)
        write_be32(addr_out, addr);

    { static int n = 0; if (PS3_LOG_FIRST(n, 4))
        fprintf(stderr, "[sys_memory] mmapper_allocate_memory size=0x%X -> 0x%08X\n",
                size, addr); }

    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_allocate_memory_from_container (lv2 342)
 *
 * The same allocation charged to a container. GT5P calls it straight after 341
 * with the address 341 handed back, so with a flat VM there is nothing further
 * to do -- the memory is already committed and addressable.
 * -----------------------------------------------------------------------*/
int64_t sys_mmapper_allocate_memory_from_container(ppu_context* ctx)
{
    (void)ctx;
    return CELL_OK;
}

/* ---------------------------------------------------------------------------
 * sys_mmapper_map_shared_memory
 *
 * r3 = address (where to map)
 * r4 = shared mem ID
 * r5 = flags
 * -----------------------------------------------------------------------*/
static int64_t mapper_map_shared(ppu_context* ctx, int search)
{
    uint32_t addr   = LV2_ARG_U32(ctx, 0);
    uint32_t shm_id = LV2_ARG_U32(ctx, 1);
    const uint64_t output = LV2_ARG_U64(ctx, 3);
    if (search && !memory_output_valid(output, 4)) return (int32_t)CELL_EFAULT;
    /* uint32_t flags = LV2_ARG_U32(ctx, 2); */
#ifdef PS3_NATIVE_STRICT
    uint64_t access = LV2_ARG_U64(ctx, 2);
    if (access != 0 && access != 0xF && access != 0x40000 && access != 0x4000F) {
        fprintf(stderr, "[native-blocked] unsupported mapped-memory protection\n"); fflush(stderr); ps3_native_stop();
    }
#endif

    bump_lock();
    if (shm_id == 0 || shm_id > SYS_MMAPPER_SHARED_MAX) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    sys_mmapper_shared_info* s = &g_sys_mmapper_shared[shm_id - 1];
    if (!s->active) { bump_unlock(); return (int64_t)(int32_t)CELL_ESRCH; }
    if (s->process != memory_process()) {
        bump_unlock();
        fprintf(stderr, "[native-blocked] cross-process shared-memory mapping requires verified references and backing\n");
        fflush(stderr); ps3_native_stop();
    }
    // 0x780DC: the creator bypasses the ACL only when it has no exact entry.
    // Otherwise 0x3374/0x3080 use the first masked authority match and require
    // all requested rights (read/write = 3). Other process references stay blocked.
    int check_access = 0;
    for (uint32_t i=0; i<s->access_count; ++i)
        check_access |= s->access[i].authority == s->creator_authority;
    if (check_access) {
        int allowed = 0;
        for (uint32_t i=0; i<s->access_count; ++i) {
            const sys_mmapper_access* a = &s->access[i];
            if ((s->creator_authority & a->mask) != (a->authority & a->mask)) continue;
            allowed = (a->rights & 3) == 3; break;
        }
        if (!allowed) { bump_unlock(); return (int32_t)CELL_EPERM; }
    }
    if (s->addr) {
        bump_unlock();
#ifdef PS3_NATIVE_STRICT
        fprintf(stderr, "[native-blocked] shared-memory aliases need shared backing\n"); fflush(stderr); ps3_native_stop();
#else
        return (int64_t)(int32_t)CELL_EBUSY;
#endif
    }
    int reserved = 0;
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; ++i) {
        mapper_reservation* r = &s_mapper_reservations[i];
        if (!r->start || r->process != memory_process()) continue;
        if (search) {
            // Retail 4.93 0x733A4 requires the reservation's exact base;
            // 0x655B4 searches its free pages, not an independent bump pool.
            if (addr != r->start) continue;
            uint64_t candidate = r->next;
            for (;;) {
                candidate = (candidate + s->alignment - 1u) & ~(uint64_t)(s->alignment - 1u);
                uint64_t next = candidate;
                for (int j = 0; j < SYS_MMAPPER_SHARED_MAX; ++j) {
                    const sys_mmapper_shared_info* other = &g_sys_mmapper_shared[j];
                    if (other->active && other->process == memory_process() && other->addr &&
                        candidate < (uint64_t)other->addr + other->size && other->addr < candidate + s->size &&
                        (uint64_t)other->addr + other->size > next) next = (uint64_t)other->addr + other->size;
                }
                if (next == candidate) break;
                candidate = next;
            }
            if (candidate + s->size > r->end) { bump_unlock(); return (int32_t)CELL_ENOMEM; }
            addr = (uint32_t)candidate;
            reserved = 1; break;
        }
        if (addr >= r->start && (uint64_t)addr + s->size <= r->end) reserved = 1;
    }
    if (!reserved) { bump_unlock(); return (int64_t)(int32_t)CELL_EINVAL; }
    if (addr % s->alignment) { bump_unlock(); return (int64_t)(int32_t)CELL_EALIGN; }
    for (int i = 0; i < SYS_MMAPPER_SHARED_MAX; ++i) {
        sys_mmapper_shared_info* other = &g_sys_mmapper_shared[i];
        if (other->active && other->process == memory_process() && other->addr && addr < (uint64_t)other->addr + other->size && other->addr < (uint64_t)addr + s->size) {
            bump_unlock(); return (int64_t)(int32_t)CELL_EBUSY;
        }
    }

    /* Commit the memory at the specified address */
    int32_t rc;
#ifdef PS3_NATIVE_STRICT
    // search_map may already have committed this process's claimed block.
    if (memory_process() && guest_process_range_backed(addr, s->size)) rc = CELL_OK;
    else
#endif
        rc = memory_commit(addr, s->size);
    if (rc != CELL_OK) {
        bump_unlock();
        return (int64_t)(int32_t)rc;
    }

    s->addr = addr;
    memset(memory_base() + addr, 0, s->size);
    bump_unlock();
    if (search) write_be32((uint32_t)output, addr);

    return CELL_OK;
}

int64_t sys_mmapper_map_shared_memory(ppu_context* ctx) { return mapper_map_shared(ctx, 0); }
int64_t sys_mmapper_search_and_map(ppu_context* ctx) { return mapper_map_shared(ctx, 1); }

/* ---------------------------------------------------------------------------
 * Registration
 * -----------------------------------------------------------------------*/
void sys_memory_init(lv2_syscall_table* tbl)
{
    if (memory_process()) {
        fprintf(stderr, "[native-blocked] a child process cannot reset session memory accounting\n");
        fflush(stderr); ps3_native_stop();
    }
    bump_lock();
#ifdef PS3_NATIVE_STRICT
    int live = s_root_spu_reserved != 0;
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i) live |= s_image_charges[i].size != 0;
    for (unsigned i=0; i<64; ++i) live |= s_process_memory[i].process != 0;
    for (int i=0; i<SYS_MEMORY_ALLOC_MAX; ++i) live |= g_sys_mem_allocs[i].active || s_mapper_reservations[i].start;
    for (int i=0; i<SYS_MEMORY_CONTAINER_MAX; ++i) live |= g_sys_mem_containers[i].active;
    for (int i=0; i<SYS_MMAPPER_SHARED_MAX; ++i) live |= g_sys_mmapper_shared[i].active;
    if (live) {
        bump_unlock();
        fprintf(stderr, "[native-blocked] session memory reset has live reservations\n");
        fflush(stderr); ps3_native_stop();
    }
#endif
    memset(g_sys_mem_allocs,     0, sizeof(g_sys_mem_allocs));
    memset(s_image_charges,0,sizeof(s_image_charges));
    memset(g_sys_mem_containers, 0, sizeof(g_sys_mem_containers));
    memset(g_sys_mmapper_shared, 0, sizeof(g_sys_mmapper_shared));
    sys_memory_backing_removed();
    g_sys_mem_bump_ptr = 0;
    memset(&s_root_budget,0,sizeof(s_root_budget));
    s_root_budget.active = 1; s_root_budget.total_size = SYS_MEM_USER_TOTAL;
    // The bound boot path identifies the original system. The legacy game pool
    // is not evidence of its initial quota: never publish it or fabricate ENOMEM.
    const char* boot_path = getenv("PS3_BOOT_PATH");
    s_root_quota_known = !boot_path || strcmp(boot_path,"/dev_flash/vsh/module/vsh.self");
#ifdef PS3_NATIVE_STRICT
    const char* diagnostic = getenv("PS3_MEMORY_BOOT_DIAGNOSTIC");
    if (diagnostic) {
        const char* sm = getenv("PS3_SM_BOOT_DIAGNOSTIC");
        if (strcmp(diagnostic,"reference") || s_root_quota_known || !sm || strcmp(sm,"reference")) {
            bump_unlock();
            fprintf(stderr,"[native-blocked] memory diagnostic requires the bound VSH and explicit reference SM profile\n");
            fflush(stderr); ps3_native_stop();
        }
        // Maintainer-authorized diagnostic only: RPCS3's quota is not hardware evidence.
        s_root_budget.total_size = 240u * 1024u * 1024u;
        s_root_quota_known = 1;
        fprintf(stderr,"[native-experimental] VSH memory quota 240 MiB: unverified reference value, diagnostic only\n");
        fflush(stderr);
    }
#endif
    s_next_container_id = 1;
    memset(s_process_memory,0,sizeof(s_process_memory)); s_root_spu_reserved = 0;
    s_mapper_bump_ptr = SYS_MAPPER_BASE;
    memset(s_mapper_reservations, 0, sizeof(s_mapper_reservations));
    bump_unlock();

    lv2_syscall_register(tbl, SYS_MEMORY_ALLOCATE,             sys_memory_allocate);
    lv2_syscall_register(tbl, SYS_MEMORY_FREE,                 sys_memory_free);
    lv2_syscall_register(tbl, SYS_MEMORY_GET_USER_MEMORY_SIZE, sys_memory_get_user_memory_size);
    lv2_syscall_register(tbl, SYS_MEMORY_GET_PAGE_ATTRIBUTE,   sys_memory_get_page_attribute);
    lv2_syscall_register(tbl, SYS_MEMORY_CONTAINER_CREATE,     sys_memory_container_create);
    lv2_syscall_register(tbl, SYS_MEMORY_CONTAINER_DESTROY,    sys_memory_container_destroy);
    lv2_syscall_register(tbl, SYS_MEMORY_CONTAINER_GET_SIZE,   sys_memory_container_get_size);
    lv2_syscall_register(tbl, SYS_MEMORY_ALLOCATE_FROM_CONTAINER, sys_memory_allocate_from_container);
    lv2_syscall_register(tbl, SYS_MMAPPER_ALLOCATE_ADDRESS,    sys_mmapper_allocate_address);
    lv2_syscall_register(tbl, SYS_MMAPPER_FREE_ADDRESS,        sys_mmapper_free_address);
    lv2_syscall_register(tbl, SYS_MMAPPER_ALLOCATE_SHARED_MEMORY, sys_mmapper_allocate_shared_memory);
    lv2_syscall_register(tbl, SYS_MMAPPER_MAP_SHARED_MEMORY,  sys_mmapper_map_shared_memory);
    lv2_syscall_register(tbl, SYS_MMAPPER_SEARCH_AND_MAP, sys_mmapper_search_and_map);
    lv2_syscall_register(tbl, 339, sys_mmapper_allocate_shared_memory_ext);
    lv2_syscall_register(tbl, 341, sys_mmapper_allocate_memory);
    lv2_syscall_register(tbl, 342, sys_mmapper_allocate_memory_from_container);
}
