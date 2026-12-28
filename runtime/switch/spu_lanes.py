"""What of each SPU register is still needed, over the whole program, and what follows from it.

The SPU has only 128-bit registers and only 16-byte loads and stores. A compiler for it that
stores one float writes: read the 16 bytes around it, make a mask from the address, put the word
in its place, write the 16 bytes. Scalar code -- a sound mixer's loop over samples -- is mostly
that. This pass follows, backwards through every routine and call until nothing changes, whether
word 0 (the "preferred slot", where scalars live) and whether words 1-3 of each register can
still be read by anyone. Then
  * the four statements of a scalar store become a store of 1, 2, 4 or 8 bytes;
  * a 16-byte load turned so that a scalar comes first, with only word 0 needed, becomes a load
    of that word;
  * a value nobody needs is not computed, and not copied to or from the context around calls.
Nothing that can be read changes: memory is written with the same bytes, and a register differs
only in words that are always overwritten before they are read.

What bounds the analysis: the translated program is all the code there is (one image, resident);
an indirect jump may also go behind any call (a return);
what an indirect call or jump can reach is what the image names: every address of translated code
that stands as a word in its data or as a constant in its code;
the runtime itself reads registers only as the arguments of channel writes and at a stop."""
import re, struct, sys
from pathlib import Path

LOW, HIGH = 1, 2
FULL = (1 << 128) - 1
R = re.compile(r"\br(\d+)\b")
FUNC = re.compile(r"^(?:static )?void (\w*?)(spu_func_([0-9A-F]{8}))(_block)?\(spu_context\* ctx\)")
LANEWISE = set("""a ai sf sfi and andi or ori xor xori nor nand andc orc eqv fa fs fm fma fms fnms ceq ceqi cgt cgti clgt clgti
 selb shl shli rotm rotmi rotma rotmai rot roti csflt cuflt cflts cfltu fi frest frsqest xshw xsbh ah ahi sfh sfhi ceqh ceqhi cgth cgthi
 clgth clgthi ceqb ceqbi cgtb cgtbi clgtb clgtbi andbi orbi xorbi andhi orhi xorhi rothi roth rothmi rothm rotmahi rotmah shlh shlhi
 mpy mpyi mpyu mpyui mpyh mpyhh mpyhhu mpys mpya mpyhha mpyhhau iohl addx sfx cg bg cgx bgx clz cntb avgb absdb sumb fceq fcgt fcmeq fcmgt""".split())
NONE = {"il", "ila", "ilh", "ilhu", "fsmbi", "link", "fscrrd"}
FROM_LOW = {"cbd", "chd", "cwd", "cdd", "cbx", "chx", "cwx", "cdx", "fsm", "fsmh", "fsmb"}
TURN = {"rotqby", "shlqby", "rotqmby", "rotqbi", "shlqbi", "rotqmbi", "rotqbybi", "shlqbybi", "rotqmbybi"}

class Set:
    """Demand: a mask of registers for word 0 and one for words 1-3."""
    __slots__ = ("lo", "hi")
    def __init__(self, lo=0, hi=0): self.lo, self.hi = lo, hi
    def __or__(self, o): return Set(self.lo | o.lo, self.hi | o.hi)
    def __eq__(self, o): return self.lo == o.lo and self.hi == o.hi
    def kill(self, r): return Set(self.lo & ~(1 << r), self.hi & ~(1 << r))
    def need(self, r, what): return Set(self.lo | ((what & LOW) and 1 << r), self.hi | ((what & HIGH) and 1 << r))
    def of(self, r): return (self.lo >> r & 1) | (self.hi >> r & 1) << 1
ALL = Set(FULL, FULL)

