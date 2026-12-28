"""What each PPU function needs, changes and gives back, over the whole program.

Input: the lifted sources after android_aot_fast.py (one statement per line, ctx->gpr[n]).
The lifter gives every function the same contract: all registers in ppu_context, and after
each call a check that the guest came back to where it was called from. This module works out,
for the 11,000 functions together, which of that is needed:

  balanced  every way out has the stack pointer, the link register and r14-r31/f14-f31 as
            they were on entry. Then no check after a call can fail.
  IN        registers read before they are set, by the function or by what it calls.
  MOD       registers it may leave changed.
  RET       those of MOD that some caller reads afterwards.

A function that cannot be shown to be balanced, and one replaced by a hook, is "compat": it
keeps the old contract, and callers use the old contract with it.
"""
import multiprocessing, re, struct
from pathlib import Path

LR, CTR, XER = 64, 65, 66
TOKEN = re.compile(r"ctx->(?:gpr\[(\d+)\]|fpr\[(\d+)\]|(lr|ctr|xer)\b)")
SPECIAL = {"lr": LR, "ctr": CTR, "xer": XER}
def reg(m): return int(m[1]) if m[1] else 32 + int(m[2]) if m[2] else SPECIAL[m[3]]
def mask(*rs): return sum(1 << r for r in rs)
NONVOL = mask(*range(14, 32), *range(32 + 14, 64))
VOLATILE = mask(0, *range(3, 13), *range(32, 46), LR, CTR, XER)
ARGS = mask(*range(3, 11), *range(33, 46))              # what a call through a pointer may read
STUB_ARGS = mask(*range(3, 11))                        # the runtime's own functions read no floating-point register
RESULTS = mask(3, 33)                                   # what a call returns unless an instruction reads more
SP, TOC, TLS = 1, 2, 13
SO = "((ctx->xer >> 31) & 1u)"                            # summary overflow: see Program.facts
def bits(m):
    while m:
        low = m & -m; yield low.bit_length() - 1; m ^= low

START = re.compile(r"^(?:static )?void func_([0-9A-F]{8})(_original)?\(ppu_context\*(?: __restrict)? ctx\) \{(.*)$")
LABEL = re.compile(r"^(\w+): ?;?$")
GOTO = re.compile(r"\bgoto (\w+);")
CALL = re.compile(r"^PPU_FX_CALL\((\d+), (\w+)\(ctx\)\);$")
CALL_TO = re.compile(r"^PPU_FX_CALL\((\d+), ps3_indirect_call_to\((.*)\)\);$")
STUB = re.compile(r"^ps3_hle_call\(0x[0-9A-Fa-f]+u?, ctx\); return;")
TAIL = re.compile(r"\{ ppu_fx_tail\(\(void\(\*\)\(void\*\)\)func_([0-9A-F]{8})\); return; \}")
COMPUTED = re.compile(r"^switch \(\(uint32_t\)ctx->ctr\) \{ case .* default: ps3_indirect_call\(ctx\); return; \} return;$")
N = r"(-?(?:0x)?[0-9A-Fa-f]+)"
SPX = r"ctx->gpr\[1\] \+ (?:\(int64_t\)\()?" + N + r"\)?"
ST = r"(?:vm_write(\d+)\(|ppu_fx_gst(\d+)\(_g\d+, \d+u, )"
LD = r"(?:vm_read(\d+)\(|ppu_fx_gld(\d+)\(_g\d+, \d+u, )"
PUSH = re.compile(r"^" + ST + SPX + r", ctx->gpr\[1\]\); ctx->gpr\[1\] \+= " + N + r";$")
STORE_G = re.compile(r"^" + ST + SPX + r", ctx->gpr\[(\d+)\]\);$")
STORE_F = re.compile(r"^\{ uint64_t tmp; memcpy\(&tmp, &ctx->fpr\[(\d+)\], 8\); " + ST + SPX + r", tmp\); \}$")
LOAD_G = re.compile(r"^ctx->gpr\[(\d+)\] = " + LD + SPX + r"\);$")
LOAD_F = re.compile(r"^\{ uint64_t tmp = " + LD + SPX + r"\); memcpy\(&ctx->fpr\[(\d+)\], &tmp, 8\); \}$")
ANY_STORE = re.compile(ST + SPX + r", ")
ADJUST = re.compile(r"^ctx->gpr\[1\] = ctx->gpr\[1\] \+ \(int64_t\)\(" + N + r"\);$")
ADDRESS = re.compile(r"^ctx->gpr\[(\d+)\] = ctx->gpr\[1\] \+ \(int64_t\)\(" + N + r"\);$")
MOVE = re.compile(r"^ctx->gpr\[(\d+)\] = ctx->gpr\[(\d+)\] \| ctx->gpr\[\2\];$")
FROM_LR = re.compile(r"^ctx->gpr\[(\d+)\] = ctx->lr;$")
TO_LR = re.compile(r"^ctx->lr = ctx->gpr\[(\d+)\];$")
ZERO = re.compile(r"^ctx->gpr\[(\d+)\] = ctx->gpr\[\1\] \^ ctx->gpr\[\1\];$")
CS = re.compile(r"^ctx->gpr\[(\d+)\] = _cs_\1;$")
SNAP = re.compile(r"^uint64_t _cs_(\d+) = ctx->gpr\[\1\];$")

