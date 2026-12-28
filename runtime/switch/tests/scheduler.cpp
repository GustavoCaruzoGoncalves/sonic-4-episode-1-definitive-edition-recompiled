// Random histories of the emulated scheduler; prints every decision, folded into one number per
// 1000 steps. scheduler.sh compiles it with the original and with the leaner bookkeeping.
#include SOURCE
#include <cstdlib>
extern "C" void ps3_native_stop(void) { std::printf("stopped\n"); std::exit(1); }
extern "C" uint64_t guest_process_current(void) { return 0; }
static uint64_t seed = 88172645463325252ull;
static unsigned next(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)(seed >> 20) % n; }
int main()
{
    static int32_t base[64];
    uint64_t h = 0; unsigned busy = 0, late = 0;
    for (unsigned round = 0; round < 400; ++round) {
        enabled = false; ppu_scheduler_begin();
        const unsigned limit = 1 + next(round % 4 ? 18 : 64);       // threads this session may have
        for (unsigned step = 0; step < 1000; ++step) {
            const unsigned id = 1 + next(limit); auto& t = threads[id - 1];
            switch (next(10)) {
            case 0: if (t.state == vacant || t.state == exited) { base[id - 1] = 1000 + next(6); ppu_scheduler_register(id, &base[id - 1]); } break;
            case 1: if (t.state == dormant) ppu_scheduler_start(id); break;
            case 2: case 3: if (t.state == ready && rank(t) < 8) { t.state = running; update(); } break;       // what a checkpoint does
            case 4: if (t.state == running) { t.state = blocked; update(); } break;
            case 5: ppu_scheduler_enabled(); if (t.state == blocked) ppu_scheduler_wake(id); break;
            case 6: if (t.state == running) { t.sequence = ++sequence; t.state = ready; update(); } break;
            case 7: if (t.base && t.state != exited && t.state != vacant) ppu_scheduler_set_priority(id, &base[id - 1], 1000 + next(6)); break;
            case 8: { const unsigned to = 1 + next(limit); auto& o = threads[to - 1]; bool loop = to == id;
                      if (t.state == vacant || t.state == exited || o.state == vacant || o.state == exited) break;
                      for (uint64_t c = to, i = 0; c && i < 64; ++i) { if (c == id) loop = true; c = threads[c - 1].waits_for; }
                      if (!loop) ppu_scheduler_wait_for(id, to, 1 + next(3)); break; }
            default: if (t.waits_for) ppu_scheduler_release(t.wait_key, t.waits_for);
                     else if (t.state == running && !next(4)) { bool owed = false; for (auto& o : threads) owed |= o.waits_for == id; if (!owed) { t.state = exited; update(); } }
            }
            unsigned active = 0;
            for (unsigned i = 0; i < 64; ++i) {
                const auto& o = threads[i]; active += o.state == ready || o.state == running;
                h = (h ^ (uint32_t)o.effective ^ (uint64_t)o.state << 40 ^ (uint64_t)preempt[i].v.load() << 50) * 0x100000001B3ull;
                if (o.state == ready || o.state == running) { const unsigned r = rank(o); h = (h ^ r) * 0x100000001B3ull; late += r >= 8 && o.state == running; }
            }
            busy += active > 8;
        }
        std::printf("%016llx\n", (unsigned long long)h);
    }
    std::printf("400000 steps, %u with more than 8 threads able to run, %u running threads told to give way\n", busy, late);
}
