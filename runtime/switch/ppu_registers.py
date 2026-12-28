"""PPU registers in local variables.

The lifter keeps every guest register in ppu_context and the C++ says so in each statement. The
compiler cannot keep the values in host registers for long: a guest load is a call it knows
nothing about, so all of them go to memory before it and come back after it. This pass gives
each function locals for the registers it uses. They are written to the context only where
something else can look at it -- a call that receives ctx, a return, a tail transfer -- and
only if they may have changed; they are read back after a call only if they are used again.

The analysis works on lines, which the lifter writes one statement each:
  dirty (forward, any path)   changed since the context was last written
  live  (backward, any path)  read before being set again; writing to the context reads too
So a register that is written back on some path is always loaded on the others. A function with
a line of a form not known here is left as it was.

Resuming (PS3_NATIVE_STRICT): a transfer caught in a function continues at the label behind a
call. Registers are loaded behind that label, which serves both ways in.
"""
import multiprocessing, re, sys
from pathlib import Path

TOKEN = re.compile(r"ctx->(gpr\[(\d+)\]|fpr\[(\d+)\]|ctr\b|xer\b)")
START = re.compile(r"^(?:static )?void \w+\(ppu_context\*(?: __restrict)? ctx\) \{$")
LABEL = re.compile(r"^(\w+): ?;?$")
GOTO = re.compile(r"\bgoto (\w+);")
CASE = re.compile(r"^case \w+: goto (\w+);$|^default: goto (\w+);$")
CALL = re.compile(r"^(?:PPU_FX_CALL\(\d+, .*\bctx\)\);|lv2_syscall\(ctx\);|(?:ps3_\w+|func_\w+)\((?:\w+, )?ctx\);)$")
CALL_RETURN = re.compile(r"^((?:ps3_\w+|func_\w+)\((?:\w+, )?ctx\);) return;(?:\s*/\*.*\*/)?$")
SWITCH_END = re.compile(r" default: ps3_indirect_call\(ctx\); return; \} return;$")
CTR, XER = 64, 65
NAMES = [f"_r{n}" for n in range(32)] + [f"_f{n}" for n in range(32)] + ["_ctr", "_xer"]
FIELDS = [f"ctx->gpr[{n}]" for n in range(32)] + [f"ctx->fpr[{n}]" for n in range(32)] + ["ctx->ctr", "ctx->xer"]

def index(m): return int(m[2]) if m[2] else 32 + int(m[3]) if m[3] else CTR if m[1] == "ctr" else XER
def bits(mask):
    while mask:
        low = mask & -mask
        yield low.bit_length() - 1
        mask ^= low

class Unknown(Exception): pass

