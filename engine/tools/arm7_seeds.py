#!/usr/bin/env python3
"""arm7_seeds.py ROM: candidate ARM7 function starts for config/<code>/arm7.txt (stdout).
arm7_seeds.py --hooks ROM: the ARM7 OS functions the runtime replaces, as lines for config/<code>/hooks.txt.

The ARM7's code has no symbol list, so seeds come from two kinds of evidence, both checked against the code:
  - words in the ARM7 modules that point into ARM7 code (function pointers, interrupt handlers, thread entries, the
    startup code's jump to main), to a prologue or to what looks like a leaf function: bit 0 gives Thumb (a seed that
    is not a function start costs nothing: the code before it goes on into it as a tail call);
  - ARM prologues: STMDB sp!, {..., lr} at a 4-byte boundary, where the word before is a return, a branch or a literal
    pool (so a prologue inside another function's body is not taken).
The recompiler's call-graph discovery finds the rest; anything still missed runs on the interpreter at first and shows
up in its coverage log.
"""
import hashlib
import struct
import sys

MODULES = []  # (name, base, data), filled by load()
SHA1 = ''


def rd32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def rd16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def find_params(a7, ram):
    """The startup code's module params: before the "nitrocode" pair, or (NitroSDK's ARM7) by what they describe."""
    for o in range(0x1C, min(len(a7), 0x4000) - 4, 4):
        if rd32(a7, o) == 0xDEC00621 and rd32(a7, o + 4) == 0x2106C0DE:
            return o - 0x1C
    end = ram + len(a7)
    for o in range(4, min(len(a7), 0x1000) - 0x14, 4):
        lst, lst_end, start, bss, bss_end = struct.unpack_from('<5I', a7, o)
        if not (ram <= start < lst < lst_end <= end) or (lst_end - lst) % 12 or bss > bss_end or (start | lst) & 3:
            continue
        rows = [struct.unpack_from('<II', a7, e - ram) for e in range(lst, lst_end, 12)]
        if all(0x02000000 <= run < 0x04000000 for run, _ in rows) and start + sum(n for _, n in rows) == lst:
            return o
    raise SystemExit('ARM7 module params not found')


def load(rom):
    unit_code = rom[0x12]
    twl = (unit_code & 0x02) != 0
    off, entry, ram, size = struct.unpack_from('<IIII', rom, 0x30)
    a7 = rom[off:off + size]
    global SHA1
    SHA1 = hashlib.sha1(a7).hexdigest()
    p = find_params(a7, ram)
    al, ale, ast = rd32(a7, p), rd32(a7, p + 4), rd32(a7, p + 8)
    MODULES.append(('arm7s', ram, a7[:ast - ram]))
    data = ast
    entry_size = 16 if twl else 12
    idx = 0
    for e in range(al, ale, entry_size):
        run, sz = rd32(a7, e - ram), rd32(a7, e - ram + 4)
        name = 'arm7' if idx == 0 else ('arm7_%d' % idx)
        MODULES.append((name, run, a7[data - ram:data - ram + sz]))
        data += sz
        idx += 1
    return entry


def module_of(addr):
    for name, base, data in MODULES:
        if base <= addr < base + len(data):
            return name, base, data
    return None


def arm_prologue(w):
    return (w & 0xFFFFC000) == 0xE92D4000  # stmdb sp!, {.., lr}


def thumb_prologue(h):
    return (h & 0xFF00) == 0xB500  # push {.., lr}


def arm_leaf(data, o):
    """A pointer's target without a prologue: unconditional instructions right after another function's end or pool."""
    return o >= 4 and plausible_end(rd32(data, o - 4)) and all(rd32(data, p) >> 28 == 0xE for p in (o, min(o + 4, len(data) - 4)))


def thumb_swi(data, o):
    """The SDK's BIOS calls in Thumb: a few low-register moves and literals, a SWI, then BX LR within six instructions."""
    swi = False
    for h in (rd16(data, p) for p in range(o, min(o + 12, len(data) - 1), 2)):
        if h == 0x4770:
            return swi
        if (h & 0xFF00) == 0xDF00:
            swi = True
        elif (h >> 11) not in (0x03, 0x04, 0x09) and (h & 0xFF00) != 0x4600:  # adds/movs, ldr rX, [pc], mov
            return False
    return False


def plausible_end(w):
    return (
        (w & 0x0FFFFFFF) == 0x012FFF1E
        or (w & 0x0E000000) == 0x0A000000
        or (w & 0xFFFF0000) == 0xE8BD0000
        or w == 0
        or 0x01000000 <= w < 0x05000000  # an address in a literal pool
    )


