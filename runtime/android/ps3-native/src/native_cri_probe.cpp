// PS3_CRI_PROBE=1: read-only observer for the CRI Audio 3.52 object graph.
// Finds live objects by their vtable pointer and logs lifetime and field
// changes to cri_probe.log. It never writes guest memory.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <map>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

extern "C" uint8_t* vm_base;

namespace {

struct Tracked { uint32_t vptr; const char* name; uint32_t bytes; };

// vptr = vtable + 8 in the Sonic 4 EU retail EBOOT (CRI Audio/PS3PPU 3.52.03).
const Tracked kClasses[] = {
    {0x30ECA8, "CriSrVoiceFile", 0x100},
    {0x30ECC8, "CriSrVoiceMemory", 0x100},
    {0x30ECE8, "CriSrVoice", 0x100},
    {0x30ED40, "CriAcStreamControllerFile", 0x100},
    {0x30EDA8, "CriAcStreamControllerMemory", 0x80},
    {0x30F290, "CriAcDecoderAdx", 0x100},
    {0x30F430, "CriAcDecoderAhx", 0x80},
    {0x30F2D8, "CriAcDecoderSwLpcm", 0x80},
    {0x30F300, "CriSrSourceSj", 0x80},
    {0x30F3A0, "CriSrVoiceCoreSj", 0x100},
    {0x30EFC8, "CriAuStmBufManager", 0x100},
    {0x30EFE8, "CriAuStmIoForFmp", 0x100},
    {0x30DEC8, "CriAuStmFinfoQueue", 0x80},
    {0x30DF40, "CriAuVoice", 0x100},
    {0x30DCA0, "CriAuPlayerLoc", 0x100},
    {0x30EDD8, "CriSrVoiceManager", 0x100},
    {0x30F260, "CriSrVocCore", 0x80},
    {0x30E688, "CriSrDataReceiverPpuSpuThread", 0x100},
    {0x30E668, "CriSrSpuCommunicatorPpu", 0x80},
};

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

struct Instance { int cls; std::vector<uint32_t> words; unsigned seen; };

bool committed(uint32_t lo, uint32_t hi, std::vector<std::pair<uint32_t, uint32_t>>& out) {
#ifdef _WIN32
    uint64_t a = lo;
    while (a < hi) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(vm_base + a, &mbi, sizeof mbi)) return false;
        const uint64_t base = (uint64_t)((uint8_t*)mbi.BaseAddress - vm_base);
        const uint64_t end = base + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
            const uint32_t s = (uint32_t)(base < lo ? lo : base);
            const uint32_t e = (uint32_t)(end > hi ? hi : end);
            if (e > s) out.push_back({s, e});
        }
        a = end;
    }
    return true;
#else
    (void)lo; (void)hi; (void)out;
    return false;
#endif
}