def function(lines):
    """lines: from the header to the closing brace. The new lines, or Unknown."""
    n = len(lines)
    text = [l.strip() for l in lines]
    use, define, kills = [0] * n, [0] * n, [True] * n
    kind = [""] * n                              # "", call, exit (always leaves), label, goto
    target, falls = [()] * n, [True] * n
    labels, resume = {}, set()
    for i in range(1, n - 1):
        t = text[i]
        if not t or t[0] == "#" or t.startswith("//"): continue
        m = LABEL.match(t)
        if m and m[1] != "default":
            kind[i] = "label"; labels[m[1]] = i
            if m[1].startswith("aot_resume_"): resume.add(i)
            continue
        if t.startswith("uint64_t _cs_"): kind[i] = "saved"; continue           # the caller's values, straight from the context
        if t.startswith("for (;;) { try {"): kind[i] = "switch"; continue
        if t.startswith("} catch (const ppu_aot_transfer& transfer) {"): kind[i] = "catch"; falls[i - 1] = falls[i - 1]; continue
        rest = TOKEN.sub("R", t)
        whole = re.search(r"\bctx\b(?!->)", rest)
        if whole:
            if t.startswith(("PPU_SCHEDULE(ctx)", "ppu_aot_frame _aot(ctx,")): pass
            elif CALL.match(t): kind[i] = "call"
            elif CALL_RETURN.match(t): kind[i] = "callexit"; falls[i] = False
            elif t.startswith("switch ((uint32_t)ctx->ctr) { case ") and SWITCH_END.search(t): kind[i] = "computed"; falls[i] = False
            else: raise Unknown(t)
        plain = 0
        for m in TOKEN.finditer(t):
            b = 1 << index(m)
            before, after = t[:m.start()], t[m.end():]
            if before.endswith("memcpy(&") and re.match(r", &\w+, 8\);", after): define[i] |= b
            elif before.endswith("&"): use[i] |= b; define[i] |= b
            elif re.match(r" = (?!=)", after): define[i] |= b
            elif re.match(r" (?:[-+|&^]|<<|>>)= |\+\+|--", after) or before.endswith(("--", "++")): use[i] |= b; define[i] |= b
            else: use[i] |= b
        if t.startswith(("if ", "if(")) : kills[i] = False
        where = tuple(GOTO.findall(t))
        c = CASE.match(t)
        if where:
            target[i] = where
            if t.startswith("goto "): falls[i] = False
        if t.startswith("switch ((uint32_t)ctx->ctr) { case "): kills[i] = False
        if kind[i] == "computed": continue
        if t.startswith("return;"): falls[i] = False; kind[i] = kind[i] or "exit"
        elif re.search(r"\breturn;", t):
            kind[i] = kind[i] or "exit"
            if t.startswith("{ ppu_fx_tail(") and t.endswith("return; }"): falls[i] = False
        elif "ppu_fx_tail(" in t: raise Unknown(t)
        if re.match(r"(?:while|do|for)\b", t) and "goto" not in t and "ctx" in t and not t.endswith("}"): raise Unknown(t)
        if t == "{" or (t.endswith("{") and not t.startswith(("switch", "for (;;)", "}"))): 
            if TOKEN.search(t): raise Unknown(t)
    for ts in target:
        for l in ts:
            if l not in labels: raise Unknown("label " + l)

    after = [[] for _ in range(n)]
    for i in range(1, n - 1):
        if falls[i] and kind[i] != "catch": after[i].append(i + 1)
        after[i] += [labels[l] for l in target[i]]
    catches = [i for i in range(n) if kind[i] == "catch"]
    # What a catch runs works on the context; it ends in the loop's next turn, at the switch.
    for c in catches:
        for i in range(c, n - 1):
            if TOKEN.search(text[i]): raise Unknown("register in catch")
    before = [[] for _ in range(n)]
    for i in range(1, n - 1):
        for j in after[i]: before[j].append(i)

    # Labels where a resumed function comes in: nothing there is in a local yet.
    entry = set(resume)
    for i in resume:
        for j in before[i]:
            if kind[j] not in ("call", "switch") and not CASE.match(text[j]): raise Unknown("way into a resume label")
    leaves = lambda i: kind[i] in ("exit", "callexit", "computed")
    dirty_in, dirty_out = [0] * n, [0] * n
    work, queued = list(range(1, n - 1)), [True] * n
    work.reverse()
    while work:
        i = work.pop(); queued[i] = False
        d = 0
        for j in before[i]: d |= dirty_out[j]
        dirty_in[i] = d
        out = 0 if kind[i] == "call" else d | define[i]
        if out != dirty_out[i]:
            dirty_out[i] = out
            for j in after[i]:
                if not queued[j]: queued[j] = True; work.append(j)

    # A call's reload is placed behind the resume label that follows it, if there is one.
    reload_at = {}
    for i in range(1, n - 1):
        if kind[i] == "call":
            j = i + 1
            reload_at[i] = j if j in resume else i
    points = set(reload_at.values()) | entry
    live_in, live_out = [0] * n, [0] * n
    work, queued = list(range(1, n - 1)), [True] * n
    while work:
        i = work.pop(); queued[i] = False
        o = 0
        for j in after[i]: o |= live_in[j]
        live_out[i] = o
        if i in points and kind[i] == "label": v = 0                       # everything needed is loaded here
        elif kind[i] == "call": v = dirty_in[i]                            # and here, after the call
        else:
            v = (o & ~define[i] if kills[i] else o) | use[i]
            if leaves(i): v |= (dirty_in[i] | define[i]) & ~(define[i] if kills[i] and kind[i] == "callexit" else 0)
            if leaves(i) and kills[i] is False: v |= dirty_in[i]
        if v != live_in[i]:
            live_in[i] = v
            for j in before[i]:
                if not queued[j]: queued[j] = True; work.append(j)

    store = lambda mask: "".join(f"{FIELDS[r]} = {NAMES[r]}; " for r in bits(mask))
    load = lambda mask: "".join(f"{NAMES[r]} = {FIELDS[r]}; " for r in bits(mask))
    local = lambda s: TOKEN.sub(lambda m: NAMES[index(m)], s)
    used = 0
    out = [lines[0]]
    # The first loads. In a function that can be resumed they come behind the switch: before it,
    # the values would seem to be needed again after every exception, and each call -- a guest
    # load is one -- first copied all of them to where the handler would look.
    begin = next((i for i in range(1, n - 1) if kind[i] == "switch"), 0)
    if begin: begin = text.index("#endif", begin)
    else: begin = next((i - 1 for i in range(1, n) if i == n - 1 or not text[i].startswith(("uint8_t *_g", "uint32_t _cr", "PPU_SCHEDULE", "PPU_MM_SNAP", "uint64_t _cs_", "#")) and text[i]), 0)
    for i in range(1, begin + 1):
        if use[i] | define[i]: raise Unknown("register before the start")
    body = []
    for i in range(1, n - 1):
        l = lines[i]
        used |= use[i] | define[i]
        if i == 1: body.append(None)              # declarations and the first loads
        if kind[i] == "call":
            used |= dirty_in[i]
            if dirty_in[i]: body.append("        " + store(dirty_in[i]))
            body.append(l)
            if reload_at[i] == i and live_out[i]: used |= live_out[i]; body.append("        " + load(live_out[i]))
        elif kind[i] == "label":
            body.append(l)
            if i in points and live_out[i]: used |= live_out[i]; body.append("        " + load(live_out[i]))
        elif kind[i] == "callexit":
            if dirty_in[i]: body.append("        " + store(dirty_in[i]))
            body.append(l)
        elif kind[i] == "computed":           # a jump within the function, or out of it through ctr
            body.append(local(l).replace(" default: ", " default: " + store(dirty_in[i])))
        elif kind[i] == "exit":
            d = dirty_in[i] | define[i]
            s = store(d)
            new = local(l)
            if d:
                if re.match(r"\s*return;", new): new = "        " + s + new.strip()
                else: new = re.sub(r"\breturn;", lambda m: "{ " + s + "return; }", new)
            body.append(new)
        elif kind[i] == "saved": body.append(l)
        else: body.append(local(l))
        if i == begin and live_out[i]: used |= live_out[i]; body.append("        " + load(live_out[i]))
    # Falling off the end is a return.
    tail = dirty_out[n - 2] if falls[n - 2] else 0
    if tail: body.append("        " + store(tail))
    if begin == 0 and live_in[1]: used |= live_in[1]
    names = [NAMES[r] for r in bits(used)]
    ints, floats = [x for x in names if x[1] != "f"], [x for x in names if x[1] == "f"]
    head = ""
    wide = [x for x in ints if x != "_xer"]
    if wide: head += "    uint64_t " + ", ".join(wide) + ";\n"
    if "_xer" in ints: head += "    decltype(ctx->xer) _xer;\n"
    if floats: head += "    double " + ", ".join(floats) + ";\n"
    if begin == 0 and live_in[1]: head += "    " + load(live_in[1]) + "\n"
    body[0] = head.rstrip("\n")
    return out + [b for b in body if b != ""] + [lines[n - 1]]

def convert(path):
    lines = Path(path).read_text().split("\n")
    out, i, done, left = [], 0, 0, {}
    while i < len(lines):
        if not START.match(lines[i]): out.append(lines[i]); i += 1; continue
        end = lines.index("}", i)
        part = lines[i:end + 1]
        try: part = function(part); done += 1
        except Unknown as e:
            k = re.sub(r"0x\w+|\d+", "#", str(e))[:90]; left[k] = left.get(k, 0) + 1
        out += part
        i = end + 1
    Path(path).write_text("\n".join(out))
    return done, left

def convert_all(files):
    with multiprocessing.Pool() as pool: results = pool.map(convert, [str(f) for f in files])
    left = {}
    for _, l in results:
        for k, v in l.items(): left[k] = left.get(k, 0) + v
    return sum(d for d, _ in results), left

if __name__ == "__main__": print(*convert_all(sys.argv[1:]))
