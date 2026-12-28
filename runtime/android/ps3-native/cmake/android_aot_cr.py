"""Keep the condition register of lifted PPU code in C locals.

The lifter writes every compare into ctx->cr, so each one costs about ten
instructions although the next branch is nearly always its only reader. Here
each 4-bit field becomes a local, and ctx->cr is written or read only where
another function may see it. "May" is decided by data flow over the whole
program, with no assumption about the PPC ABI:

  live-in(X)  the CR bits X, or anything it passes control to, reads before
              writing them
  returned    the bits read after some call returns (one set for all calls)

An indirect call, an import or a system call may reach any function. A field is
stored before a call, tail jump or return only if it is live there and this
function may have changed it, and reloaded after a call only if this function
uses it. A nonlocal return resumes at the label after a call, where the reload
is too.

A prologue saves the whole register to the guest stack. Of that word only the
fields that some mtcrf of the program restores are stored; the others read as 0
there.

The lifted code has a small closed set of statements that touch ctx->cr. One
that is not recognised stops the build.
"""
import re

ALL = 0xFFFFFFFF                                         # sets of CR bits are 32-bit masks
CALL = re.compile(r"(?<![:\w])(func_[0-9A-F]{8})\(ctx\); DRAIN_TRAMPOLINE")
ANY_CALL = re.compile(r"\b(?:ps3_indirect_call(?:_to)?|lv2_syscall|ps3_hle_call)\(")
TAIL = re.compile(r"\{ g_trampoline_fn = \(void\(\*\)\(void\*\)\)(\w+); return; \}")
LABEL = re.compile(r"^\s*(loc_[0-9A-Fa-f]+|aot_resume_[0-9A-Fa-f]+):")
GOTO = re.compile(r"\bgoto (\w+);")
BIT = re.compile(r"\(\(ctx->cr >> (\d+)\) & 1\)")
BIT31 = re.compile(r"\(ctx->cr >> \(31 - (\d+)\)\) & 1")
FIELD_DEF = re.compile(r"ctx->cr = \(ctx->cr & ~\(0xFu << (\d+)\)\) \| \((cr_val|field) << (\d+)\);")
FIELD_USE = re.compile(r"\(ctx->cr >> (\d+)\) & 0xF\b")
BIT_DEF = re.compile(r"ctx->cr = \(ctx->cr & ~\(1u << \(31 - (\d+)\)\)\) \| \((.+?) << \(31 - (\d+)\)\);")
MASK_DEF = re.compile(r"ctx->cr = \(ctx->cr & 0x([0-9A-Fa-f]+)u\) \| \(\(uint32_t\)(ctx->gpr\[\d+\]) & 0x([0-9A-Fa-f]+)u\);")
RECORD_DEF = re.compile(r"ctx->cr = \(ctx->cr & 0x0FFFFFFFu\) \| \(_c << 28\);")
VECTOR_DEF = re.compile(r"ctx->cr = \(ctx->cr & ~0xF0u\) \| \(_c6 << 4\);")
STORE_DEF = re.compile(r"ctx->cr = \(ctx->cr & ~\(0xFu << (\d+)\)\) \| \(_sc \? \(2u << (\d+)\) : 0u\) \| \(\(ctx->xer >> 31\) << (\d+)\);")
FULL_USE = re.compile(r"(ctx->gpr\[\d+\]) = ctx->cr(?: & 0x([0-9A-Fa-f]+)u)?;")


class Unknown(ValueError):
    pass


def fields_of(bits: int) -> list[int]:
    return [n for n in range(8) if bits >> (4 * n) & 15]


def whole(bits: int) -> int:
    return sum(15 << (4 * n) for n in fields_of(bits))


def nibbles(mask: int) -> int:
    if whole(mask) != mask:
        raise Unknown(f"partial CR field mask {mask:08X}")
    return mask


SAVE = re.compile(r"^\s*ctx->gpr\[(\d+)\] = ctx->cr;$")
MASKED_SAVE = re.compile(r"= ctx->cr & 0x([0-9A-Fa-f]+)u;")


def saved_fields(functions) -> int:
    """Fields that an mtcrf may take from a word saved by a full mfcr."""
    fields = 0
    for lines in functions:
        own = {int(m[1], 16) for line in lines for m in [MASKED_SAVE.search(line)] if m}
        for line in lines:
            m = MASK_DEF.search(line)
            # A mask this function also saves on its own is restored from that.
            if m and int(m[3], 16) not in own:
                fields |= nibbles(int(m[3], 16))
    return fields


