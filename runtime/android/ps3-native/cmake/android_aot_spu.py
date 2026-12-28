#!/usr/bin/env python3
"""Write copies of lifted SPU files that run whole routines at a time.

spu_lifter.py makes one C function of every basic block. Each one checks the
bytes it was lifted from, tests for interrupts and keeps all registers in
memory, which costs several times the work of its few instructions.

Here every routine (a call target, or a block nothing branches to directly)
also gets a region: one C function with all blocks reachable from it by direct
branches, joined by gotos, with the guest registers in C variables. Registers
go back to the context before anything that can look at it: a call, a channel
operation, a halt, or leaving the region. The rules of the blocks still hold:

  * the bytes of every block are compared before the region runs, and again
    when resident code changes (spu_region_verify);
  * with interrupts enabled, a diagnostic armed or bytes that differ, the
    original blocks run instead. They stay in the file, and a region hands
    over to them in the middle when a call or channel operation changed that;
  * a store below the end of the code goes through the same check, with the
    storing block as the active one.

The AOT directory is only read, so its recorded hashes stay valid. Prints the
file to compile.
"""
import argparse
import re
import sys
from pathlib import Path

MAX_BLOCKS = 220
HEAD = re.compile(r"^void (\w+_)?(spu_func_[0-9A-F]{8})\(spu_context\* ctx\) \{$")
EXPECTED = re.compile(r"^    static const uint8_t expected\[\] = (\{.*\});$")
SEGMENT = re.compile(r"^    static const spu_overlay_code_segment code = \{(\d+), (\d+), expected\};$")
REG = re.compile(r"ctx->gpr\[(\d+)\]")
ASSIGN = re.compile(r"^ctx->gpr\[(\d+)\] = (.*);$")
STORE = re.compile(r"^spu_ls_write128\(ctx, (.*), ctx->gpr\[(\d+)\]\);$")
DIRECT = re.compile(r"^\{ SPU_DIRECT\(ctx, (0x[0-9A-Fa-f]+), \w*?(spu_func_[0-9A-F]{8})\); \}$")
IF = re.compile(r"^if \((.*?)\) (\{ (?:SPU_DIRECT|SPU_RET|extern void spu_halt|ctx->pc = ).*\}|goto loc_[0-9A-F]+;)$")
CALL = re.compile(r"^ctx->gpr\[(\d+)\] = spu_link\((0x[0-9A-Fa-f]+)\); \{ SPU_CODE_SAVE\(ctx\); .*?ctx->host_depth\+\+; "
                  r"\w*?(spu_func_[0-9A-F]{8})\(ctx\); spu_drain_call\(ctx, (0x[0-9A-Fa-f]+)\); .*SPU_CODE_RESTORE\(ctx\); \}$")
LEAVES = re.compile(r"^(?:SPU_RET\(ctx\);|SPU_RET_REG\(ctx, \d+\);|ctx->pc = ctx->gpr\[\d+\]\._u32\[0\]; "
                    r"g_spu_trampoline_fn = spu_indirect_branch; return;)$")
LABEL = re.compile(r"^(loc_[0-9A-F]+):;?$")
GOTO = re.compile(r"^goto (loc_[0-9A-F]+);$")


def regs(text):
    return {int(x) for x in REG.findall(text)}


def plain(expr):
    """Only registers and local store reads: safe on local copies."""
    rest = REG.sub("", expr).replace("spu_ls_read128(ctx,", "")
    return "ctx" not in rest and "return" not in rest and "=" not in rest


class Op:
    """One statement. kind: calc, store, if, jump, call, leave, opaque, label, goto."""
    def __init__(self, kind, text="", reads=(), write=None, target=None, body=None, cond=None):
        self.kind, self.text, self.write, self.target, self.body, self.cond = kind, text, write, target, body, cond
        self.reads = set(reads)