void run() {
    const char* period_env = getenv("PS3_CRI_PROBE_MS");
    const unsigned period = period_env ? (unsigned)atoi(period_env) : 250u;
    FILE* log = fopen("cri_probe.log", "w");
    if (!log) return;
    const auto t0 = std::chrono::steady_clock::now();
    auto ms = [&] { return (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count(); };
    while (!vm_base) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    fprintf(log, "[cri-probe] start period=%ums\n", period);
    // PS3_CRI_PROBE_WATCH=addr[/off...]:len[,...] logs each range when it changes.
    // Each /off dereferences the current address and adds off (pointer chain).
    struct Watch { uint32_t addr, len; std::vector<uint32_t> chain; std::vector<uint8_t> last; uint32_t at; };
    std::vector<Watch> watches;
    if (const char* w = getenv("PS3_CRI_PROBE_WATCH")) {
        while (*w) {
            char* end = nullptr;
            const uint32_t a = (uint32_t)strtoul(w, &end, 16);
            std::vector<uint32_t> chain;
            while (end && *end == '/') chain.push_back((uint32_t)strtoul(end + 1, &end, 16));
            uint32_t len = 0x40;
            if (end && *end == ':') len = (uint32_t)strtoul(end + 1, &end, 16);
            if (a && len && len <= 0x1000) watches.push_back({a, len, chain, {}, 0});
            if (!end || !*end) break;
            w = end + 1;
        }
    }
    auto backed = [](uint32_t a, uint32_t len) {
        std::vector<std::pair<uint32_t, uint32_t>> r;
        committed(a, a + len, r);
        return r.size() == 1 && r[0].first == a && r[0].second == a + len;
    };
    std::map<uint32_t, Instance> live;
    unsigned pass = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(period));
        ++pass;
        std::vector<std::pair<uint32_t, uint32_t>> ranges;
        committed(0x00300000u, 0x00480000u, ranges);
        committed(0x10000000u, 0x20000000u, ranges);
        committed(0x50000000u, 0x58000000u, ranges);
        std::map<uint32_t, int> found;
        for (auto& r : ranges) {
            const uint8_t* p = vm_base + r.first;
            const uint32_t n = (r.second - r.first) / 4;
            for (uint32_t i = 0; i < n; i++) {
                const uint8_t* w = p + i * 4;
                if (w[0] != 0 || w[1] != 0x30) continue;
                const uint32_t v = be32(w);
                for (int c = 0; c < (int)(sizeof kClasses / sizeof kClasses[0]); c++)
                    if (kClasses[c].vptr == v) { found[r.first + i * 4] = c; break; }
            }
        }
        const unsigned long long now = ms();
        for (auto& wt : watches) {
            uint32_t at = wt.addr;
            bool ok = true;
            for (uint32_t off : wt.chain) {
                if (!(ok = (at & 3) == 0 && backed(at, 4))) break;
                at = be32(vm_base + at) + off;
            }
            if (!ok || !backed(at, wt.len)) continue;
            const uint8_t* p = vm_base + at;
            if (at == wt.at && wt.last.size() == wt.len && !memcmp(wt.last.data(), p, wt.len)) continue;
            wt.at = at;
            wt.last.assign(p, p + wt.len);
            if (wt.chain.empty()) fprintf(log, "%llu watch %08X:", now, at);
            else fprintf(log, "%llu watch %08X (%08X+%zu):", now, at, wt.addr, wt.chain.size());
            for (uint32_t i = 0; i < wt.len; i += 4) fprintf(log, "%s%08X", (i % 32) ? " " : "\n   ", be32(p + i));
            fprintf(log, "\n   ascii:");
            for (uint32_t i = 0; i < wt.len; i++) fputc(p[i] >= 0x20 && p[i] < 0x7F ? p[i] : '.', log);
            fprintf(log, "\n");
        }
        for (auto it = live.begin(); it != live.end();) {
            auto f = found.find(it->first);
            if (f == found.end() || f->second != it->second.cls) {
                fprintf(log, "%llu gone %s@%08X\n", now, kClasses[it->second.cls].name, it->first);
                it = live.erase(it);
            } else ++it;
        }
        for (auto& [addr, cls] : found) {
            const uint32_t words = kClasses[cls].bytes / 4;
            std::vector<uint32_t> cur(words);
            for (uint32_t i = 0; i < words; i++) cur[i] = be32(vm_base + addr + i * 4);
            auto it = live.find(addr);
            if (it == live.end()) {
                fprintf(log, "%llu new %s@%08X:", now, kClasses[cls].name, addr);
                for (uint32_t i = 0; i < words; i++) fprintf(log, "%s%08X", (i % 8) ? " " : "\n   ", cur[i]);
                fprintf(log, "\n");
                live[addr] = Instance{cls, cur, pass};
                continue;
            }
            std::vector<uint32_t>& old = it->second.words;
            bool any = false;
            for (uint32_t i = 0; i < words; i++) {
                if (old[i] == cur[i]) continue;
                if (!any) { fprintf(log, "%llu chg %s@%08X", now, kClasses[cls].name, addr); any = true; }
                fprintf(log, " +%02X:%08X>%08X", i * 4, old[i], cur[i]);
            }
            if (any) fprintf(log, "\n");
            old.swap(cur);
        }
        if ((pass % (10000u / (period ? period : 1u) + 1u)) == 0) {
            int counts[sizeof kClasses / sizeof kClasses[0]] = {};
            for (auto& [addr, inst] : live) counts[inst.cls]++;
            fprintf(log, "%llu census", now);
            for (int c = 0; c < (int)(sizeof kClasses / sizeof kClasses[0]); c++)
                if (counts[c]) fprintf(log, " %s=%d", kClasses[c].name, counts[c]);
            fprintf(log, "\n");
        }
        fflush(log);
    }
}

struct Start {
    Start() {
        const char* e = getenv("PS3_CRI_PROBE");
        if (e && *e && *e != '0') std::thread(run).detach();
    }
} start;

}  // namespace
