/* ps3recomp - isolated guest address spaces in the existing host runtime. */
#ifndef PS3RECOMP_GUEST_PROCESS_H
#define PS3RECOMP_GUEST_PROCESS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint64_t guest_process_id;
typedef uint64_t guest_shared_id;

/* Zero selects the legacy single-process session. Tokens are never reused. */
guest_process_id guest_process_create(void);
int guest_process_destroy(guest_process_id process);
int guest_process_bind(guest_process_id process);
guest_process_id guest_process_current(void);
uint8_t* guest_process_base(void);
uint8_t* guest_process_image_base(void);
enum guest_process_state_slot { GUEST_PROCESS_PPU_STATE, GUEST_PROCESS_LLE_STATE, GUEST_PROCESS_STATE_COUNT };
void* guest_process_runtime_state(enum guest_process_state_slot slot, void* (*create)(void), void (*destroy)(void*));
int guest_process_map_private(uint32_t address, uint64_t size);
int guest_process_range_backed(uint32_t address, uint64_t size);
int guest_process_unmap(uint32_t address, uint64_t size);
guest_shared_id guest_shared_create(uint64_t size);
int guest_shared_close(guest_shared_id shared);
int guest_process_map_shared(guest_shared_id shared, uint32_t address, uint64_t offset, uint64_t size);
/* A process cannot change under a live AOT frame, including a nonlocal return. */
void guest_process_execution_enter(void);
void guest_process_execution_leave(void);

struct ppu_context;
typedef void (*guest_ppu_function)(struct ppu_context*);
int guest_process_register_function(uint32_t address, guest_ppu_function function);
guest_ppu_function guest_process_lookup_function(uint32_t address);
uint32_t guest_process_function_count(void);
uint64_t guest_process_function_generation(void);
uint32_t guest_process_resolve_host(void* address);
#ifdef __cplusplus
}
#endif
#endif