def statement(line):
    if m := LABEL.match(line):
        return Op("label", target=m[1])
    if m := GOTO.match(line):
        return Op("goto", target=m[1])
    if m := DIRECT.match(line):
        return Op("jump", line, target=m[2])
    if LEAVES.match(line):
        return Op("leave", line)
    if m := CALL.match(line):
        if m[2] != m[4]:
            raise ValueError(f"call returns elsewhere: {line}")
        return Op("call", line, write=int(m[1]), target=m[3], body=m[2])
    if m := STORE.match(line):
        if plain(m[1]):
            return Op("store", line, reads=regs(line))
    if (m := ASSIGN.match(line)) and plain(m[2]):
        return Op("calc", line, reads=regs(m[2]), write=int(m[1]))
    if (m := IF.match(line)) and plain(m[1].replace("==", "").replace("!=", "")):
        body = m[2]
        if g := GOTO.match(body):
            return Op("if", cond=m[1], reads=regs(m[1]), body=Op("goto", target=g[1]))
        if d := DIRECT.match(body):
            return Op("if", cond=m[1], reads=regs(m[1]), body=Op("jump", body, target=d[2]))
        if body.endswith("return; }") or "SPU_RET" in body:
            return Op("if", cond=m[1], reads=regs(m[1]), body=Op("leave", body))
    return Op("opaque", line)


class Block:
    def __init__(self, name, address, size, expected, lines):
        self.name, self.address, self.size, self.expected, self.lines = name, address, size, expected, lines
        self.ops = [statement(x) for x in lines if not re.match(r"^/\*.*\*/;?$", x)]
        self.next = [o.target for o in self.flat() if o.kind == "jump"]
        last = self.ops[-1].kind if self.ops else ""
        calls = [i for i, o in enumerate(self.ops) if o.kind == "call"]
        # A region can be left only between blocks, so a call has to end one.
        self.usable = last in ("jump", "leave", "goto") and all(
            i + 2 == len(self.ops) and self.ops[i + 1].kind == "jump" for i in calls)

    def flat(self):
        for o in self.ops:
            yield o
            if o.kind == "if":
                yield o.body


def parse(text):
    lines, blocks, out, prefix = text.split("\n"), {}, [], None
    i = 0
    while i < len(lines):
        m = HEAD.match(lines[i])
        if not m:
            out.append(lines[i]); i += 1
            continue
        end = i + 1
        while lines[end] != "}":
            end += 1
        body = lines[i + 1:end]
        if not any("spu_code_enter" in x for x in body):     # a halt, with no bytes to compare
            out += lines[i:end + 1]
            i = end + 1
            continue
        if prefix not in (None, m[1] or ""):
            raise ValueError("two programs in one file")
        prefix = m[1] or ""
        seg = SEGMENT.match(body[2]) if len(body) > 5 else None
        if not seg or not EXPECTED.match(body[1]) or body[3].strip() != "spu_code_enter(ctx, &code, 0);" or body[4].strip() != "#endif":
            raise ValueError(f"unexpected prologue of {m[2]}")
        b = Block(m[2], int(seg[1]), int(seg[2]), EXPECTED.match(body[1])[1], [x.strip() for x in body[5:] if x.strip()])
        if int(m[2][-8:], 16) != b.address:
            raise ValueError(f"{m[2]} is not at its address")
        blocks[m[2]] = b
        out.append(b)
        i = end + 1
    return prefix, blocks, out