ASSIGN = re.compile(r"^r(\d+) = spu_(\w+)\((.*)\);$")
READ = re.compile(r"^r(\d+) = spu_(?:region|ls)_read128\(ctx, (.*)\);$")
WRITE = re.compile(r"^spu_region_write128\(ctx, (&seg_\w+), (.*), r(\d+)\);$")
WRITE_LS = re.compile(r"^spu_ls_write128\(ctx, (.*), r(\d+)\);$")
CALL = re.compile(r"^SPU_REGION_CALL\((\d+), .*?, .*?, &seg_\w+, \w*spu_func_([0-9A-F]{8})\);$")
BLOCK_CALL = re.compile(r"^r(\d+) = spu_link\(0x[0-9A-F]+\); \{ SPU_CODE_SAVE\(ctx\);.*?host_depth\+\+; \w*spu_func_([0-9A-F]{8})\(ctx\);")
MOVES = re.compile(r"(?:r(\d+) = ctx->gpr\[\1\]; ?|ctx->gpr\[(\d+)\] = r\2; ?)")
DIRECT = re.compile(r"SPU_DIRECT\(ctx, 0x([0-9A-Fa-f]+), \w*spu_func_([0-9A-F]{8})\w*\);")
IF_OPEN = re.compile(r"^if \((.*)\) \{$")
PURE_NOTE = re.compile(r"^(?:SPU_REGION_AT\(.*\);|SPU_REGION_AFTER\(\);|spu_code_enter\(.*\);|/\*.*\*/;?|u128 .*;|SPU_REGION_ENTER\(.*\);|\{|\}|)$")

class Function:
    def __init__(self, address, lines, region):
        self.address, self.lines, self.region = address, lines, region
        self.labels, self.entry = {}, Set()

def plain(line):
    """The statement with context registers written as locals, moves between the two removed."""
    return re.sub(r"ctx->gpr\[(\d+)\]", r"r\1", MOVES.sub("", line.strip())).strip()

def named_addresses(elf, text):
    """Addresses of code that the image holds as data, or builds as constants."""
    b = Path(elf).read_bytes()
    table = {int(x, 16) for x in re.findall(r"\{ 0x([0-9A-F]{8})u, \w*spu_", text)}
    phoff, = struct.unpack_from(">I", b, 28)
    size, count = struct.unpack_from(">HH", b, 42)
    memory = bytearray(1 << 18)
    for i in range(count):
        kind, off, va, _, n = struct.unpack_from(">5I", b, phoff + i * size)
        if kind == 1: memory[va:va + n] = b[off:off + n]
    found = {w for w in struct.unpack(">65536I", memory) if w in table}
    found |= {int(x, 0) for x in re.findall(r"spu_il[ah]?\((\w+?)u?\)", text)} & table
    high = {int(x, 0) for x in re.findall(r"spu_ilhu\((\w+?)u?\)", text)}
    low = {int(x, 0) & 0xFFFF for x in re.findall(r"spu_iohl\([^,]*, (\w+?)u?\)", text)}
    found |= {a for a in table if a >> 16 in high and a & 0xFFFF in low}
    start, = struct.unpack_from(">I", b, 24)
    # A routine starts where the code before it cannot run on: behind a return or a jump, and the
    # no-ops that fill up. A number in the data that points anywhere else is only a number.
    def begins(a):
        while a > 128:
            a -= 4
            w, = struct.unpack_from(">I", memory, a)
            if w >> 21 not in (0x001, 0x201): return w >> 21 in (0x1A8, 0) or w >> 23 in (0x64, 0x60)     # bi, stop; br, bra
        return True
    heads = {int(x, 16) for x in re.findall(r"SPU_REGION_ENTER\(\d+, \d+, 0x([0-9A-F]+),", text)}
    return {a for a in found if a in heads or begins(a)} | {start}

