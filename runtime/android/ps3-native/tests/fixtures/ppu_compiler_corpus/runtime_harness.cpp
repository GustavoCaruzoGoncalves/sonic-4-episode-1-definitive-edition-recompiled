#include "ppu_recomp.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr uint32_t kGuestBytes = 0x20000000;
constexpr uint32_t kStackBase = 0x1fff0000;
constexpr uint32_t kStackBytes = 0x00010000;
// Keep the caller linkage area above the initial SP mapped as well.
constexpr uint32_t kStackTop = kStackBase + kStackBytes - 0x1000;

struct ImageSegment {
    uint32_t address;
    uint32_t filesz;
    uint32_t memsz;
    std::vector<uint8_t> data;
};

[[noreturn]] void fail(const char* message) {
    std::fprintf(stderr, "fixture runtime: %s\n", message);
    std::exit(2);
}

bool read_u32(std::ifstream& in, uint32_t& value) {
    uint8_t bytes[4];
    if (!in.read(reinterpret_cast<char*>(bytes), sizeof(bytes))) return false;
    value = uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
            (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
    return true;
}

uint8_t* checked(uint64_t address, size_t size) {
    if (address >= ppu_vm_size || size > ppu_vm_size - address) {
        std::fprintf(stderr, "fixture runtime: guest address 0x%llx size %zu exceeds 0x%x bytes\n",
                     static_cast<unsigned long long>(address), size, ppu_vm_size);
        fail("guest address outside reserved fixture memory");
    }
    return vm_base + static_cast<uint32_t>(address);
}

void dispatch(ppu_context* context, uint64_t address) {
    for (uint64_t i = 0; i < function_table_count; ++i) {
        if (function_table[i].addr == address) {
            function_table[i].func(context);
            return;
        }
    }
    std::fprintf(stderr, "fixture runtime: no lifted function at 0x%llx\n",
                 static_cast<unsigned long long>(address));
    std::exit(3);
}

std::vector<ImageSegment> load_image(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) fail("cannot open packed guest image");
    char magic[8];
    if (!in.read(magic, sizeof(magic)) ||
        std::string(magic, sizeof(magic)) != std::string("P3IMG1\0\0", sizeof(magic)))
        fail("bad packed guest image signature");
    uint32_t count = 0;
    if (!read_u32(in, count) || count > 64) fail("bad segment count");

    std::vector<ImageSegment> segments;
    for (uint32_t i = 0; i < count; ++i) {
        ImageSegment segment{};
        if (!read_u32(in, segment.address) || !read_u32(in, segment.filesz) ||
            !read_u32(in, segment.memsz) || segment.filesz > segment.memsz ||
            segment.address > kGuestBytes || segment.memsz > kGuestBytes - segment.address)
            fail("invalid guest segment record");
        segment.data.resize(segment.filesz);
        if (!in.read(reinterpret_cast<char*>(segment.data.data()), segment.filesz))
            fail("truncated guest segment bytes");
        segments.push_back(std::move(segment));
    }
    return segments;
}
}  // namespace

extern "C" {
uint8_t* vm_base = nullptr;
int vm_inline_ok = 0;
int vm_inline_st_ok = 0;
uint32_t ppu_vm_size = 0;
uint32_t ppu_hle_inject_base = 0;
uint32_t g_barrier_sync_watch = 0;
uint32_t g_null_sweep_hi = 0;
const unsigned char* g_spu_coh_bits = nullptr;
thread_local void (*g_trampoline_fn)(void*) = nullptr;

uint8_t vm_read8(uint64_t address) { return *checked(address, 1); }
uint16_t vm_read16(uint64_t address) {
    const auto* p = checked(address, 2);
    return (uint16_t(p[0]) << 8) | p[1];
}
uint32_t vm_read32(uint64_t address) {
    const auto* p = checked(address, 4);
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) | p[3];
}
uint64_t vm_read64(uint64_t address) {
    const auto* p = checked(address, 8);
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value = (value << 8) | p[i];
    return value;
}
void vm_write8(uint64_t address, uint8_t value) { *checked(address, 1) = value; }
void vm_write16(uint64_t address, uint16_t value) {
    auto* p = checked(address, 2);
    p[0] = uint8_t(value >> 8); p[1] = uint8_t(value);
}
void vm_write32(uint64_t address, uint32_t value) {
    auto* p = checked(address, 4);
    p[0] = uint8_t(value >> 24); p[1] = uint8_t(value >> 16);
    p[2] = uint8_t(value >> 8); p[3] = uint8_t(value);
}
void vm_write64(uint64_t address, uint64_t value) {
    auto* p = checked(address, 8);
    for (int i = 7; i >= 0; --i) { p[i] = uint8_t(value); value >>= 8; }
}
void ps3_indirect_call(ppu_context* context) { dispatch(context, context->ctr); }
void ps3_indirect_call_to(ppu_context* context, uint32_t target) {
    context->ctr = target;
    dispatch(context, target);
}
int ppu_stwcx32(uint64_t, uint32_t, uint32_t) { fail("unexpected stwcx. in corpus"); }
int ppu_stdcx64(uint64_t, uint64_t, uint64_t) { fail("unexpected stdcx. in corpus"); }
void lv2_syscall(ppu_context*) { fail("unexpected system call in corpus"); }
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: %s <packed-image> <entry-code> <entry-toc>\n", argv[0]);
        return 2;
    }
    const auto entry = std::stoull(argv[2], nullptr, 0);
    const auto toc = std::stoull(argv[3], nullptr, 0);
    if (entry > std::numeric_limits<uint32_t>::max() || toc > std::numeric_limits<uint32_t>::max())
        fail("entry or TOC exceeds the fixture's guest address model");

    auto segments = load_image(argv[1]);
    vm_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, kGuestBytes, MEM_RESERVE, PAGE_NOACCESS));
    if (!vm_base) fail("VirtualAlloc reserve failed");
    ppu_vm_size = kGuestBytes;

    for (const auto& segment : segments) {
        if (segment.memsz == 0) continue;
        auto* destination = VirtualAlloc(vm_base + segment.address, segment.memsz,
                                         MEM_COMMIT, PAGE_READWRITE);
        if (destination != vm_base + segment.address) fail("VirtualAlloc segment commit failed");
        if (segment.filesz) std::memcpy(destination, segment.data.data(), segment.filesz);
    }
    auto* stack = VirtualAlloc(vm_base + kStackBase, kStackBytes, MEM_COMMIT, PAGE_READWRITE);
    if (stack != vm_base + kStackBase) fail("VirtualAlloc stack commit failed");

    ppu_context context{};
    context.gpr[1] = kStackTop;
    context.gpr[2] = toc;
    dispatch(&context, entry);
    std::printf("entry=0x%llx toc=0x%llx return=%u\n",
                static_cast<unsigned long long>(entry),
                static_cast<unsigned long long>(toc),
                static_cast<unsigned>(context.gpr[3]));
    VirtualFree(vm_base, 0, MEM_RELEASE);
    return context.gpr[3] == 0 ? 0 : 1;
}