class Region:
    def __init__(self, root, blocks, roots):
        self.root, self.blocks = root, blocks
        names, todo = [], [root]
        while todo and len(names) < MAX_BLOCKS:
            n = todo.pop(0)
            if n in names or n not in blocks or not blocks[n].usable or (n != root and n in roots):
                continue
            names.append(n)
            todo += blocks[n].next
        self.names = sorted(names)
        self.inside = set(names)
        self.solve()

    def steps(self, name):
        """The block as basic steps, for the two register analyses."""
        return self.blocks[name].ops

    def solve(self):
        # Labels inside a block make small loops, so the analyses run on statements.
        nodes, index, labels = [], {}, {}
        for n in self.names:
            index[n] = len(nodes)
            for o in self.blocks[n].ops:
                if o.kind == "label":
                    labels[(n, o.target)] = len(nodes)
                nodes.append((n, o))
        succ = []
        for k, (n, o) in enumerate(nodes):
            def to(t):
                if t.kind == "goto":
                    return [labels[(n, t.target)]]
                return [index[t.target]] if t.kind == "jump" and t.target in self.inside else []
            if o.kind in ("jump", "goto", "leave"):
                succ.append(to(o))
            else:
                succ.append([k + 1] + (to(o.body) if o.kind == "if" else []))
        self.nodes, self.index = nodes, index
        pred = [[] for _ in nodes]
        for k, s in enumerate(succ):
            for t in s:
                pred[t].append(k)
        # Registers whose variable may be newer than the context.
        dirty = [set() for _ in nodes]
        work = list(range(len(nodes)))
        while work:
            k = work.pop()
            o, d = nodes[k][1], set(dirty[k])
            if o.kind in ("call", "opaque"):
                d = set()
            elif o.write is not None:
                d.add(o.write)
            for t in succ[k]:
                if not d <= dirty[t]:
                    dirty[t] |= d
                    work.append(t)
        # Registers whose variable is needed. Writing one back needs it.
        live = [set() for _ in nodes]
        work = list(range(len(nodes)))
        while work:
            k = work.pop()
            o = nodes[k][1]
            after = set().union(*(live[t] for t in succ[k])) if succ[k] else set()
            if o.kind in ("call", "opaque"):
                before = set(dirty[k])
            else:
                before = (after - {o.write}) | o.reads
                if o.kind == "leave" or (o.kind == "jump" and o.target not in self.inside) or (
                        o.kind == "if" and (o.body.kind == "leave" or (o.body.kind == "jump" and o.body.target not in self.inside))):
                    before |= dirty[k]
                if o.kind == "jump" and self.touched(nodes[k][0]):     # may hand over to the blocks
                    before |= dirty[k]
                if o.kind == "if" and o.body.kind == "jump" and self.touched(nodes[k][0]):
                    before |= dirty[k]
            if not before <= live[k]:
                live[k] |= before
                work += pred[k]
        self.dirty, self.live, self.succ = dirty, live, succ

    def touched(self, name):
        return any(o.kind in ("call", "opaque") for o in self.blocks[name].ops)

    def emit(self, prefix, number):
        out = []
        w = out.append
        local = lambda s: REG.sub(r"r\1", s)
        flush = lambda k: "".join(f"ctx->gpr[{r}] = r{r}; " for r in sorted(self.dirty[k]))
        used = sorted(set().union(*self.live) | {o.write for _, o in self.nodes if o.write is not None})
        w(f"static const spu_overlay_code_segment* const region_{number}[] = {{ "
          + ", ".join(f"&seg_{n[-8:]}" for n in self.names) + " };")
        w(f"void {prefix}{self.root}(spu_context* ctx)\n{{")
        w(f"    SPU_REGION_ENTER({number}, {len(self.names)}, 0x{self.blocks[self.root].address:X}, {prefix}{self.root}_block);")
        if used:
            w("    u128 " + ", ".join(f"r{r}" for r in used) + ";")
        w("    " + " ".join(f"r{r} = ctx->gpr[{r}];" for r in sorted(self.live[self.index[self.root]])))
        w(f"    goto B_{self.root[-8:]};")

        def jump(k, name, o, tab):
            if o.target not in self.inside:
                w(f"{tab}{{ {flush(k)}{o.text} }}")
                return
            back = "SPU_REGION_BARRIER(); " if o.target <= name else ""
            if o.target == self.root:
                back += f"ctx->pc = 0x{self.blocks[self.root].address:X}; "
            if self.touched(name):
                w(f"{tab}if (SPU_REGION_STALE()) {{ {flush(k)}{o.text} }}")
            w(f"{tab}{back}goto B_{o.target[-8:]};")

        for n in self.names:
            b = self.blocks[n]
            # A call leaves pc alone, so the first block sees its caller's.
            pc = "ctx->pc" if n == self.root else f"0x{b.address:X}"
            w(f"B_{n[-8:]}:;")
            for k in range(self.index[n], self.index[n] + len(b.ops)):
                o = self.nodes[k][1]
                if o.kind == "label":
                    w(f"  L{n[-8:]}_{o.target}:;")
                elif o.kind == "goto":
                    w(f"    SPU_REGION_BARRIER(); goto L{n[-8:]}_{o.target};")
                elif o.kind == "calc":
                    w("    " + local(o.text).replace("spu_ls_read128(ctx,", "spu_region_read128(ctx,"))
                elif o.kind == "store":
                    w("    " + local(o.text).replace("spu_ls_write128(ctx,", f"spu_region_write128(ctx, &seg_{n[-8:]},"))
                elif o.kind == "jump":
                    jump(k, n, o, "    ")
                elif o.kind == "leave":
                    w(f"    {{ {flush(k)}{o.text} }}")
                elif o.kind == "if":
                    t = o.body
                    if t.kind == "goto":
                        w(f"    if ({local(o.cond)}) {{ SPU_REGION_BARRIER(); goto L{n[-8:]}_{t.target}; }}")
                    elif t.kind == "jump":
                        w(f"    if ({local(o.cond)}) {{")
                        jump(k, n, t, "        ")
                        w("    }")
                    else:
                        w(f"    if ({local(o.cond)}) {{ ctx->pc = {pc}; {flush(k)}{t.text} }}")
                else:
                    after = sorted(self.live[self.succ[k][0]])
                    w(f"    {flush(k)}")
                    if o.kind == "call":
                        w(f"    SPU_REGION_CALL({o.write}, {o.body}, {pc}, &seg_{n[-8:]}, {prefix}{o.target});")
                    else:
                        w(f"    SPU_REGION_AT({pc}, &seg_{n[-8:]});")
                        w(f"    {o.text}")
                        w("    SPU_REGION_AFTER();")
                    w("    " + " ".join(f"r{r} = ctx->gpr[{r}];" for r in after))
        w("}")
        return "\n".join(out)