def only_saved(lines, i, reg) -> bool:
    """The mfcr at line i goes to the stack and nowhere else."""
    name = f"ctx->gpr[{reg}]"
    store = re.compile(rf"^\s*vm_write32\(ctx->gpr\[1\] \+ -?0x[0-9A-Fa-f]+, {re.escape(name)}\);$")
    stored = False
    for line in lines[i + 1:]:
        if name in line:
            if store.match(line):
                stored = True
                continue
            return stored and bool(re.match(rf"^\s*{re.escape(name)} = (?!.*{re.escape(name)})", line))
        if stored and (CALL.search(line) or ANY_CALL.search(line)):
            return True                                  # volatile across calls
        if not stored and (LABEL.match(line) or GOTO.search(line) or "return;" in line):
            return False
    return stored


def lower(line: str, full: int = ALL):
    """(new text, bits read, bits written) of one line that names ctx->cr."""
    use = kill = 0

    def same(a, b):
        if a != b or int(a) % 4:
            raise Unknown(line)
        return int(a) // 4

    def field_def(m):
        nonlocal kill
        n = same(m[1], m[3]); kill |= 15 << (4 * n)
        return f"PPU_CR_ORIG({m[0]}) _cr{n} = {m[2]};"

    def store_def(m):
        nonlocal kill
        n = same(m[1], m[2]); same(m[1], m[3]); kill |= 15 << (4 * n)
        return f"PPU_CR_ORIG({m[0]}) _cr{n} = (_sc ? 2u : 0u) | (ctx->xer >> 31);"

    def bit_def(m):
        nonlocal kill
        if m[1] != m[3]:
            raise Unknown(line)
        s = 31 - int(m[1]); kill |= 1 << s               # the other three bits stay
        return f"PPU_CR_ORIG({m[0]}) _cr{s // 4} = (_cr{s // 4} & ~(1u << {s % 4})) | ({m[2]} << {s % 4});"

    def mask_def(m):
        nonlocal kill
        keep, take = int(m[1], 16), int(m[3], 16)
        if keep ^ take != 0xFFFFFFFF:
            raise Unknown(line)
        fields = nibbles(take); kill |= fields
        return f"PPU_CR_ORIG({m[0]}) " + " ".join(
            f"_cr{n} = ((uint32_t){m[2]} >> {4 * n}) & 15u;" for n in fields_of(fields))

    def record_def(m):
        nonlocal kill
        kill |= 15 << 28
        return f"PPU_CR_ORIG({m[0]}) _cr7 = _c;"

    def vector_def(m):
        nonlocal kill
        kill |= 15 << 4
        return f"PPU_CR_ORIG({m[0]}) _cr1 = _c6;"

    def bit_use(m):
        nonlocal use
        s = int(m[1]); use |= 1 << s
        return f"PPU_CR_BIT({s // 4}, {s % 4})"

    def bit31_use(m):
        nonlocal use
        s = 31 - int(m[1]); use |= 1 << s
        return f"PPU_CR_BIT({s // 4}, {s % 4})"

    def field_use(m):
        nonlocal use
        n = same(m[1], m[1]); use |= 15 << (4 * n)
        return f"PPU_CR_FIELD({n})"

    def full_use(m):
        nonlocal use
        fields = nibbles(int(m[2], 16)) if m[2] else full
        use |= fields
        return f"{m[1]} = " + " | ".join(f"(PPU_CR_FIELD({n}) << {4 * n})" for n in fields_of(fields)) + ";"

    # The definitions first: they contain the text of the uses. Their original
    # statement is hidden from the later patterns.
    hidden: list[str] = []

    def hide(fn):
        def g(m):
            text = fn(m)
            head = f"PPU_CR_ORIG({m[0]})"
            assert text.startswith(head)
            hidden.append(head)
            return f"\0{len(hidden) - 1}\0" + text[len(head):]
        return g

    for pattern, fn in ((FIELD_DEF, field_def), (STORE_DEF, store_def), (BIT_DEF, bit_def),
                        (MASK_DEF, mask_def), (RECORD_DEF, record_def), (VECTOR_DEF, vector_def)):
        line = pattern.sub(hide(fn), line)
    for pattern, fn in ((BIT, bit_use), (BIT31, bit31_use), (FULL_USE, full_use), (FIELD_USE, field_use)):
        line = pattern.sub(fn, line)
    if "ctx->cr" in line.replace("ctx->cr_", ""):
        raise Unknown(line)
    line = re.sub("\0(\\d+)\0", lambda m: hidden[int(m[1])], line)
    return line, use, kill