def find_words(words):
    """Every (module, address) where these ARM instructions stand."""
    pat = struct.pack('<%dI' % len(words), *words)
    out = []
    for name, base, data in MODULES:
        o = data.find(pat)
        while o >= 0:
            if not o & 3:
                out.append((name, base + o))
            o = data.find(pat, o + 1)
    return out


# NitroSDK's hand-written ARM7 thread code, by its first instructions.
HOOKS = [
    ('ntr_arm7_save_context', 'OS_SaveContext', [0xE2801000, 0xE10F2000, 0xE4812004, 0xE3A000D3]),
    ('ntr_arm7_load_context', 'OS_LoadContext', [0xE10F1000, 0xE3C1101F, 0xE38110D3, 0xE121F001, 0xE4901004]),
    ('ntr_arm7_init_context', 'OS_InitContext', [0xE2811004, 0xE5801040, 0xE5802044, 0xE2422040]),
    ('ntr_arm7_irq_handler', 'OS_IrqHandler', [0xE92D4000, 0xE3A0C301, 0xE28CCE21, 0xE51C1008]),
]


def find_nested_switch():
    """The wrapper for interrupts that nest leaves through the thread switch: `add lr, pc, #0`, `bx r0`, `ldm sp!, {pc}`,
    each perhaps under a condition or with branches between."""
    out = []
    for name, base, data in MODULES:
        for o in range(16, len(data) - 7, 4):
            if rd32(data, o) & 0x0FFFFFFF == 0x012FFF10 and rd32(data, o + 4) == 0xE8BD8000:
                if any(rd32(data, o - b) & 0x0FFFFFFF == 0x028FE000 for b in (4, 8, 12)):
                    out.append((name, base + o, rd32(data, o)))
    return out


def print_hooks():
    for func, sdk, words in HOOKS:
        at = find_words(words)
        if len(at) != 1:
            raise SystemExit('%s: found %d times, not once' % (sdk, len(at)))
        print('%s %08x replace %-24s # ARM7 %s' % (at[0][0], at[0][1], func, sdk))
    for name, addr, word in find_nested_switch():
        print('%s %08x at ntr_arm7_nested_switch =%08x # nested interrupts: on to the thread switch' % (name, addr, word))
    return 0


def main():
    if len(sys.argv) < 2:
        sys.stderr.write('usage: arm7_seeds.py [--hooks] <rom.nds>\n')
        return 2
    with open(sys.argv[-1], 'rb') as f:
        entry = load(f.read())
    if '--hooks' in sys.argv[1:-1]:
        return print_hooks()
    seeds = {}  # (module, addr) -> thumb
    seeds[('arm7s', entry)] = False
    for name, base, data in MODULES:
        for o in range(0, len(data) - 3, 4):
            v = rd32(data, o)
            m = module_of(v & ~1)
            if not m:
                continue
            tname, tbase, tdata = m
            t = (v & ~1) - tbase
            if v & 1:
                if t + 2 <= len(tdata) and (thumb_prologue(rd16(tdata, t)) or thumb_swi(tdata, t)):
                    seeds[(tname, v & ~1)] = True
            elif not (v & 3):
                if t + 4 <= len(tdata) and (arm_prologue(rd32(tdata, t)) or arm_leaf(tdata, t)):
                    seeds[(tname, v)] = False
        for o in range(4, len(data) - 3, 4):
            if arm_prologue(rd32(data, o)) and plausible_end(rd32(data, o - 4)):
                seeds.setdefault((name, base + o), False)
    for func, _, words in HOOKS:
        for name, addr in find_words(words):
            seeds[(name, addr)] = False
            if func == 'ntr_arm7_irq_handler':  # ends `bx r0`, the IRQ table, the thread switch it returns to
                _, base, data = module_of(addr)
                o = data.index(struct.pack('<I', 0xE12FFF10), addr - base)
                seeds[(name, rd32(data, o + 8))] = False
    sys.stdout.reconfigure(newline='\n')
    print('# Generated by engine/tools/arm7_seeds.py from the ROM (code pointers and ARM prologues); facts only.')
    print('# Modules: arm7s (startup), arm7 (main autoload), arm7_1 (the wireless code, in main RAM).')
    print("# The ARM7 program they are for (SHA-1): with another one, such as a patched ROM's, melonDS runs the ARM7.")
    print('!sha1 ' + SHA1)
    for name, base, data in MODULES:
        rows = sorted(a for (n, a) in seeds if n == name)
        if not rows:
            continue
        print('[%s]' % name)
        for a in rows:
            print('%08x 0 %s' % (a, 't' if seeds[(name, a)] else 'a'))
    sys.stderr.write('modules: %s\n' % ', '.join('%s %08x+%x' % (n, b, len(d)) for n, b, d in MODULES))
    sys.stderr.write('seeds: %d (%d thumb)\n' % (len(seeds), sum(seeds.values())))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