class Compat(Exception): pass

class Function:
    """kind per line: "" plain, skip (not in the native form), label, call, icall, syscall, stub,
    exit, tail, computed. gone: lines the native form leaves out because of what was proved."""

def scan(address, original, file, lines):
    f = Function()
    f.address, f.original, f.file, f.compat = address, original, file, None
    f.text = text = [l.strip() for l in lines]
    n = f.n = len(text)
    f.use, f.define, f.kill = [0] * n, [0] * n, [True] * n
    f.kind, f.target, f.jump, f.falls = [""] * n, [None] * n, [()] * n, [True] * n
    f.pcs, f.labels, f.gone = [], {}, set()
    try: read(f)
    except Compat as e: f.compat = str(e); return f
    try: balance(f)
    except Compat as e: f.compat = str(e)
    return f

def read(f):
    text, n, i = f.text, f.n, 1
    skipping = False
    for i in range(1, n - 1):
        t = text[i]
        if skipping:
            f.kind[i] = "skip"
            if t.startswith("#endif"): skipping = False
            m = re.match(r"^static const uint32_t _aot_pcs\[\] = \{(.*)\};$", t) or re.match(r"^const uint32_t _aot_pcs\[\] = \{(.*)\};$", t)
            if m: f.pcs = [int(x.rstrip("u"), 16) for x in m[1].split(",") if x]
            continue
        if t.startswith("#ifdef PS3_NATIVE_STRICT"): f.kind[i] = "skip"; skipping = True; continue
        if not t or t[0] == "#" or t.startswith(("//", "PPU_MM_SNAP", "uint8_t *_g", "PPU_SCHEDULE(ctx);")): f.kind[i] = "skip" if t and not t.startswith("uint8_t") else ""; continue
        if SNAP.match(t): f.kind[i] = "skip"; continue
        if t.startswith("uint64_t _cs_"): raise Compat("part of a routine: saved registers from memory")
        m = LABEL.match(t)
        if m and m[1] != "default": f.kind[i] = "label"; f.labels[m[1]] = i; continue
        m = CALL.match(t)
        if m:
            if m[2] == "ps3_indirect_call": f.kind[i] = "icall"; f.use[i] = mask(CTR)
            elif re.fullmatch(r"func_[0-9A-F]{8}", m[2]): f.kind[i] = "call"; f.target[i] = int(m[2][5:], 16)
            else: raise Compat("call of " + m[2])
            continue
        if CALL_TO.match(t): raise Compat("call through the link register")
        if t == "lv2_syscall(ctx);": f.kind[i] = "syscall"; f.use[i] = mask(11); continue
        if STUB.match(t): f.kind[i] = "stub"; f.falls[i] = False; continue
        m = TAIL.search(t)
        rest = t
        if m: f.kind[i] = "tail"; f.target[i] = int(m[1], 16); rest = TAIL.sub("", t); f.falls[i] = bool(rest.strip())
        elif COMPUTED.match(t): f.kind[i] = "computed"; f.falls[i] = False
        elif re.search(r"\breturn;", t): f.kind[i] = "exit"; f.falls[i] = not t.startswith("return;")
        if re.search(r"\bctx\b(?!->)", rest) and f.kind[i] != "computed": raise Compat("context used whole: " + re.sub(r"\d+", "#", t)[:80])
        rest = rest.replace(SO, "0u").replace("ctx->xer >> 31", "0u >> 31")
        for m in TOKEN.finditer(rest):
            b, before, after = 1 << reg(m), rest[:m.start()], rest[m.end():]
            if before.endswith("memcpy(&") and re.match(r", &\w+, 8\);", after): f.define[i] |= b
            elif before.endswith("&"): f.use[i] |= b; f.define[i] |= b
            elif re.match(r" = (?!=)", after): f.define[i] |= b
            elif re.match(r" (?:[-+|&^]|<<|>>)= |\+\+|--", after) or before.endswith(("--", "++")): f.use[i] |= b; f.define[i] |= b
            else: f.use[i] |= b
        # The carry is the only bit of XER in use, so whatever writes it defines all of XER.
        if "&ctx->xer" in rest or "ctx->xer = (ctx->xer & ~(1u << 29))" in rest:
            if rest.count("xer") <= 2: f.use[i] &= ~mask(XER)
        if m := ZERO.match(rest): f.use[i] &= ~(1 << int(m[1]))
        if t.startswith(("if ", "if(")): f.kill[i] = False
        where = tuple(GOTO.findall(t))
        if where:
            f.jump[i] = where
            if t.startswith("goto "): f.falls[i] = False
        if re.match(r"(?:while|do|for)\b", t) and "ctx" in t and not t.endswith("}"): raise Compat("loop over several lines")
    for ts in f.jump:
        for l in ts:
            if l not in f.labels: raise Compat("label")
    f.stacks = {m[1] for t in text for m in [re.match(r"^(_g\d+) = ppu_fx_(?:rd|wr)\(ctx->gpr\[1\] ", t)] if m}
    f.stacks -= {m[1] for t in text for m in [re.match(r"^(_g\d+) = ppu_fx_(?:rd|wr)\((?!ctx->gpr\[1\] )", t)] if m}
    f.succ = [([i + 1] if f.falls[i] and i + 1 < n else []) + [f.labels[l] for l in f.jump[i]] for i in range(n)]
    f.loops = loop_heads(f)

