#!/usr/bin/env python3
"""Assembles kernel.s and service.s and writes data.h, which is in git: the build needs neither this nor binutils' as.
Run it after a change to them or to menu.js: python3 src/1440p/gen.py   (x86-64 Linux, tests/unit.sh compares)
  gen.py [<output file>]
There are no firmware addresses here: find.h finds them on the console with prints.h."""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
MENULEN = 709
# Sony's function for the Resolution list: its hash with its one-letter names as 0, and where those are
MENUHASH = 0x652b837458da95af
MENUNAMES = {'g': [9], 'u': [31, 172], 'd': [328, 387, 413, 563], 'i': [473, 529], 'o': [642]}
# calls in the kernel that go to a hook instead: name, the place, what it calls, hook. Put in from first to last
SITES = [
    ('menu script', 'AT_MENU', 'DECRYPT', 'h_menu'),
    ('display timing', 'AT_TIM', 'VALID', 'h_tim'),
    ('link timing 1', 'AT_TIM1', 'VALID', 'h_tim'),
    ('link timing 2', 'AT_TIM2', 'VALID', 'h_tim'),
    ('link clock', 'AT_LINK', 'PCLKCHK', 'h_link'),
    ('link format', 'AT_FMT', 'DPCHK', 'h_fmt'),
    ('mode request', 'AT_REQ', 'REQCOPY', 'h_req'),
    ('pixel clock', 'AT_PCLK', 'PCLKCHK', 'h_pclk'),
    ('chip setup', 'AT_ICC', 'SEND', 'h_icc')]
# the kernel's timing tables the switch changes: name, the place, size (their contents: TOFF and TON in kernel.s, in order)
TABS = [('timing 8', 'ENT8', 152), ('timing 46', 'ENT46', 152), ('start 8', 'START8', 4), ('start 46', 'START46', 4)]
# jumps in the service: name, the place, how many bytes the jump replaces, where to
EDITS = [
    ('resolution', 'E_BASE', 18, 'c_base'), ('HDR settings', 'E_KEEP', 11, 'c_keep'), ('HDR format', 'E_HDR', 9, 'c_hdr'),
    ('ready signal', 'E_SIG', 9, 'c_sig'), ('full change', 'E_FULL', 6, 'c_full')]
# everything found on the console: in the kernel (from the start of its code), then in the service (addresses, RES a number)
KSYMS = ('AT_MENU AT_TIM AT_TIM1 AT_TIM2 AT_LINK AT_FMT AT_REQ AT_PCLK AT_ICC DECRYPT VALID PCLKCHK DPCHK REQCOPY SEND COPYIN '
         'COPYOUT DEPTH COLOUR HIGHRATE TIMING START BUF_TIM BUF_FMT FMTTIM ENT8 ENT46 START8 START46').split()
SSYMS = ('E_BASE E_KEEP E_HDR E_SIG E_FULL BASE_END KEEP_END HDR_OTHER HDR_RGB HDR_SET HDR_422 SIG_END FULL_END GETFD IOCTL '
         'RES LAST').split()


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def assemble(tmp, name, syms):
    """the code with 0 where an address from the console goes, those places, and where our own names are"""
    o, raw = (os.path.join(tmp, name + e) for e in ('.o', '.bin'))
    run('as', '-I', tmp, '-o', o, os.path.join(HERE, name + '.s'))
    run('objcopy', '-O', 'binary', '-j', '.text', o, raw)
    with open(raw, 'rb') as f:
        code = bytearray(f.read())
    own = {p[2]: int(p[0], 16) for p in map(str.split, run('nm', o).splitlines()) if len(p) == 3}
    relocs = []
    for m in re.finditer(r'^([0-9a-f]+) +[0-9a-f]+ +R_X86_64_(\w+) +[0-9a-f]+ +(\S+) ([+-]) ([0-9a-f]+)$', run('readelf', '-rW', o), re.M):
        at, kind, sym, add = int(m[1], 16), m[2], m[3], int(m[4] + m[5], 16)
        assert kind in ('PC32', 'PLT32', '32S'), m[0]
        if sym in own or sym == '.text':
            assert kind != '32S'
            code[at:at + 4] = (own.get(sym, 0) + add - at).to_bytes(4, 'little', signed=True)
        else:
            relocs.append((at, syms.index(sym), sym, int(kind == '32S'), add))
            code[at:at + 4] = bytes(4)
    return bytes(code), sorted(relocs), own