def transform(text):
    prefix, blocks, out = parse(text)
    called = {o.target for b in blocks.values() for o in b.flat() if o.kind == "call"}
    reached = {t for b in blocks.values() for t in b.next}
    roots = {n for n in blocks if blocks[n].usable and (n in called or n not in reached)}
    # The rest of a routine that is too long for one region starts another.
    regions = []
    todo, done, covered = sorted(roots), set(), set()
    while todo:
        root = todo.pop(0)
        if root in done:
            continue
        done.add(root)
        r = Region(root, blocks, roots)
        regions.append(r)
        covered |= r.inside
        if not todo:
            todo = sorted(n for n in blocks if blocks[n].usable and n not in covered)[:1]
            roots |= set(todo)
    number = {r.root: i for i, r in enumerate(regions)}
    result, segments_done = [], False
    for item in out:
        if not isinstance(item, Block):
            result.append(item)
            continue
        if not segments_done:
            segments_done = True
            result.append(f"#define SPU_REGION_COUNT {len(regions)}\n#include \"spu_region.h\"")
            for b in blocks.values():
                a = b.name[-8:]
                result.append(f"static const uint8_t bytes_{a}[] = {b.expected};\n"
                              f"static const spu_overlay_code_segment seg_{a} = {{{b.address}, {b.size}, bytes_{a}}};")
        name = prefix + item.name + ("_block" if item.name in number else "")
        result.append(f"{'static ' if item.name in number else ''}void {name}(spu_context* ctx) {{\n    spu_code_enter(ctx, &seg_{item.name[-8:]}, 0);")
        result += ["        " + x for x in item.lines]
        result.append("}")
        if item.name in number:
            result.append(regions[number[item.name]].emit(prefix, number[item.name]))
    return "\n".join(result), regions, blocks


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("source", type=Path)
    p.add_argument("--out", type=Path, required=True)
    a = p.parse_args()
    text, regions, blocks = transform(a.source.read_text())
    a.out.mkdir(parents=True, exist_ok=True)
    target = a.out / a.source.name
    if not target.exists() or target.read_text() != text:
        target.write_text(text)
    opaque = sum(o.kind == "opaque" for b in blocks.values() for o in b.ops)
    print(f"{len(blocks)} blocks, {sum(not b.usable for b in blocks.values())} only as blocks, {len(regions)} regions with "
          f"{sum(len(r.names) for r in regions)} blocks, largest {max(len(r.names) for r in regions)}, {opaque} opaque", file=sys.stderr)
    print(target)


if __name__ == "__main__":
    main()