class Function:
    """Events of one function: (line, uses, kills, writes, successors, exits)."""

    def __init__(self, name, start, lines, saved=ALL):
        self.name, self.start, self.lines = name, start, lines
        self.text = list(lines)
        self.touches = 0
        labels = {}
        ops = []        # [line, use, kill, write, call, tail, ret, gotos, falls]
        for i, line in enumerate(lines):
            m = LABEL.match(line)
            use = kill = write = 0
            call = tail = None
            if "ctx->cr" in line:
                self.text[i], use, kill = lower(
                    line, saved if (s := SAVE.match(line)) and only_saved(lines, i, s[1]) else ALL)
                self.touches |= use | kill
                write = kill
            if m:
                labels[m[1]] = len(ops)
            gotos = GOTO.findall(line)
            t = TAIL.search(line)
            c = CALL.search(line)
            if t:
                tail = t[1]
            if c:
                call = c[1]
            elif ANY_CALL.search(line):
                call = "*"
            elif "(ctx)" in line and not t and "PPU_SCHEDULE" not in line and "ppu_aot_frame" not in line:
                raise Unknown(line)
            body = line if not t else line.replace(t[0], "")
            ret = bool(re.search(r"\breturn;", body))
            stripped = line.strip()
            conditional = stripped.startswith("if (")
            falls = not ((ret or t or gotos) and not conditional)
            if stripped.startswith("case 0x"):
                falls = True                             # the resume switch
            if use or write or call or tail or ret or gotos or m:
                ops.append([i, use, kill, write, call, tail, ret, gotos, falls])
        ops.append([len(lines) - 1, 0, 0, 0, None, None, True, [], False])
        self.ops = ops
        self.succ = [[labels[g] for g in op[7]] + ([k + 1] if op[8] else []) for k, op in enumerate(ops)]
        self.pred = [[] for _ in ops]
        for k, ss in enumerate(self.succ):
            for s in ss:
                self.pred[s].append(k)
        self.callees = {x for op in ops for x in (op[4], op[5]) if x}
        self.live = [0] * len(ops)                       # live before each op
        self.after = [0] * len(ops)                      # live after its call or on falling through

    def exits(self, op, livein, any_in, returned):
        """Fields that must be in ctx->cr when the op leaves this function."""
        need = 0
        if op[6]:
            need |= returned
        if op[5]:
            need |= livein.get(op[5], any_in)
        return need

    def solve(self, livein, any_in, returned):
        work = list(range(len(self.ops)))
        queued = [True] * len(self.ops)
        while work:
            k = work.pop()
            queued[k] = False
            op = self.ops[k]
            out = 0
            for s in self.succ[k]:
                out |= self.live[s]
            self.after[k] = out
            before = out | self.exits(op, livein, any_in, returned)
            if op[4]:
                before |= any_in if op[4] == "*" else livein.get(op[4], any_in)
            before = (before & ~op[2]) | op[1]
            if before != self.live[k]:
                self.live[k] = before
                for p in self.pred[k]:
                    if not queued[p]:
                        queued[p] = True
                        work.append(p)
        return self.live[0]

    def calls_after(self):
        fields = 0
        for k, op in enumerate(self.ops):
            if op[4]:
                fields |= self.after[k]
        return fields

    def emit(self, livein, any_in, returned):
        ops, n = self.ops, len(self.ops)
        # Fields this function may have changed since ctx->cr was last up to date.
        dirty = [0] * n
        work = list(range(n))
        flush = [0] * n
        while work:
            k = work.pop()
            d = 0
            for p in self.pred[k]:
                op = ops[p]
                d |= 0 if op[4] else (dirty[p] | op[3])
            if d != dirty[k]:
                dirty[k] = d
                work.extend(self.succ[k])
        for k, op in enumerate(ops):
            need = self.exits(op, livein, any_in, returned)
            if op[4]:
                need |= self.after[k] | (any_in if op[4] == "*" else livein.get(op[4], any_in))
            # Fields are stored whole, so with all their needed bits.
            flush[k] = need & whole(need & dirty[k])
        # Which fields the locals must hold: uses here and the stores above.
        local = [0] * n
        out_of = [0] * n
        work = list(range(n))
        while work:
            k = work.pop()
            op = ops[k]
            out = 0
            for s in self.succ[k]:
                out |= local[s]
            out_of[k] = out
            if op[4]:
                out = 0                                  # reloaded after the call
            before = (out & ~op[2]) | op[1] | flush[k]
            if before != local[k]:
                local[k] = before
                work.extend(self.pred[k])
        text = list(self.text)
        stores = loads = 0
        held = 0
        for k in range(n):
            held |= flush[k] | (out_of[k] if ops[k][4] else 0)
        for k, op in enumerate(ops):
            i = op[0]
            if flush[k]:
                stores += 1
                store = f"PPU_CR_STORE({whole(flush[k]):#010x}u, " + " | ".join(
                    f"(_cr{f} << {4 * f})" for f in fields_of(flush[k])) + ");"
                if op[4] or not text[i].strip().startswith("if ("):
                    text[i] = f"        {store}\n{text[i]}"
                else:                                    # if (...) return; or a conditional tail jump
                    text[i] = re.sub(r"\breturn;", f"{{ {store} return; }}", text[i])
            if op[4] and out_of[k]:
                loads += 1
                load = "        " + " ".join(f"_cr{f} = PPU_CR_LOAD({f});" for f in fields_of(out_of[k]))
                # After the resume label, which is on the next line.
                at = i + 1 if i + 1 < len(text) and text[i + 1].startswith("aot_resume_") else i
                text[at] = f"{text[at]}\n{load}"
        if self.touches or held:
            used = fields_of(self.touches | local[0] | held)
            decl = "    uint32_t " + ", ".join(
                f"_cr{f} = " + (f"PPU_CR_LOAD({f})" if local[0] >> (4 * f) & 15 else "0") for f in used) + ";"
            decl += " " + " ".join(f"(void)_cr{f};" for f in used)
            text[0] = f"{text[0]}\n{decl}"
        return text, stores, loads


