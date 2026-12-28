#!/usr/bin/env python3
"""Makes prints.h: how find.h recognises each piece of the PS5's code that 1440p needs, on any firmware that has it.
  python3 src/1440p/prints.py <4.51 kernel dump> <4.51 SceSysAvControl code dump, from 0x400000> [<output file>]
A print is a hash of a stretch of code with the addresses in it left out ("holes"), plus 8 bytes to look for. The holes
then say where the other pieces are. No Sony code is in prints.h. Needs python3-capstone; the build doesn't need this."""
import os
import struct
import sys
import capstone
from capstone import x86

KERNEL = [  # name, from, to, extra holes {instruction: disp|imm}, gives {symbol: (instruction, at|disp|to)}
    ('menu script', 0x7ff7e0, 0x7ff82f, {}, {'AT_MENU': (0x7ff810, 'at'), 'DECRYPT': (0x7ff810, 'to')}),
    ('display timing', 0x2a866f, 0x2a86b6, {}, {'AT_TIM': (0x2a86a8, 'at'), 'VALID': (0x2a86a8, 'to'), 'COPYIN': (0x2a867e, 'to')}),
    ('link timing 1', 0x6a0611, 0x6a0645, {}, {'AT_TIM1': (0x6a0637, 'at'), 'VALID': (0x6a0637, 'to'), 'COPYIN': (0x6a0620, 'to')}),
    ('link timing 2', 0x6a07cb, 0x6a0859, {}, {
        'AT_TIM2': (0x6a07f1, 'at'), 'VALID': (0x6a07f1, 'to'), 'COPYIN': (0x6a07da, 'to'), 'AT_FMT': (0x6a0854, 'at'),
        'DPCHK': (0x6a0854, 'to'), 'BUF_TIM': (0x6a07ea, 'disp'), 'BUF_FMT': (0x6a084d, 'disp')}),
    ('link format', 0xb95de0, 0xb95e09, {}, {'DPCHK': (0xb95de0, 'at')}),
    ('link clock', 0x648a80, 0x648ac0, {}, {'AT_LINK': (0x648aa1, 'at'), 'PCLKCHK': (0x648aa1, 'to')}),
    ('link width', 0x648b4e, 0x648b5a, {}, {}),
    ('mode request', 0x2ab1b1, 0x2ab1f1, {}, {'AT_REQ': (0x2ab1ec, 'at'), 'REQCOPY': (0x2ab1ec, 'to')}),
    ('mode table', 0x2ab540, 0x2ab586, {}, {'REQCOPY': (0x2ab540, 'at'), 'TIMING': (0x2ab56b, 'to')}),
    ('picture start', 0x667706, 0x667737, {}, {'START': (0x667724, 'to')}),
    ('pixel clock', 0x611b88, 0x611bee, {}, {'AT_PCLK': (0x611b8b, 'at'), 'PCLKCHK': (0x611b8b, 'to')}),
    ('chip setup', 0x4a90cd, 0x4a9119, {}, {'AT_ICC': (0x4a9112, 'at'), 'SEND': (0x4a9112, 'to')}),
    ('chip colour', 0x4a7a05, 0x4a7a35, {}, {'COLOUR': (0x4a7a0e, 'to'), 'DEPTH': (0x4a7a1c, 'to'), 'HIGHRATE': (0x4a7a29, 'to')}),
    ('copy out', 0x26f670, 0x26f720, {}, {'COPYOUT': (0x26f670, 'at')}),
    ('copy in', 0x26f720, 0x26f7f0, {}, {'COPYIN': (0x26f720, 'at')})]
