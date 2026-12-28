"""Check a run of guest accesses through one base register once.

The lifted code reaches guest memory one access at a time, and each one is a
call that tests the address. Much of it comes in runs: a prologue saving its
registers, a matrix read field by field. Within a basic block, while the base
register is unchanged (or moves by a constant), the accesses

    vm_read32(ctx->gpr[10] + 0xC) ... vm_read32(ctx->gpr[10] + 0x14)

share one call that tests the whole range and returns its host address, or null
when any byte of it needs the full path; then every access takes the path it had
before. The accesses themselves stay where they were, in the same order.

Stores are grouped for the stack pointer only. A store must see whether an SPU
has reserved its line, and a group looks a little earlier than each store did;
guest stacks are not where the SPUs and the PPU meet.
"""
import re

MIN_RUN = 3
MAX_BYTES = 1024
STACK = 1

FUNCTION = re.compile(r"^(?:static )?void func_[0-9A-F]{8}(?:_original)?\(ppu_context\* __restrict ctx\) \{$")
ADDRESS = r"ctx->gpr\[(\d+)\] \+ (?:\(int64_t\)\()?(-?0x[0-9A-Fa-f]+|-?\d+)\)?"
ACCESS = re.compile(r"\bvm_(read|write)(8|16|32|64)\((" + ADDRESS + r")([,)])")
WRITE = re.compile(r"ctx->gpr\[(\d+)\] (?:[-+|&^]|<<|>>)?= ")
STEP = re.compile(r"ctx->gpr\[(\d+)\] \+= (-?0x[0-9A-Fa-f]+|-?\d+);")
# Control flow, anything handed the context, and any statement this does not know well.
BARRIER = re.compile(r"^\s*\w+:|^\s*#|\bgoto\b|\breturn\b|\bcase\b|\bfor\b|\bwhile\b|\btry\b|\bcatch\b|"
                     r"\(ctx[,)]|, ctx[,)]|PPU_(?!CR_)|ppu_fx_tail|&ctx->gpr|ctx->reserve|__atomic|__sync|syscall|\bvm_(?!read|write)")


class Run:
    def __init__(self, base):
        self.base, self.bias, self.start, self.hits = base, 0, None, []


def _function(lines: list[str], count: dict) -> list[str]:
    live: dict[int, Run] = {}
    done: list[Run] = []

    def close(base=None):
        for b in [base] if base is not None else list(live):
            if (run := live.pop(b, None)) is not None:
                done.append(run)

    for i, line in enumerate(lines):
        if BARRIER.search(line):
            close()
            continue
        writes = [(m.start(), int(m[1])) for m in WRITE.finditer(line)]
        steps = {m.start(): int(m[2], 0) for m in STEP.finditer(line)}
        for m in ACCESS.finditer(line):
            count["seen"] += 1
            base, offset, size = int(m[4]), int(m[5], 0), int(m[2]) // 8
            # `ctx->gpr[9] = vm_read32(ctx->gpr[9] + 8)` reads the base before changing it.
            if any(reg == base and at < m.start() and
                   (at, reg) != (m.start() - len(f"ctx->gpr[{base}] = "), base) for at, reg in writes):
                close(base)
                continue
            if m[1] == "write" and base != STACK:
                continue
            run = live.get(base)
            if run is None:
                run = live[base] = Run(base)
                run.start = i
            where = offset + run.bias
            low = min([h[2] for h in run.hits] + [where])
            high = max([h[2] + h[3] for h in run.hits] + [where + size])
            if high - low > MAX_BYTES:
                close(base)
                run = live[base] = Run(base)
                run.start, where = i, offset
            run.hits.append((i, m.start(), where, size, m[1]))
        for at, reg in writes:
            if reg in live and at in steps and len([w for w in writes if w[1] == reg]) == 1:
                live[reg].bias += steps[at]
            else:
                close(reg)
    close()

    done = [r for r in done if len(r.hits) >= MIN_RUN]
    if not done:
        return lines
    done.sort(key=lambda r: r.start)
    ends: list[int] = []                                # a variable is free again after its run
    before: dict[int, list[str]] = {}
    edits: dict[int, list] = {}
    for run in done:
        last = run.hits[-1][0]
        slot = next((s for s, e in enumerate(ends) if e < run.start), len(ends))
        if slot == len(ends):
            ends.append(last)
        ends[slot] = last
        low = min(h[2] for h in run.hits)
        size = max(h[2] + h[3] for h in run.hits) - low
        kind = "wr" if any(h[4] == "write" for h in run.hits) else "rd"
        before.setdefault(run.start, []).append(
            f"        _g{slot} = ppu_fx_{kind}(ctx->gpr[{run.base}] + (int64_t)({low}), {size}u);")
        for i, at, where, _, _ in run.hits:
            edits.setdefault(i, []).append((at, slot, where - low))
        count["grouped"] += len(run.hits)
        count["runs"] += 1

    out = []
    for i, line in enumerate(lines):
        out += before.get(i, [])
        for at, slot, delta in sorted(edits.get(i, []), reverse=True):
            m = ACCESS.match(line, at)
            name = "gld" if m[1] == "read" else "gst"
            line = f"{line[:at]}ppu_fx_{name}{m[2]}(_g{slot}, {delta}u, {m[3]}{m[6]}{line[m.end():]}"
        out.append(line)
    out.insert(1, "    uint8_t " + ", ".join(f"*_g{s}" for s in range(len(ends))) + ";")
    return out


def transform(text: str, count: dict) -> str:
    out: list[str] = []
    body: list[str] | None = None
    for line in text.split("\n"):
        if body is None:
            if FUNCTION.match(line):
                body = [line]
            else:
                out.append(line)
            continue
        body.append(line)
        if line == "}":
            out += _function(body, count)
            body = None
    if body is not None:
        raise ValueError("a lifted function does not end")
    return "\n".join(out)