def c_lines(b):
    return ''.join('    %s,\n' % ', '.join('0x%02x' % x for x in b[i:i + 20]) for i in range(0, len(b), 20))


def names(label, where):
    """a list for h_menu: which name (upper 4 bits) is where, 0 = end"""
    return '%s: .short %s\n' % (label, ', '.join(['%#x' % (n << 12 | at) for n, k in enumerate(MENUNAMES) for at in where.get(k, [])] + ['0']))


def c_code(name, code, relocs):
    out = 'static const unsigned char %s[%d] = {\n%s};\n' % (name, len(code), c_lines(code))
    out += 'static const struct reloc %s_RELOC[%d] = {\n' % (name, len(relocs))
    return out + ''.join('    {%d, S_%s, %d, %d},\n' % (at, sym, a, add) for at, _, sym, a, add in relocs) + '};\n'


def main():
    with open(os.path.join(HERE, 'menu.js'), 'rb') as f:
        menu = f.read().strip()
    assert menu.endswith(b'}') and len(menu) <= MENULEN
    new = {'g': [9]}
    for m in re.finditer(rb'\b([a-z])\(\)', menu):
        new.setdefault(m[1].decode(), []).append(m.start())
    assert set(new) <= set(MENUNAMES) and menu.startswith(b'function g(')
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, 'menu.bin'), 'wb') as f:
            f.write(menu[:-1] + b' ' * (MENULEN - len(menu)) + b'}')
        with open(os.path.join(tmp, 'names.inc'), 'w') as f:
            f.write('.set MENUHASHVALUE, %#x\n' % MENUHASH + names('MENUOLDNAMES', MENUNAMES) + names('MENUNEWNAMES', new))
        cave, krel, k = assemble(tmp, 'kernel', KSYMS)
        code, srel, s = assemble(tmp, 'service', SSYMS)
    out = '/* made by gen.py from kernel.s, service.s and menu.js: change those, not this */\n'
    out += 'enum { %s, S_KERNEL, /* the kernel */\n       %s, S_ALL }; /* the display service */\n' % (
        ', '.join('S_' + n for n in KSYMS), ', '.join('S_' + n for n in SSYMS))
    out += '#define CAVE_VAR %d /* the switch and the table addresses */\n' % k['var']
    for name, sym in (('CAVE_OFF', 'TOFF'), ('CAVE_ON', 'TON'), ('CAVE_GEOM', 'geom'), ('CAVE_HASH', 'MENUHASH'),
                      ('CAVE_MENU', 'MENUNEW'), ('CAVE_NAMES', 'MENUOLDNAMES')):
        out += '#define %s %d\n' % (name, k[sym])
    out += c_code('CAVE', cave, krel)
    out += 'static const struct { const char *name; unsigned char at, orig; unsigned short hook; } SITES[%d] = {\n' % len(SITES)
    out += ''.join('    {"%s", S_%s, S_%s, %#x},\n' % (n, at, orig, k[hook]) for n, at, orig, hook in SITES)
    out += '};\nstatic const struct { const char *name; unsigned char at; unsigned short n, pos; } TABS[%d] = {\n' % len(TABS)
    pos = 0
    for name, at, n in TABS:
        out += '    {"%s", S_%s, %d, %d},\n' % (name, at, n, pos)
        pos += n
    out += '};\n' + c_code('SERVICE', code, srel)
    out += 'static const struct { const char *name; unsigned char at, n; unsigned short to; } EDITS[%d] = {\n' % len(EDITS)
    out += ''.join('    {"%s", S_%s, %d, %#x},\n' % (n, at, size, s[to]) for n, at, size, to in EDITS) + '};\n'
    base = [r for r in srel if r[2] == 'BASE_END']
    assert len(base) == 1 and s['c_base'] == 0
    out += '#define SERVICE_BACK %d /* where c_base has its way back: tells whether we are in already */\n' % base[0][0]
    with open(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'data.h'), 'w') as f:
        f.write(out)


main()