START = re.compile(r"^(?:static )?void (func_[0-9A-F]{8}(?:_original)?)\(ppu_context\* (?:__restrict )?ctx\) \{$")


def transform(texts: list[str]) -> tuple[list[str], str]:
    files, functions = [], []
    for text in texts:
        lines = text.split("\n")
        files.append(lines)
        i = 0
        while i < len(lines):
            m = START.match(lines[i])
            if not m:
                if "ctx->cr" in lines[i] and lines[i].lstrip().startswith(("ctx->cr", "if ((ctx->cr")):
                    raise Unknown(lines[i])
                i += 1
                continue
            end = lines.index("}", i)
            functions.append((len(files) - 1, m[1], i, lines[i:end + 1]))
            i = end + 1
    saved = saved_fields(f[3] for f in functions)
    functions = [(index, Function(name, i, body, saved)) for index, name, i, body in functions]
    # A hooked function is entered through its wrapper; the wrapper's name
    # stands for "anything", which is what a hook may call.
    livein = {f.name: 0 for _, f in functions}
    any_in = returned = 0
    changed = set(livein)
    everything = True
    while changed or everything:
        now, everything = changed, False
        changed = set()
        for _, f in functions:
            if f.name in now or f.callees & now or "*" in now:
                new = f.solve(livein, any_in, returned)
                if new != livein[f.name]:
                    livein[f.name] = new
                    changed.add(f.name)
        new_any = new_ret = 0
        for _, f in functions:
            new_any |= livein[f.name]
            new_ret |= f.calls_after()
        if (new_any, new_ret) != (any_in, returned):
            any_in, returned = new_any, new_ret
            changed.add("*")
    stores = loads = 0
    for index, f in reversed(functions):
        text, s, l = f.emit(livein, any_in, returned)
        stores += s
        loads += l
        files[index][f.start:f.start + len(f.lines)] = text
    note = (f"{len(functions)} functions, saved fields {saved:08X}, returned fields {returned:08X}, reachable {any_in:08X}, "
            f"{stores} stores and {loads} loads of ctx->cr left")
    return ["\n".join(lines) for lines in files], note