FIELDS = {0x419d03: 'disp', 0x419d0c: 'disp', 0x419d13: 'disp', 0x419d19: 'disp', 0x41a07b: 'disp', 0x40e0b5: 'disp'}
SERVICE = [
    ('resolution', 0x419cff, 0x419d56, FIELDS, {'E_BASE': (0x419d2e, 'at'), 'BASE_END': (0x419d40, 'at'), 'RES': (0x419d13, 'disp')}),
    ('HDR settings', 0x41a065, 0x41a149, FIELDS, {
        'E_KEEP': (0x41a077, 'at'), 'KEEP_END': (0x41a082, 'at'), 'RES': (0x41a07b, 'disp'), 'E_HDR': (0x41a140, 'at'),
        'HDR_OTHER': (0x41a149, 'at'), 'HDR_RGB': (0x41a143, 'to'), 'HDR_422': (0x41a110, 'to')}),
    ('HDR format', 0x41a33d, 0x41a391, {}, {'HDR_422': (0x41a33d, 'at'), 'HDR_SET': (0x41a36e, 'at')}),
    ('ready signal', 0x405a11, 0x405a61, {}, {'E_SIG': (0x405a1b, 'at'), 'SIG_END': (0x405a24, 'at')}),
    ('full change', 0x40e0b0, 0x40e0dd, FIELDS, {'E_FULL': (0x40e0cb, 'at'), 'FULL_END': (0x40e0d1, 'at')}),
    ('kernel call', 0x43e794, 0x43e7b8, {}, {'GETFD': (0x43e797, 'to'), 'IOCTL': (0x43e7b3, 'to')})]


def fnv(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = (h ^ x) * 0x100000001b3 & 0xffffffffffffffff
    return h


def one(code, base, name, start, end, extra, gives):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    ins = {i.address: i for i in md.disasm(code[start - base:end - base], start)}
    assert max(i.address + i.size for i in ins.values()) == end, name
    holes = {}
    for a, i in ins.items():
        if i.disp_offset and i.disp_size == 4 and any(
                o.type == x86.X86_OP_MEM and o.mem.base in (x86.X86_REG_RIP, x86.X86_REG_RBP) for o in i.operands):
            holes[a] = i.disp_offset
        elif i.group(x86.X86_GRP_BRANCH_RELATIVE) and i.imm_size == 4:
            holes[a] = i.imm_offset
        if extra.get(a) == 'disp':
            assert i.disp_size == 4, hex(a)
            holes[a] = i.disp_offset
    off = sorted(a + o - start for a, o in holes.items())
    b = bytearray(code[start - base:end - base])
    for o in off:
        b[o:o + 4] = bytes(4)
    get = []
    for sym, (a, kind) in gives.items():
        if kind == 'at':
            get.append(('G_AT', sym, a - start))
        else:
            assert kind == 'disp' or ins[a].size == holes[a] + 4, hex(a)  # the address ends the instruction
            get.append(('G_TO' if kind == 'to' else 'G_NUM', sym, a + holes[a] - start))
    best = None  # the rarest 8 bytes without a hole
    for o in range(len(b) - 7):
        if not any(o - 4 < h < o + 8 for h in off):
            n = code.count(bytes(b[o:o + 8]))
            if best is None or n < best[0]:
                best = (n, o)
    n, o = best
    print('%-15s %3d bytes, %2d holes, looks at %d places' % (name, len(b), len(off), n))
    return '    {"%s", %d, %d, %#xull, %#xull, %d, {%s},\n     %d, {%s}},\n' % (
        name, len(b), o, struct.unpack_from('<Q', b, o)[0], fnv(b), len(off), ', '.join(map(str, off)) or '0', len(get),
        ', '.join('{%s, S_%s, %d}' % g for g in get) or '{0, 0, 0}')


def main():
    with open(sys.argv[1], 'rb') as f:
        kernel = f.read(0xc00000)
    with open(sys.argv[2], 'rb') as f:
        service = f.read()
    out = '/* made by prints.py: how find.h knows each piece of code. Hashes, not code */\n'
    for name, code, base, prints in (('KPRINTS', kernel, 0, KERNEL), ('SPRINTS', service, 0x400000, SERVICE)):
        out += 'static const struct print %s[%d] = {\n%s};\n' % (name, len(prints), ''.join(one(code, base, *p) for p in prints))
    with open(sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'prints.h'), 'w') as f:
        f.write(out)


main()
