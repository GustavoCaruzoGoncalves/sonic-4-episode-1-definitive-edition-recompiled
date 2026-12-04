/* ps3recomp - process-owned VM and AOT registrations; no second executor. */
#include "guest_process.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>
#ifdef PS3_NATIVE_STRICT
extern "C" int sys_memory_release_process(uint64_t);
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#endif

namespace {
constexpr uint64_t space_size = UINT64_C(0x100000000);
struct Backing {
#ifdef _WIN32
    HANDLE handle = nullptr;
    ~Backing() { if (handle) CloseHandle(handle); }
#else
    int handle = -1;
    ~Backing() { if (handle >= 0) close(handle); }
#endif
    uint64_t size = 0;
};
struct Region {
    uint64_t size;
    bool mapped = false;
    std::shared_ptr<Backing> shared;
};
struct Process {
    guest_process_id id = 0;
    uint8_t* base = nullptr;
    std::atomic<unsigned> bindings{0};
    std::mutex memory_mutex;
    std::map<uint64_t, Region> regions;
    std::shared_mutex functions_mutex;
    std::map<uint32_t, guest_ppu_function> functions;
    std::atomic<uint64_t> generation{0};
    uint64_t inverse_generation = UINT64_MAX;
    std::vector<std::pair<uintptr_t, uint32_t>> inverse;
    std::mutex state_mutex;
    std::shared_ptr<void> states[GUEST_PROCESS_STATE_COUNT];
    std::atomic<void*> state_ptrs[GUEST_PROCESS_STATE_COUNT]{};
    ~Process() {
        if (!base) return;
#ifdef _WIN32
        for (const auto& [start, r] : regions) {
            if (r.shared) UnmapViewOfFile(base + start);
            else VirtualFree(base + start, 0, MEM_RELEASE);
        }
#else
        munmap(base, space_size);
#endif
    }
};
std::mutex objects_mutex;
std::map<guest_process_id, std::shared_ptr<Process>> processes;
std::map<guest_shared_id, std::shared_ptr<Backing>> backings;
uint64_t next_process = 1, next_shared = 1;
Process root;
std::atomic<uint32_t> active_bindings{0};
struct Binding {
    std::shared_ptr<Process> process;
    ~Binding() {
        if (process) {
            --process->bindings;
            active_bindings.fetch_sub(1, std::memory_order_release);
        }
    }
};
thread_local Binding binding;
#if defined(_MSC_VER)
static __declspec(thread) unsigned t_execution_depth = 0;
#else
static __thread unsigned t_execution_depth = 0;
#endif
inline Process& current() {
    if (__builtin_expect(active_bindings.load(std::memory_order_relaxed) == 0, 1))
        return root;
    return binding.process ? *binding.process : root;
}
uint64_t page_size() {
#ifdef _WIN32
    SYSTEM_INFO info; GetSystemInfo(&info); return info.dwPageSize;
#else
    const long size = sysconf(_SC_PAGESIZE); return size > 0 ? uint64_t(size) : 0;
#endif
}
bool valid_range(uint64_t address, uint64_t size) {
    const uint64_t page = page_size();
    return page && size && address < space_size && size <= space_size - address &&
        address % page == 0 && size % page == 0;
}
#ifdef _WIN32
using Alloc2 = PVOID (WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, void*, ULONG);
using Map3 = PVOID (WINAPI*)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, void*, ULONG);
using Unmap2 = BOOL (WINAPI*)(HANDLE, PVOID, ULONG);
Alloc2 alloc2() {
    static auto fn = reinterpret_cast<Alloc2>(GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "VirtualAlloc2"));
    return fn;
}
Map3 map3() {
    static auto fn = reinterpret_cast<Map3>(GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "MapViewOfFile3"));
    return fn;
}
Unmap2 unmap2() {
    static auto fn = reinterpret_cast<Unmap2>(GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "UnmapViewOfFile2"));
    return fn;
}
#endif
/* Splits only reserved placeholders; mapped/private ranges are never replaced. */
bool split(Process& p, uint64_t address) {
    if (!address || address == space_size) return true;
    auto it = p.regions.upper_bound(address);
    if (it == p.regions.begin()) return false;
    --it;
    if (it->first == address) return true;
    const uint64_t first = it->first, end = first + it->second.size;
    if (it->second.mapped || address >= end) return false;
#ifdef _WIN32
    if (!VirtualFree(p.base + first, SIZE_T(address - first), MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) return false;
#endif
    it->second.size = address - first;
    p.regions.emplace(address, Region{end - address});
    return true;
}
bool empty_range(Process& p, uint64_t address, uint64_t size) {
    auto it = p.regions.upper_bound(address);
    if (it == p.regions.begin()) return false;
    --it;
    for (; it != p.regions.end() && it->first < address + size; ++it)
        if (it->second.mapped) return false;
    return true;
}
bool placeholder(Process& p, uint64_t address, uint64_t size) {
    if (!empty_range(p, address, size) || !split(p, address) || !split(p, address + size)) return false;
    auto first = p.regions.find(address), end = p.regions.lower_bound(address + size);
    if (std::next(first) != end) {
#ifdef _WIN32
        if (!VirtualFree(p.base + address, SIZE_T(size), MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS)) return false;
#endif
        p.regions.erase(std::next(first), end);
        first->second.size = size;
    }
    return true;
}
}