def loop_heads(f):
    """Where a checkpoint belongs: the lines a depth-first walk comes back to while still on the way
    down from them. Every cycle has one. A jump to a lower address is not enough to make a loop:
    the compiler put the unlikely side of a condition behind the function and jumps back from it."""
    heads, state, stack = set(), [0] * f.n, [(1, 0)]
    state[1] = 1
    while stack:
        i, k = stack.pop()
        if i < f.n - 1 and k < len(f.succ[i]):
            stack.append((i, k + 1)); j = f.succ[i][k]
            if state[j] == 1: heads.add(j)
            elif not state[j]: state[j] = 1; stack.append((j, 0))
        else: state[i] = 2
    if any(f.kind[i] != "label" for i in heads): raise Compat("loop without a label")
    return heads

def balance(f):
    """Follow the stack pointer and the values the registers had on entry."""
    text, n = f.text, f.n
    entry = (0, {r: r for r in [*bits(NONVOL), LR]}, {})
    state, work = [None] * (n + 1), [1]
    state[1] = entry
    taken, loads, stores, moves = set(), {}, {}, []
    def number(x): return int(x, 0)
    visited = 0
    while work:
        i = work.pop()
        if i >= n - 1:
            if i == n - 1: check(f, state[i], "end")
            continue
        visited += 1
        if visited > 60 * n: raise Compat("analysis does not end")
        sp, regs, slots = state[i]
        t, k = text[i], f.kind[i]
        if k in ("call", "icall", "syscall"):
            regs = {r: v for r, v in regs.items() if not (VOLATILE >> r) & 1}
        elif k in ("skip", "label"): pass
        elif k == "stub": continue
        else:
            m = PUSH.match(t)
            new_sp = sp
            if m:
                slots = drop(slots, sp + number(m[3]), 8)
                new_sp = sp + number(m[4])
            elif m := ADJUST.match(t): new_sp = sp + number(m[1])
            elif (f.define[i] >> SP) & 1:
                back = re.match(r"^ctx->gpr\[1\] = ctx->gpr\[(\d+)\] \| ctx->gpr\[\1\];$", t)
                if back and regs.get(int(back[1])) == SP: new_sp = 0
                else: raise Compat("stack pointer set another way")
            elif (m := STORE_G.match(t)) or (m := STORE_F.match(t)):
                g = m.re is STORE_G
                size, off, r = (int(m[1] or m[2]) // 8, sp + number(m[3]), int(m[4])) if g else (int(m[2] or m[3]) // 8, sp + number(m[4]), 32 + int(m[1]))
                slots = drop(slots, off, size)
                if size == 8 and r in regs: slots[off] = regs[r]; stores[i] = (off, regs[r])
                else: stores[i] = (off, None)
            elif m := ANY_STORE.search(t):
                slots = drop(slots, sp + number(m[3]), int(m[1] or m[2]) // 8)
                stores[i] = (sp + number(m[3]), None)
            value = None
            if m := LOAD_G.match(t):
                off = sp + number(m[4]); d = int(m[1])
                if int(m[2] or m[3]) == 64:
                    value = (d, slots.get(off)); loads.setdefault(i, (off, d, slots.get(off)))
                    if off == 0 and loads[i][2] is None: value = (d, None)
                else: loads[i] = (off, d, None)
            elif m := LOAD_F.match(t):
                off = sp + number(m[3]); d = 32 + int(m[4]); value = (d, slots.get(off)); loads[i] = (off, d, slots.get(off))
            elif m := re.search(LD + SPX, t): loads[i] = (sp + number(m[3]), None, None)
            elif m := CS.match(t): value = (int(m[1]), int(m[1]))
            elif m := MOVE.match(t): value = (int(m[1]), regs.get(int(m[2])))
            elif m := FROM_LR.match(t): value = (int(m[1]), regs.get(LR))
            elif m := TO_LR.match(t): value = (LR, regs.get(int(m[1])))
            elif m := ADDRESS.match(t): taken.add(sp + number(m[2]))
            if f.define[i]:
                regs = {r: v for r, v in regs.items() if not (f.define[i] >> r) & 1}
                if value and value[1] is not None: regs[value[0]] = value[1]
            sp = new_sp
        if k in ("exit", "tail"): check(f, (sp, regs, slots), k)
        for j in f.succ[i]:
            old = state[j]
            if old is None: state[j] = (sp, regs, slots); work.append(j); continue
            if old[0] != sp: raise Compat("stack pointer differs between paths")
            r = {a: b for a, b in old[1].items() if regs.get(a) == b}
            s = {a: b for a, b in old[2].items() if slots.get(a) == b}
            if len(r) != len(old[1]) or len(s) != len(old[2]): state[j] = (sp, r, s); work.append(j)
    f.state = None
    # Slots that only keep a register for the way out need not exist.
    by = {}
    for i, (off, v) in stores.items(): by.setdefault(off, [[], []])[0].append((i, v))
    for i, (off, d, v) in loads.items():
        # the last visit of a load has the final state
        s = state[i]
        final = s[2].get(off) if s else None
        by.setdefault(off, [[], []])[1].append((i, d, final))
    f.saves = {}                                            # slot -> (register, its stores, its loads)
    for off, (ss, ls) in by.items():
        values = {v for _, v in ss}
        if len(values) != 1 or None in values or not ss: continue
        v = values.pop()
        if any(x is not None and off <= x < off + 8 for x in taken): continue
        if any(o != off and abs(o - off) < 8 for o in by): continue
        if all(final == v and (d == v or v == LR) for _, d, final in ls): f.saves[off] = (v, [i for i, _ in ss], [i for i, _, _ in ls])
    f.reached = [s is not None for s in state]

def drop(slots, off, size):
    if any(o < off + size and off < o + 8 for o in slots): return {o: v for o, v in slots.items() if not (o < off + size and off < o + 8)}
    return dict(slots)

def check(f, state, what):
    sp, regs, _ = state
    if sp: raise Compat("part of a routine: leaves with another stack pointer")
    for r in [*bits(NONVOL), LR]:
        if regs.get(r) != r: raise Compat("leaves with another " + ("link register" if r == LR else "saved register"))

def scan_file(path):
    lines, out, i = Path(path).read_text().split("\n"), [], 0
    while i < len(lines):
        m = START.match(lines[i])
        if not m: i += 1; continue
        if m[3].strip():                                    # a hook: one line
            f = scan(int(m[1], 16), False, str(path), [lines[i], "}"])
            f.compat, f.hook = "replaced by a hook", True
            f.first, f.last = i, i; out.append(f); i += 1; continue
        end = lines.index("}", i)
        f = scan(int(m[1], 16), bool(m[2]), str(path), lines[i:end + 1])
        f.first, f.last = i, end
        if f.original: f.compat = f.compat or "called by a hook"
        out.append(f)
        i = end + 1
    return out

def scan_all(paths):
    with multiprocessing.Pool(min(len(paths), 8)) as pool: return [f for fs in pool.map(scan_file, paths) for f in fs]

def named_functions(elf):
    """Functions whose descriptor some word of the image names: what a pointer can reach."""
    b = Path(elf).read_bytes()
    off = struct.unpack_from(">Q", b, 40)[0]; size, count = struct.unpack_from(">HH", b, 58)
    secs = [struct.unpack_from(">IIQQQQIIQQ", b, off + i * size) for i in range(count)]
    toc = 0x0032D5B0
    data = [(s[3], b[s[4]:s[4] + s[5]]) for s in secs if s[1] == 1 and s[2] & 2]
    opd = {}
    for va, d in data:
        for o in range(0, len(d) - 7, 4):
            w, t = struct.unpack_from(">II", d, o)
            if t == toc: opd[va + o] = w
    named = set()
    for va, d in data:
        for o in range(0, len(d) - 3, 4):
            w, = struct.unpack_from(">I", d, o)
            if w in opd: named.add(opd[w])
    entry, = struct.unpack_from(">Q", b, 24)
    named.add(opd.get(entry, entry))
    return named, set(opd.values()), data

class Program:
    def __init__(self, paths, elf):
        self.functions = scan_all(paths)
        self.at = {f.address: f for f in self.functions if not f.original}
        self.named, self.described, self.data = named_functions(elf)

    def solve(self):
        native = [f for f in self.functions if not f.compat]
        for f in native:
            f.gone = set()
            for v, ss, ls in f.saves.values(): f.gone |= set(ss) | set(ls)
            for i, t in enumerate(f.text):
                if CS.match(t): f.gone.add(i)
                if FROM_LR.match(t) or TO_LR.match(t): f.gone.add(i)
        self.finish(native)

    def finish(self, native):
        # A register restored in a line that is left out must not be read after it, and one that
        # held the link register must have gone nowhere else.
        for f in native: self.blocks(f)
        for turn in range(40):
            self.fixpoint(native)
            bad = [f for f in native if self.wrong(f)]
            if not bad: break
            for f in bad: f.compat = f.why
            native = [f for f in native if not f.compat]
        self.native = native
        self.turns = turn + 1

    def wrong(self, f):
        live = self.lines(f)
        for i in f.gone:
            if not f.reached[i]: continue
            d = f.define[i]
            if d & live[i + 1] and not (FROM_LR.match(f.text[i])): f.why = "a restored register is read"; return True
            if FROM_LR.match(f.text[i]) and d & live[i + 1]: f.why = "the return address is read"; return True
        if f.live_in >> LR & 1: f.why = "link register read"; return True
        return False

    def effect(self, f, i):
        """(kills, uses) of a line that is a call."""
        k = f.kind[i]
        if k in ("call", "tail"):
            g = self.at.get(f.target[i])
            if g is None: raise SystemExit(f"no code for {f.target[i]:08X}")
            if g.compat: return VOLATILE, g.reads | (self.soft if k == "call" or not g.text[-2].startswith("ps3_hle") else STUB_ARGS) | mask(SP)
            return g.mod, g.live_in
        if k == "syscall": return VOLATILE, mask(SP, *range(3, 12))
        return VOLATILE, self.soft | mask(SP)

    def blocks(self, f):
        f.mod = f.live_in = 0
        f.demand = 0
        f.callees = {f.target[i] for i in range(f.n) if f.kind[i] in ("call", "tail")}
        f.own = 0
        for i in range(f.n):
            if i not in f.gone and f.kind[i] != "skip": f.own |= f.define[i]
            if f.kind[i] in ("icall", "syscall", "stub", "computed"): f.own |= VOLATILE
        f.own &= ~(NONVOL | mask(SP, TOC, LR))
        f.pred = [[] for _ in range(f.n + 1)]
        for i, s in enumerate(f.succ):
            for j in s: f.pred[j].append(i)
        f.live = [0] * (f.n + 1)

    def lines(self, f):
        """Backward: live before each line."""
        live = f.live
        work, queued = list(range(1, f.n - 1)), [True] * (f.n + 1)
        out = f.demand
        while work:
            i = work.pop(); queued[i] = False
            after = 0
            for j in f.succ[i]: after |= live[j] if j < f.n - 1 else out
            k = f.kind[i]
            if i in f.gone or k in ("skip", "label"): v = after
            elif k in ("call", "icall", "syscall"):
                kills, uses = self.effect(f, i)
                # Behind a call the ABI leaves only results; what a pointer call "may read" is not a wish for more.
                v = after & ~kills | uses | f.use[i]
            elif k == "stub": v = STUB_ARGS | mask(SP)
            elif k == "tail":
                kills, uses = self.effect(f, i)
                g = self.at.get(f.target[i])
                v = after | uses | f.use[i] | (out & ~kills)
            elif k == "computed": v = after | ARGS & self.soft | mask(SP, CTR)
            elif k == "exit": v = (after & ~f.define[i] if f.kill[i] else after) | f.use[i] | out
            else: v = (after & ~f.define[i] if f.kill[i] else after) | f.use[i]
            v &= ~mask(TOC, TLS)
            if v != live[i]:
                live[i] = v
                for j in f.pred[i]:
                    if not queued[j]: queued[j] = True; work.append(j)
        return live

    def fixpoint(self, native):
        for f in native: f.mod = f.own; f.live_in = 0; f.demand = 0; f.live = [0] * (f.n + 1)
        callers = {}
        for f in native:
            for c in f.callees: callers.setdefault(c, set()).add(f)
        # MOD: forward through calls
        work = list(native)
        while work:
            f = work.pop(); m = f.own
            for c in f.callees:
                g = self.at.get(c)
                m |= VOLATILE & ~mask(LR) if g is None or g.compat else g.mod
            if m != f.mod:
                f.mod = m; work += callers.get(f.address, ())
        compat_calls = {t for f in self.functions if f.compat for t in re.findall(r"func_([0-9A-F]{8})", "\n".join(f.text[1:]))}
        self.outside = {int(x, 16) for x in compat_calls} | self.named
        # What a function with the old contract reads: every argument register its text, or the text
        # behind its hook, reads anywhere.
        for g in self.functions: g.reads = 0
        for g in self.functions:
            if g.compat or g.original:
                for u in g.use: self.at.get(g.address, g).reads |= u & ARGS
        # What a call through a pointer reads: what any function a pointer can reach reads.
        self.soft = mask(3, 4)
        for g in self.functions:
            if g.compat and g.address in self.named: self.soft |= STUB_ARGS | mask(33, 34, 35, 36, 37) | g.reads & ARGS
        through = {f for f in native if any(k in ("icall", "computed") for k in f.kind) or any(self.at[c].compat for c in f.callees)}
        for f in native:
            if f.address in self.outside: f.demand = mask(3, 33) & f.mod
        self.odd = {}
        work, queued = list(native), set(native)
        while work:
            f = work.pop(); queued.discard(f)
            live = self.lines(f)
            v = live[1]
            again = set()
            if v != f.live_in:
                f.live_in = v; again |= callers.get(f.address, set())
                if f.address in self.outside and v & ARGS & ~self.soft: self.soft |= v & ARGS; again |= through
            for i in range(1, f.n - 1):
                if f.kind[i] not in ("call", "tail"): continue
                g = self.at.get(f.target[i])
                if g is None or g.compat: continue
                if f.kind[i] == "tail": want = f.demand
                else:
                    want = 0
                    for j in f.succ[i]: want |= live[j] if j < f.n - 1 else f.demand
                want &= g.mod
                if want & ~RESULTS:
                    # wanted only by a call through a pointer further on: garbage in the original too
                    want = want & RESULTS | self.hard(f, i, want & ~RESULTS)
                if want & ~g.demand: g.demand |= want; again.add(g)
            for g in again:
                if g not in queued: queued.add(g); work.append(g)

    def hard(self, f, i, want):
        """Of these registers, the ones an instruction reads behind line i before they are set."""
        found, seen, work = 0, {}, [(j, want) for j in f.succ[i]]
        while work:
            j, w = work.pop()
            w &= ~seen.get(j, 0)
            if not w or j >= f.n - 1: continue
            seen[j] = seen.get(j, 0) | w
            k = f.kind[j]
            if j in f.gone or k in ("skip", "label"): pass
            else:
                if k in ("call", "tail"):
                    g = self.at.get(f.target[j])
                    if g and not g.compat: found |= w & self.really(g)
                    w &= ~self.effect(f, j)[0]
                elif k in ("icall", "syscall", "stub", "computed"): found |= w & f.use[j]; w &= ~VOLATILE
                else:
                    found |= w & f.use[j]
                    if f.kill[j]: w &= ~f.define[j]
            for s in f.succ[j]: work.append((s, w))
        if found: self.odd[(f.address, i)] = found
        return found

    def really(self, g):
        """Registers beyond the ABI's arguments that g reads."""
        return g.live_in & ~ARGS