class Program:
    def __init__(self, text, named=None):
        self.named = named
        self.text = text.split("\n")
        self.functions, self.where = [], []
        i, blocks = 0, []
        while i < len(self.text):
            m = FUNC.match(self.text[i])
            if not m or self.text[i].rstrip().endswith(";"): i += 1; continue
            end = i
            while self.text[end] != "}": end += 1
            body = self.text[i:end + 1]
            region = any("SPU_REGION_ENTER" in l for l in body[:4])
            f = Function(int(m[3], 16), body, region)
            (self.functions if region else blocks).append(f)
            self.where.append((i, end, f))
            i = end + 1
        inside = {int(l.strip()[2:10], 16) for f in self.functions for l in f.lines if re.match(r"^B_[0-9A-F]{8}:;", l.strip())}
        inside |= {f.address for f in self.functions}
        self.extra = [f for f in blocks if f.address not in inside]          # run only as blocks
        self.at, self.back, self.now = {}, {}, None
        # Every jump through a register in this program calls a method; there are no jump tables.
        # tests/spu_lanes.sh watches that no indirect branch goes anywhere else.
        self.strange = {}
        self.prepare()

    def prepare(self):
        for f in self.functions + self.extra:
            f.plain = [plain(l) for l in f.lines]
            f.label = {}
            for i, l in enumerate(f.plain):
                m = re.match(r"^(\w+):(?: ?;|$)", l)
                if m: f.label[m[1]] = i
            stack, f.close = [], {}
            for i, l in enumerate(f.plain):
                if l.endswith("{") and not l.endswith("}") and i: stack.append(i)
                elif l == "}" and stack: f.close[stack.pop()] = i
            f.demand = [Set() for _ in f.plain] + [Set()]
            f.insert, masks = {}, {}
            for i, l in enumerate(f.plain):
                a = ASSIGN.match(l)
                if re.match(r"^\w+:", l) or "SPU_REGION_CALL" in l or (not a and "ctx->gpr" in f.lines[i]): masks = {}
                if not a:
                    for r in re.findall(r"^r(\d+) = ", l): masks.pop(r, None)
                    continue
                x = a[3].split(", ")
                if a[2] == "shufb" and x[2][1:] in masks: f.insert[i] = masks[x[2][1:]]
                masks.pop(a[1], None)
                if a[2] in ("cbd", "chd", "cwd", "cdd", "cbx", "chx", "cwx", "cdx"): masks[a[1]] = a[2]
            f.back, f.back_to = Set(), set()

    def place(self, address):
        return self.at.get(address, Set())

    def give(self, address, demand):
        """Whoever returns from the code at this address comes back to this demand."""
        old = self.back.get(address)
        if old is None or old | demand != old: self.back[address] = (old or Set()) | demand; self.grew = True

    def exits(self, t):
        """Demand of the ways out written in this line, or None."""
        d, found = Set(), False
        for m in DIRECT.finditer(t):
            d |= self.place(int(m[2], 16)); found = True
            self.give(int(m[2], 16), self.now.back)
        if "SPU_RET(ctx)" in t: d |= self.now.back.need(0, LOW); found = True
        m = re.search(r"SPU_RET_REG\(ctx, (\d+)\)", t)
        if m: d |= self.now.back.need(int(m[1]), LOW); found = True
        if "g_spu_trampoline_fn = spu_indirect_branch; return;" in t: d |= self.now.back | self.indirect; found = True
        if "spu_halt" in t: found = True
        return d if found else None

    def step(self, f, i, after):
        """Demand before line i, given the demand after it."""
        t = f.plain[i]
        if PURE_NOTE.match(t): return after
        if re.match(r"^\w+:(?: ?;|$)", t) or t in ("SPU_REGION_BARRIER();", "spu_arch_fence();"): return after
        m = re.match(r"^(?:SPU_REGION_BARRIER\(\); )?goto (\w+);$", t)
        if m: return f.demand[f.label[m[1]]]
        m = re.match(r"^if \(([^{}]*?)\) (?:\{ )?(?:SPU_REGION_BARRIER\(\); )?goto (\w+);(?: \})?$", t)
        if m and "ctx" not in m[1]:
            d = after | f.demand[f.label[m[2]]]
            for a in R.findall(m[1]): d = d.need(int(a), LOW)
            return d
        m = READ.match(t)
        if m:
            d = after.kill(int(m[1]))
            if after.of(int(m[1])):
                for a in R.findall(m[2]): d = d.need(int(a), LOW)
            return d
        m = NARROW.match(t)
        if m:
            d = after
            for a in R.findall(m[3]) + R.findall(m[4]): d = d.need(int(a), LOW)
            return d.need(int(m[5]), LOW | HIGH if m[1] == "8" else LOW)
        m = WORD.match(t)
        if m:
            d = after.kill(int(m[1]))
            if after.of(int(m[1])):
                for a in R.findall(m[2]): d = d.need(int(a), LOW)
            return d
        m = ASSIGN.match(t)
        if m and "ctx" not in m[3]:
            r, op, args = int(m[1]), m[2], m[3].split(", ")
            want = after.of(r)
            d = after.kill(r)
            if not want: return d
            regs = [int(a[1:]) if re.match(r"^r\d+$", a) else None for a in args]
            if any(x is None and not re.match(r"^-?(?:0x)?[0-9A-Fa-f]+u?$", a) for x, a in zip(regs, args)): return self.unknown(t, d)
            if op in NONE: return d
            for k, x in enumerate(regs):
                if x is None: continue
                if op in LANEWISE: need = want
                elif op in FROM_LOW: need = LOW
                elif op in TURN: need = LOW | HIGH if k == 0 else LOW
                elif op in ("rotqbyi", "shlqbyi"):
                    n = int(args[1], 0)
                    need = want if n == 0 else HIGH if want == LOW and n % 4 == 0 and 0 < n < 16 else LOW | HIGH
                elif op == "shufb" and k == 0 and f.insert.get(i, "cdd")[1] != "d": need = LOW
                else: need = LOW | HIGH
                d = d.need(x, need)
            return d
        m = WRITE.match(t) or WRITE_LS.match(t)
        if m:
            d = after.need(int(m[m.lastindex]), LOW | HIGH)
            for a in R.findall(m[m.lastindex - 1]): d = d.need(int(a), LOW)
            return d
        m = CALL.match(t) or BLOCK_CALL.match(t)
        if m:
            self.give(int(m[2], 16), after)
            return after.kill(int(m[1])) | self.place(int(m[2], 16)).kill(int(m[1]))
        m = re.match(r"^\{ uint32_t _tg = r(\d+)\._u32\[0\]; r(\d+) = spu_link\(.*spu_indirect_branch\(ctx\);", t)
        if m:
            self.behind_indirect |= after
            return (after | self.indirect).kill(int(m[2])).need(int(m[1]), LOW)
        m = re.match(r"^r(\d+) = (?:spu_rdch\(ctx, \w+\)|spu_pref_u32\(spu_rchcnt\(ctx, \w+\)\));$", t)
        if m: return after.kill(int(m[1]))
        m = re.match(r"^spu_wrch\(ctx, [\w ]+, r(\d+)\);$", t)
        if m: return after.need(int(m[1]), LOW)
        m = re.match(r"^ctx->stop_code = \w+; ctx->status = SPU_STATUS_STOPPED_BY_STOP; spu_stop\(ctx\); (return;|if \(ctx->status != SPU_STATUS_RUNNING\) return;)$", t)
        if m:                                       # the runtime reads the arguments of the system call
            d = Set() if m[1] == "return;" else after
            for r in (3, 4, 5, 6): d = d.need(r, LOW | HIGH)
            return d
        m = IF_OPEN.match(t)
        if m and "ctx" not in m[1]:
            d = after | f.demand[f.close[i] + 1]
            for a in R.findall(m[1]): d = d.need(int(a), LOW)
            return d
        out = self.exits(t)
        if out is not None:
            m = re.match(r"^if \((.*?)\) \{", t)
            if m:
                d = after | out
                for a in R.findall(m[1]): d = d.need(int(a), LOW)
                return d
            for a in R.findall(DIRECT.sub("", t)): out = out.need(int(a), LOW)
            return out
        return self.unknown(t, after)

    def unknown(self, t, after):
        k = re.sub(r"\d+", "#", t)[:120]
        self.strange[k] = self.strange.get(k, 0) + 1
        if re.search(r"\bctx\b(?!->)", t): return ALL
        for a in R.findall(t): after = after.need(int(a), LOW | HIGH)
        return after

    def solve(self):
        everything = self.functions + self.extra
        self.at, self.back, self.indirect, self.behind_indirect = {}, {}, Set(), Set()
        self.grew = False
        for f in everything: f.demand, f.back = [Set() for _ in f.plain] + [Set()], Set()
        places = {f: [(f.address, 1)] + [(int(a[2:], 16), i) for a, i in f.label.items() if re.match(r"^B_[0-9A-F]{8}$", a)] for f in everything}
        rounds, changed = 0, True
        while changed:
            changed, rounds, self.grew = False, rounds + 1, False
            self.strange = {}
            for f in everything:
                self.now, again = f, True
                for a, _ in places[f]:
                    f.back |= self.back.get(a, Set())
                    # an indirect call, or a jump through a table, may be how this code was reached
                    if self.named is None or a in self.named: f.back |= self.behind_indirect
                while again:
                    again = False
                    for i in range(len(f.plain) - 2, 0, -1):
                        d = self.step(f, i, f.demand[i + 1])
                        if d != f.demand[i]:
                            f.demand[i] = d
                            again = changed = True
                for a, i in places[f]:
                    old, d = self.at.get(a), f.demand[i]
                    if old is None or old | d != old: self.at[a] = (old or Set()) | d; changed = True
            # a jump through a register returns for whoever jumped
            for f in everything:
                if any("g_spu_trampoline_fn = spu_indirect_branch; return;" in t for t in f.plain):
                    if self.behind_indirect | f.back != self.behind_indirect: self.behind_indirect |= f.back; changed = True
            reach = self.indirect
            for a in self.at:
                if self.named is None or a in self.named: reach = reach | self.at[a]
            if reach != self.indirect: self.indirect = reach; changed = True
            changed = changed or self.grew
        self.returns = Set()
        for f in everything: self.returns |= f.back
        for f in everything:
            for t in f.plain:
                for a in [m[2] for m in DIRECT.finditer(t)] + [m[2] for m in (CALL.match(t), BLOCK_CALL.match(t)) if m]:
                    if int(a, 16) not in self.at: raise SystemExit(f"SPU registers: no code for {a}")
        return rounds

    # ---- rewriting ------------------------------------------------------------------------
    def narrow_stores(self):
        count = 0
        for f in self.functions:
            known, memory = {}, 0                    # register -> (kind, data, time, memory version)
            time, changed_at = 0, {}
            for i, t in enumerate(f.plain):
                time += 1
                same = lambda regs, since: all(changed_at.get(int(r), 0) <= since for r in regs)
                m = WRITE.match(t)
                if m:
                    s = known.get(int(m[3]))
                    if s and s[0] == "shufb":
                        v, q, k = s[1]
                        read, mask = known.get(q), known.get(k)
                        if (read and mask and read[0] == "read" and mask[0] in ("cbd", "chd", "cwd", "cdd") and read[1] == m[2] and read[3] == memory
                                and same(R.findall(m[2]), read[2]) and same([v, q, k], s[2]) and read[2] < s[2] and mask[2] < s[2]
                                and same([mask[1][0]], mask[2])):
                            size = {"cbd": 1, "chd": 2, "cwd": 4, "cdd": 8}[mask[0]]
                            f.lines[i] = f"    nx_region_put({size}, ctx, {m[1]}, {m[2]}, r{mask[1][0]}._u32[0] + {mask[1][1]}, r{v});"
                            f.plain[i] = f.lines[i].strip()
                            count += 1
                    memory += 1
                    continue
                if re.match(r"^\w+:", t) or "SPU_REGION_CALL" in t or "ctx" in re.sub(r"spu_region_read128\(ctx", "", t) or MOVES.search(f.lines[i]):
                    known = {}; memory += 1
                    for r in R.findall(t) + [x for p in MOVES.findall(f.lines[i]) for x in p if x]: changed_at[int(r)] = time
                    continue
                m = READ.match(t)
                a = ASSIGN.match(t)
                if m:
                    known.pop(int(m[1]), None)
                    if m[1] not in R.findall(m[2]): known[int(m[1])] = ("read", m[2], time, memory)   # else the address is gone
                    changed_at[int(m[1])] = time
                elif a:
                    r, args = int(a[1]), a[3].split(", ")
                    known.pop(r, None)
                    if a[2] == "shufb" and all(re.match(r"^r\d+$", x) for x in args) and r not in [int(x[1:]) for x in args]: known[r] = ("shufb", [int(x[1:]) for x in args], time, memory)
                    elif a[2] in ("cbd", "chd", "cwd", "cdd") and args[0][1:] != a[1]: known[r] = (a[2], (int(args[0][1:]), args[1]), time, memory)
                    changed_at[r] = time
        return count

    def narrow_loads(self):
        count = 0
        for f in self.functions:
            known, memory, time, changed_at = {}, 0, 0, {}
            for i, t in enumerate(f.plain):
                time += 1
                if WRITE.match(t) or NARROW.match(t): memory += 1; continue
                if re.match(r"^\w+:", t) or "SPU_REGION_CALL" in t or "ctx" in re.sub(r"spu_region_read128\(ctx", "", t) or MOVES.search(f.lines[i]):
                    known = {}; memory += 1
                    for r in R.findall(t) + [x for p in MOVES.findall(f.lines[i]) for x in p if x]: changed_at[int(r)] = time
                    continue
                m = READ.match(t)
                a = ASSIGN.match(t)
                if m:
                    known.pop(int(m[1]), None)
                    if m[1] not in R.findall(m[2]): known[int(m[1])] = (m[2], time, memory)
                    changed_at[int(m[1])] = time
                elif a:
                    r, args = int(a[1]), a[3].split(", ")
                    if a[2] == "rotqby" and f.demand[i + 1].of(r) == LOW:
                        s = known.get(int(args[0][1:]))
                        if s and s[2] == memory and all(changed_at.get(int(x), 0) <= s[1] for x in R.findall(s[0])):
                            f.lines[i] = f"    r{r} = nx_region_word(({s[0]}), {args[1]}._u32[0]);"
                            f.plain[i] = f.lines[i].strip()
                            count += 1
                    known.pop(r, None)
                    changed_at[r] = time
        return count

    def drop(self):
        values = moves = 0
        for f in self.functions:
            for i in range(1, len(f.lines) - 1):
                t = f.plain[i]
                m = ASSIGN.match(t) or READ.match(t) or WORD.match(t)
                if m and not MOVES.search(f.lines[i]) and not f.demand[i + 1].of(int(m[1])) and "ctx->gpr" not in f.lines[i] and ("ctx" not in t or READ.match(t)):
                    f.lines[i] = ""; values += 1
                    continue
                if not MOVES.search(f.lines[i]): continue
                line, self.now = f.lines[i], f
                if t == "": need = f.demand[i + 1]                             # only moves: what is needed after them
                else:
                    out = self.exits(t)
                    if out is None: continue
                    need = out
                    for a in R.findall(DIRECT.sub("", re.sub(r"^if \(.*?\) \{", "", t))): need = need.need(int(a), LOW)
                def keep(m):
                    nonlocal moves
                    if need.of(int(m[1] or m[2])): return m[0]
                    moves += 1
                    return ""
                f.lines[i] = MOVES.sub(keep, line).rstrip()
        return values, moves

    def result(self):
        out, last = [], 0
        for a, b, f in self.where:
            out += self.text[last:a]
            out += [l for l in f.lines if l.strip() or not f.region]
            last = b + 1
        return "\n".join(out + self.text[last:])

