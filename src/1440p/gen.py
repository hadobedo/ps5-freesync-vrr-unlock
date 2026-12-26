#!/usr/bin/env python3
"""Assembles kernel.s and service.s and writes data.h, which is in git: the build needs neither this nor binutils' as.
Run it after a change to them or to menu.js: python3 src/1440p/gen.py   (x86-64 Linux, tests/unit.sh compares)
  gen.py [<output file>]
All numbers are for firmware 4.51: kernel ones from the start of its code, service ones are addresses."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CAVE_AT, CAVE_END = 0xbfe100, 0xc00000        # padding after the kernel's code
SERVICE_AT, SERVICE_END = 0x491f40, 0x494000  # padding after the service's code
LAST = 0x537ff0                               # unused end of the service's data
MENULEN = 709
KERNEL = {
    'SEND': 0x9aca00, 'PCLKCHK': 0x611830, 'VALID': 0x2a8030, 'REQCOPY': 0x2ab540, 'DPCHK': 0xb95de0,
    'DECRYPT': 0x2be420, 'COPYIN': 0x26f720, 'COPYOUT': 0x26f670,
    'DEPTH': 0x33c5dec, 'COLOUR': 0x33c5de8, 'HIGHRATE': 0x33c5e3c, 'ENT8': 0x129e8a0, 'ENT46': 0x129ff30}
# calls in the kernel that go to a hook instead: name, where, what it calls, hook. Put in from first to last
SITES = [
    ('menu script', 0x7ff810, 'DECRYPT', 'h_menu'),
    ('display timing', 0x2a86a8, 'VALID', 'h_tim'),
    ('link timing 1', 0x6a0637, 'VALID', 'h_tim'),
    ('link timing 2', 0x6a07f1, 'VALID', 'h_tim'),
    ('link clock', 0x648aa1, 'PCLKCHK', 'h_link'),
    ('link format', 0x6a0854, 'DPCHK', 'h_fmt'),
    ('mode request', 0x2ab1ec, 'REQCOPY', 'h_req'),
    ('pixel clock', 0x611b8b, 'PCLKCHK', 'h_pclk'),
    ('chip setup', 0x4a9112, 'SEND', 'h_icc')]
# the kernel's timing tables the switch changes: name, where, size (their contents: TOFF and TON in kernel.s, in order)
TABS = [('timing 8', 0x129e8a0, 152), ('timing 46', 0x129ff30, 152), ('start 8', 0x143aa10, 4), ('start 46', 0x143aaa8, 4)]
# jumps in the service: name, where, the bytes there, where to
EDITS = [
    ('resolution', 0x419d2e, '31c083f9040f45c141f6c0020f44c183f803', 'c_base'),
    ('HDR settings', 0x41a077, '488b7f1083bf6001000004', 'c_keep'),
    ('HDR format', 0x41a140, '83f8010f8472010000', 'c_hdr'),
    ('ready signal', 0x405a1b, '8b78048bb0f0000000', 'c_sig'),
    ('full change', 0x40e0cb, '488b7d9889c3', 'c_full')]


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def assemble(tmp, name, at, symbols):
    o, elf, raw = (os.path.join(tmp, name + e) for e in ('.o', '.elf', '.bin'))
    run('as', '-I', tmp, '-o', o, os.path.join(HERE, name + '.s'))
    run('ld', '-Ttext=%#x' % at, '-e', hex(at), *['--defsym=%s=%#x' % s for s in symbols.items()], '-o', elf, o)
    run('objcopy', '-O', 'binary', '-j', '.text', elf, raw)
    with open(raw, 'rb') as f:
        code = f.read()
    return code, {l.split()[2]: int(l.split()[0], 16) for l in run('nm', elf).splitlines()}


def c_bytes(b):
    return ', '.join('0x%02x' % x for x in b)


def c_lines(b):
    return ''.join('    %s,\n' % c_bytes(b[i:i + 20]) for i in range(0, len(b), 20))


def main():
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(HERE, 'menu.js'), 'rb') as f:
            menu = f.read().strip()
        assert menu.endswith(b'}') and len(menu) <= MENULEN
        with open(os.path.join(tmp, 'menu.bin'), 'wb') as f:
            f.write(menu[:-1] + b' ' * (MENULEN - len(menu)) + b'}')
        cave, k = assemble(tmp, 'kernel', CAVE_AT, KERNEL)
        code, s = assemble(tmp, 'service', SERVICE_AT, {'FD': 0x4ca5d4, 'IOCTL': 0x451d60, 'LAST': LAST})
    assert CAVE_AT + len(cave) <= CAVE_END and SERVICE_AT + len(code) <= SERVICE_END
    out = '/* made by gen.py from kernel.s, service.s and menu.js: change those, not this */\n'
    out += '#define CAVE_AT %#x\n#define CAVE_VAR %d /* the switch and the table addresses */\n' % (CAVE_AT, k['var'] - CAVE_AT)
    for name, sym in (('CAVE_OFF', 'TOFF'), ('CAVE_ON', 'TON'), ('CAVE_GEOM', 'geom'), ('CAVE_HASH', 'MENUHASH'), ('CAVE_MENU', 'MENUNEW')):
        out += '#define %s %d\n' % (name, k[sym] - CAVE_AT)
    out += 'static const unsigned char CAVE[%d] = {\n%s};\n' % (len(cave), c_lines(cave))
    out += 'static const struct { const char *name; unsigned at, orig, hook; } SITES[%d] = {\n' % len(SITES)
    for name, at, orig, hook in SITES:
        out += '    {"%s", %#x, %#x, %#x},\n' % (name, at, KERNEL[orig], k[hook])
    out += '};\nstatic const struct { const char *name; unsigned at, n, pos; } TABS[%d] = {\n' % len(TABS)
    pos = 0
    for name, at, n in TABS:
        out += '    {"%s", %#x, %d, %d},\n' % (name, at, n, pos)
        pos += n
    out += '};\n#define SERVICE_LAST %#x\n#define SERVICE_AT %#x\n' % (LAST, SERVICE_AT)
    out += 'static const unsigned char SERVICE[%d] = {\n%s};\n' % (len(code), c_lines(code))
    out += 'static const struct { const char *name; unsigned at, n; unsigned char orig[18], want[18]; } EDITS[%d] = {\n' % len(EDITS)
    for name, at, orig, to in EDITS:
        orig = bytes.fromhex(orig)
        want = b'\xe9' + (s[to] - at - 5).to_bytes(4, 'little', signed=True) + b'\x90' * (len(orig) - 5)
        out += '    {"%s", %#x, %d, {%s},\n     {%s}},\n' % (name, at, len(orig), c_bytes(orig), c_bytes(want))
    out += '};\n'
    with open(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'data.h'), 'w') as f:
        f.write(out)


main()