extern "C" guest_process_id guest_process_create(void) {
    auto p = std::make_shared<Process>();
#ifdef _WIN32
    if (!alloc2() || !map3() || !unmap2()) return 0;
    /* Trim an aligned placeholder without releasing the selected address. */
    uint8_t* reserve = static_cast<uint8_t*>(alloc2()(nullptr, nullptr, space_size * 2,
        MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0));
    if (!reserve) return 0;
    const uintptr_t aligned = (uintptr_t(reserve) + space_size - 1) & ~(space_size - 1);
    const uint64_t prefix = aligned - uintptr_t(reserve);
    if (prefix && !VirtualFree(reserve, SIZE_T(prefix), MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) {
        VirtualFree(reserve, 0, MEM_RELEASE); return 0;
    }
    if (prefix) VirtualFree(reserve, 0, MEM_RELEASE);
    p->base = reinterpret_cast<uint8_t*>(aligned);
    const uint64_t remainder = space_size * 2 - prefix;
    if (remainder > space_size) {
        if (!VirtualFree(p->base, SIZE_T(space_size), MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) {
            VirtualFree(p->base, 0, MEM_RELEASE); p->base = nullptr; return 0;
        }
        VirtualFree(p->base + space_size, 0, MEM_RELEASE);
    }
#else
    void* reserve = mmap(nullptr, space_size * 2, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reserve == MAP_FAILED) return 0;
    const uintptr_t aligned = (uintptr_t(reserve) + space_size - 1) & ~(space_size - 1);
    const uint64_t prefix = aligned - uintptr_t(reserve);
    if (prefix) munmap(reserve, prefix);
    const uint64_t suffix = space_size - prefix;
    if (suffix) munmap(reinterpret_cast<void*>(aligned + space_size), suffix);
    p->base = reinterpret_cast<uint8_t*>(aligned);
#endif
    p->regions.emplace(0, Region{space_size});
    std::lock_guard lock(objects_mutex);
    if (!next_process) return 0;
    p->id = next_process++;
    processes.emplace(p->id, p);
    return p->id;
}
extern "C" int guest_process_destroy(guest_process_id id) {
    std::lock_guard lock(objects_mutex);
    auto it = processes.find(id);
    if (it == processes.end() || it->second->bindings.load()) return 0;
#ifdef PS3_NATIVE_STRICT
    if (!sys_memory_release_process(id)) return 0;
#endif
    processes.erase(it); return 1;
}
extern "C" int guest_process_bind(guest_process_id id) {
    if (t_execution_depth) return 0;
    std::lock_guard lock(objects_mutex);
    std::shared_ptr<Process> next;
    if (id) {
        auto it = processes.find(id);
        if (it == processes.end()) return 0;
        next = it->second; ++next->bindings;
    }
    if (binding.process) {
        --binding.process->bindings;
        active_bindings.fetch_sub(1, std::memory_order_release);
    }
    if (next) active_bindings.fetch_add(1, std::memory_order_release);
    binding.process = std::move(next);
    return 1;
}
extern "C" guest_process_id guest_process_current(void) {
    if (!active_bindings.load(std::memory_order_acquire)) return 0;
    return current().id;
}
extern "C" uint8_t* guest_process_base(void) { return current().base; }
extern "C" uint8_t* guest_process_image_base(void) {
    if (!binding.process) {
        std::fprintf(stderr, "[native-blocked] process AOT image entered without its guest address space\n");
        std::fflush(stderr); std::abort();
    }
    return binding.process->base;
}
extern "C" void* guest_process_runtime_state(guest_process_state_slot slot, void* (*create)(void), void (*destroy)(void*)) {
    if (slot < 0 || slot >= GUEST_PROCESS_STATE_COUNT || !create || !destroy) return nullptr;
    auto& p = current();
    if (void* cached = p.state_ptrs[slot].load(std::memory_order_acquire)) return cached;
    std::lock_guard lock(p.state_mutex);
    auto& state = p.states[slot];
    if (!state) state = std::shared_ptr<void>(create(), destroy);
    void* ptr = state.get();
    p.state_ptrs[slot].store(ptr, std::memory_order_release);
    return ptr;
}
extern "C" void guest_process_execution_enter(void) { ++t_execution_depth; }
extern "C" void guest_process_execution_leave(void) {
    if (!t_execution_depth) std::abort();
    --t_execution_depth;
}
extern "C" int guest_process_map_private(uint32_t address, uint64_t size) {
    auto& p = current();
    if (!p.base || !valid_range(address, size)) return 0;
    std::lock_guard lock(p.memory_mutex);
    if (!placeholder(p, address, size)) return 0;
#ifdef _WIN32
    if (!alloc2()(nullptr, p.base + address, SIZE_T(size), MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER,
                  PAGE_READWRITE, nullptr, 0)) return 0;
#else
    if (mmap(p.base + address, size, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return 0;
#endif
    p.regions.at(address).mapped = true; return 1;
}
extern "C" int guest_process_range_backed(uint32_t address, uint64_t size) {
    auto& p = current();
    if (!p.base || !size || size > space_size - address) return 0;
    std::lock_guard lock(p.memory_mutex);
    auto it = p.regions.upper_bound(address);
    if (it == p.regions.begin()) return 0;
    --it;
    uint64_t cursor = address;
    for (; it != p.regions.end() && cursor < uint64_t(address) + size; ++it) {
        if (it->first > cursor || !it->second.mapped) return 0;
        cursor = it->first + it->second.size;
    }
    return cursor >= uint64_t(address) + size;
}
extern "C" int guest_process_unmap(uint32_t address, uint64_t size) {
    auto& p = current();
    if (!p.base || !valid_range(address, size)) return 0;
    std::lock_guard lock(p.memory_mutex);
    auto it = p.regions.find(address);
    if (it == p.regions.end() || it->second.size != size || !it->second.mapped) return 0;
#ifdef _WIN32
    const bool ok = it->second.shared ? !!unmap2()(GetCurrentProcess(), p.base + address, MEM_PRESERVE_PLACEHOLDER) :
        !!VirtualFree(p.base + address, SIZE_T(size), MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
    if (!ok) return 0;
#else
    if (mmap(p.base + address, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return 0;
#endif
    it->second = Region{size}; return 1;
}
extern "C" guest_shared_id guest_shared_create(uint64_t size) {
    if (!valid_range(0, size)) return 0;
    auto backing = std::make_shared<Backing>(); backing->size = size;
#ifdef _WIN32
    backing->handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
        DWORD(size >> 32), DWORD(size), nullptr);
    if (!backing->handle) return 0;
#else
    const char* tmp = std::getenv("TMPDIR");
    if (!tmp || !tmp[0]) tmp = "/data/local/tmp";
    char path[512];
    std::snprintf(path, sizeof path, "%s/ps3recomp-shared-XXXXXX", tmp);
    backing->handle = mkstemp(path);
    if (backing->handle < 0) return 0;
    unlink(path);
    if (ftruncate(backing->handle, off_t(size))) return 0;
#endif
    std::lock_guard lock(objects_mutex);
    if (!next_shared) return 0;
    const auto id = next_shared++; backings.emplace(id, backing); return id;
}
extern "C" int guest_shared_close(guest_shared_id id) {
    std::lock_guard lock(objects_mutex); return int(backings.erase(id));
}
extern "C" int guest_process_map_shared(guest_shared_id id, uint32_t address, uint64_t offset, uint64_t size) {
    auto& p = current();
    if (!p.base || !valid_range(address, size) || offset % page_size()) return 0;
    std::shared_ptr<Backing> backing;
    { std::lock_guard lock(objects_mutex);
      auto it = backings.find(id); if (it == backings.end()) return 0; backing = it->second; }
    if (offset > backing->size || size > backing->size - offset) return 0;
    std::lock_guard lock(p.memory_mutex);
    if (!placeholder(p, address, size)) return 0;
#ifdef _WIN32
    if (!map3()(backing->handle, GetCurrentProcess(), p.base + address, offset, SIZE_T(size),
        MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0)) return 0;
#else
    if (mmap(p.base + address, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED,
        backing->handle, off_t(offset)) == MAP_FAILED) return 0;
#endif
    p.regions.at(address) = Region{size, true, std::move(backing)}; return 1;
}
extern "C" int guest_process_register_function(uint32_t address, guest_ppu_function fn) {
    if (!address || (address & 3) || !fn) return 0;
    auto& p = current(); std::unique_lock lock(p.functions_mutex);
    p.functions[address] = fn; ++p.generation; return 1;
}
extern "C" guest_ppu_function guest_process_lookup_function(uint32_t address) {
    auto& p = current(); std::shared_lock lock(p.functions_mutex);
    auto it = p.functions.find(address); return it == p.functions.end() ? nullptr : it->second;
}
extern "C" uint32_t guest_process_function_count(void) {
    auto& p = current(); std::shared_lock lock(p.functions_mutex); return uint32_t(p.functions.size());
}
extern "C" uint64_t guest_process_function_generation(void) { return current().generation.load(); }
extern "C" uint32_t guest_process_resolve_host(void* address) {
    auto& p = current(); std::unique_lock lock(p.functions_mutex);
    if (p.inverse_generation != p.generation.load()) {
        p.inverse.clear();
        for (const auto& [guest, fn] : p.functions) p.inverse.emplace_back(reinterpret_cast<uintptr_t>(fn), guest);
        std::sort(p.inverse.begin(), p.inverse.end()); p.inverse_generation = p.generation.load();
    }
    auto it = std::upper_bound(p.inverse.begin(), p.inverse.end(),
        std::make_pair(reinterpret_cast<uintptr_t>(address), UINT32_MAX));
    return it == p.inverse.begin() ? 0 : std::prev(it)->second;
}