NARROW = re.compile(r"^nx_region_put\((\d), ctx, (&seg_\w+), (.*), (r\d+\._u32\[0\] \+ -?\w+), r(\d+)\);$")
WORD = re.compile(r"^r(\d+) = nx_region_word\((.*)\);$")

def allowed(text, elf):
    """Where an indirect branch may land: what the image names, and behind any call."""
    return named_addresses(elf, text) | {int(x or y, 16) for x, y in re.findall(r"spu_link\(0x([0-9A-F]+)\)|SPU_REGION_CALL\(\d+, 0x([0-9A-F]+)", text)}

def optimize(path, elf, targets=None):
    text = Path(path).read_text()
    p = Program(text, named_addresses(elf, text))
    if targets:
        bits = bytearray(8192)
        for a in allowed(text, elf): bits[a >> 5] |= 1 << (a >> 2 & 7)
        Path(targets).write_text("/* Generated: a bit for every place an indirect branch may land; see spu_lanes.py. */\nstatic const uint8_t nx_spu_targets[8192] = {" + ",".join(map(str, bits)) + "};\n")
    stores = p.narrow_stores()
    p.solve()
    loads = p.narrow_loads()
    rounds = p.solve()
    values, moves = p.drop()
    Path(path).write_text(p.result())
    full = lambda s: bin(s.lo | s.hi).count("1")
    return dict(stores=stores, loads=loads, values=values, moves=moves, rounds=rounds, live_after_return=full(p.returns), at_indirect=full(p.indirect), named=len(p.named), unknown=p.strange)

if __name__ == "__main__":
    print(optimize(*sys.argv[1:3]))
