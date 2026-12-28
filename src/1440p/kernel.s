# kernel.s - 1440p60 and 1440p120 in the kernel of firmware 3.00 to 4.51, and the 1440p entry in the Settings menu.
# The kernel has no 1440p mode. While the switch ON is set, its two 1080p modes (59.94 and 119.88 Hz) are run with
# 1440p's timing, clock and HDMI chip setup instead, and Sony's 1080p modes are untouched while it is 0.
# These hooks go into the padding at the end of the kernel's code, each one in front of a function the kernel calls
# anyway (SITES in gen.py). gen.py assembles this file. The names in capitals that aren't set here are the kernel's own
# functions and variables: find.h finds them on the console and fills them in.
# After Rest Mode the hypervisor protects the kernel's code again: it still runs, but reading it as data panics. So
# nothing here reads or writes the code: the switch, the tables and the script are in DATA, normal memory (1440p.c).
.intel_syntax noprefix
.text
.set GEOMLEN, 88
.set P60,  1483516          # 1080p59.94 clock, what is asked for (100 Hz units)
.set P120, 2967033
.set Q60,  2414577          # Sony's 1440p59.94 / 119.88 clocks
.set Q120, 4972627
.set MAGIC, 0xb1440a
.set PCLKDONE, 0x57         # from after the call of h_pclk to where that ioctl ends as done
.set MENULEN, 709
.set MODES, 68                  # in the kernel's tables

.data
.globl data0, ON, GEOM, TOFF, TON, MENUHASH, MENUNEW, MENUOLDNAMES, TIMINGS, STARTS
data0:
.set ON, . - data0              # the switch, and how often the menu entry went in
    .long 0, 0
# Sony's 13.60 picture geometry for 1440p119.88 (class 5, mode 5), one register per record
.set GEOM, . - data0
    .byte 1,0x70,0x42,0x6e, 1,0x70,0x43,0x00, 1,0x70,0x44,0x53, 1,0x70,0x45,0x00
    .byte 1,0x70,0x46,0xff, 1,0x70,0x47,0x09, 1,0x70,0x48,0x9f, 1,0x70,0x49,0x05
    .byte 1,0x70,0x4f,0x12
    .byte 1,0x70,0x63,0x9f, 1,0x70,0x64,0x0a, 1,0x70,0x65,0x1f, 1,0x70,0x66,0x00
    .byte 1,0x70,0x67,0x1f, 1,0x70,0x68,0x4b, 1,0x70,0x69,0x3f, 1,0x70,0x6a,0x00
    .byte 1,0x70,0x6b,0x1f, 1,0x70,0x6c,0x35, 1,0x70,0x6d,0x00
    .byte 1,0x70,0x78,0xf1, 1,0x70,0x79,0x81
# timing entries of the modes 8 (59.94 Hz) and 46 (119.88 Hz) and the lines before the picture the display starts
# fetching: the kernel's own 1080p, then Sony's 1440p from firmware 13.60
.set TOFF, . - data0
    .long 14836, 2199, 2112, 192, 0, 44, 1124, 1121
    .long 41, 0, 5, 0x426fc28f, 0, 0, 0, 0
    .long 0, 0, 0, 0, 1, 148500, 1483516
    .zero 60
    .long 29670, 2199, 2112, 192, 0, 44, 1124, 1121
    .long 41, 0, 5, 0x42efc28f, 0, 0, 0, 0
    .long 0, 0, 0, 0, 1, 297000, 2967033
    .zero 60
    .long 44
    .long 43
.set TON, . - data0
    .long 24146, 2719, 2672, 112, 0, 32, 1480, 1478
    .long 38, 0, 5, 0x426fc28f, 0, 0, 0, 0
    .long 256, 0, 0, 0, 1, 241699, 2414577
    .zero 60
    .long 49726, 2719, 2672, 112, 0, 32, 1524, 1522
    .long 82, 0, 5, 0x42efc28f, 0, 0, 0, 0
    .long 256, 0, 0, 0, 1, 497760, 4972627
    .zero 60
    .long 39
    .long 81
.balign 8
.set MENUHASH, . - data0
    .quad MENUHASHVALUE         # of Sony's function, with 0 for the names
.set MENUNEW, . - data0
    .incbin "menu.bin"
.balign 2
.include "names.inc"
.balign 64
# copies of the kernel's own two tables, all modes: 1440p.c fills them in and points the kernel here
.set TIMINGS, . - data0
.set STARTS, . - data0 + MODES * 152
.text

# instead of the ICC send of the HDMI chip's basic video setup: rdi = message, rsi = reply buffer
.globl h_icc
h_icc:
    movabs r11, offset DATA
    cmp   dword ptr [r11 + ON], 0
    je    SEND
    movzx ecx, word ptr [rdi + 8]
    cmp   ecx, 0x700
    ja    90f
    cmp   ecx, 0x40
    jb    90f
    lea   r8, [rdi + rcx - 4]
    lea   rdx, [rdi + 0x25]
1:  cmp   rdx, r8
    ja    90f
    mov   eax, dword ptr [rdx]
    cmp   eax, 0x10277201
    je    60f
    cmp   eax, 0x3f277201
    je    20f
    inc   rdx
    jmp   1b
90: jmp   SEND

# 1080p60 -> 1440p60
60: mov   byte ptr [rdx + 3], 4
    cmp   dword ptr [rip + DEPTH], 2
    jne   62f
    call  is422
    jc    62f
    mov   dword ptr [rip + HIGHRATE], 1
62: lea   rdx, [rdi + 0x25]
63: cmp   rdx, r8
    ja    90b
    mov   eax, dword ptr [rdx]
    cmp   eax, 0x10707001
    je    65f
    cmp   eax, 0x10717001
    je    65f
    cmp   eax, 0x00757001
    jne   66f
    mov   byte ptr [rdx + 3], 0xfb
    jmp   66f
65: mov   byte ptr [rdx + 3], 0
66: inc   rdx
    jmp   63b

# 1080p120 -> 1440p120: only when the message has the plain one-record-per-register layout
20: movzx eax, byte ptr [rdi + 0x24]
    lea   eax, [rax*4 + 4]
    cmp   al, byte ptr [rdi + 0x22]
    jne   90b
    cmp   al, 0xa0
    ja    90b
    lea   r9, [rdi + rax + 0x21]          # one past the last record
    lea   rdx, [rdi + 0x25]
    xor   r10d, r10d                       # insertion point (the 0x7203 record)
21: cmp   rdx, r9
    jae   23f
    mov   eax, dword ptr [rdx]
    and   eax, 0xffffff
    cmp   eax, 0x037201
    jne   22f
    mov   r10, rdx
22: add   rdx, 4
    jmp   21b
23: test  r10, r10
    jz    90b
    mov   dword ptr [rip + HIGHRATE], 1    # always above 340 MHz
    xor   r11d, r11d                       # 1 = drop to 8 bit (RGB with more bits is above HDMI 2.0's 600 MHz)
    call  is422
    jc    24f
    cmp   dword ptr [rip + DEPTH], 0
    je    24f
    mov   dword ptr [rip + DEPTH], 0
    inc   r11d
24: lea   rdx, [rdi + 0x25]
25: cmp   rdx, r9
    jae   30f
    mov   eax, dword ptr [rdx]
    and   eax, 0xffffff
    cmp   eax, 0x277201
    jne   26f
    mov   byte ptr [rdx + 3], 5
    jmp   29f
26: cmp   eax, 0x707001
    je    27f
    cmp   eax, 0x717001
    jne   28f
27: mov   byte ptr [rdx + 3], 0
    jmp   29f
28: test  r11d, r11d
    jz    29f
    cmp   eax, 0x097001
    je    27b
    cmp   eax, 0xc37001
    jne   29f
    and   byte ptr [rdx + 3], 0xfc
29: add   rdx, 4
    jmp   25b
# open a gap of GEOMLEN bytes at r10, fill it, fix the counts
30: push  rsi
    push  rdi
    movzx ecx, word ptr [rdi + 8]
    lea   rsi, [rdi + rcx - 1]
    lea   rdx, [rdi + rcx]
    mov   rcx, rdx
    sub   rcx, r10
    lea   rdi, [rsi + GEOMLEN]
    std
    rep movsb
    cld
    mov   rdi, r10
    movabs rsi, offset DATA + GEOM
    mov   ecx, GEOMLEN
    rep movsb
    pop   rdi
    pop   rsi
    add   byte ptr [rdi + 0x22], GEOMLEN
    add   byte ptr [rdi + 0x24], GEOMLEN / 4
    add   word ptr [rdi + 0x0d], GEOMLEN
    add   word ptr [rdi + 8], GEOMLEN
    jmp   SEND

# carry set = the output colour is a 4:2:2 one. Uses eax, ecx.
is422:
    mov   ecx, dword ptr [rip + COLOUR]
    cmp   ecx, 0xb
    jae   1f
    mov   eax, 0x4cc
    bt    eax, ecx
    ret
1:  clc
    ret

# instead of the copy of a mode request into the pipe: rsi = request
.globl h_req
h_req:
    movabs r11, offset DATA
    cmp   dword ptr [r11 + ON], 0
    je    REQCOPY
    cmp   dword ptr [rsi + 0x1c], 1920
    jne   9f
    cmp   dword ptr [rsi + 0x20], 1080
    jne   9f
    mov   eax, dword ptr [rsi + 0x0c]
    cmp   eax, 8
    je    1f
    cmp   eax, 46
    jne   9f
    mov   dword ptr [rsi + 0x10], 49726
    mov   dword ptr [rsi + 0x18], 1524
    mov   word ptr  [rsi + 0x44], 82
    jmp   2f
1:  mov   dword ptr [rsi + 0x10], 24146
    mov   dword ptr [rsi + 0x18], 1480
    mov   word ptr  [rsi + 0x44], 38
2:  mov   dword ptr [rsi + 0x14], 2719
    mov   dword ptr [rsi + 0x1c], 2560
    mov   dword ptr [rsi + 0x20], 1440
9:  jmp   REQCOPY

# instead of the clock list check in front of the pixel clock set: edi = r14d = clock
.globl h_pclk
h_pclk:
    movabs r11, offset DATA
    mov   eax, edi                         # AvControl's switch: MAGIC = off, MAGIC + 1 = on (never a real clock)
    and   eax, -2
    cmp   eax, MAGIC
    je    5f
    cmp   dword ptr [r11 + ON], 0
    je    PCLKCHK
    cmp   edi, P60
    je    1f
    cmp   edi, P120
    jne   PCLKCHK
    mov   r14d, Q120
    mov   al, 1
    ret
1:  mov   r14d, Q60
    mov   al, 1
    ret
# the timing tables follow the switch, then the ioctl ends as done without touching the clock
5:  and   edi, 1
    cmp   edi, dword ptr [r11 + ON]
    je    7f
    push  rdi
    lea   rsi, [r11 + TOFF]
    lea   rax, [r11 + TON]
    test  edi, edi
    cmovne rsi, rax
    cld
    lea   rdi, [r11 + TIMINGS + 8 * 152]
    mov   ecx, 38
    rep movsd
    lea   rdi, [r11 + TIMINGS + 46 * 152]
    mov   ecx, 38
    rep movsd
    lea   rdi, [r11 + STARTS + 8 * 4]
    movsd
    lea   rdi, [r11 + STARTS + 46 * 4]
    movsd
    pop   rdi
    mov   dword ptr [r11 + ON], edi
7:  add   qword ptr [rsp], PCLKDONE
    ret

# instead of the check of a timing entry AvControl sent (rdi): checked first, then replaced by the kernel's own entry
.globl h_tim
h_tim:
    movabs r11, offset DATA
    cmp   dword ptr [r11 + ON], 0
    je    VALID
    push  rdi
    call  VALID
    pop   rdi
    cmp   eax, 1
    jne   9f
    cmp   dword ptr [rdi + 4], 2199
    jne   9f
    cmp   dword ptr [rdi + 0x18], 1124
    jne   9f
    movabs rsi, offset DATA + TIMINGS + 8 * 152
    cmp   dword ptr [rdi + 0x58], P60
    je    1f
    movabs rsi, offset DATA + TIMINGS + 46 * 152
    cmp   dword ptr [rdi + 0x58], P120
    jne   9f
1:  mov   ecx, 38
    rep movsd
9:  ret

# instead of the clock list check in the link setup check: rbx = link setup, edi = clock
.globl h_link
h_link:
    movabs r11, offset DATA
    cmp   dword ptr [r11 + ON], 0
    je    PCLKCHK
    cmp   edi, P60
    je    1f
    cmp   edi, P120
    jne   PCLKCHK
    mov   dword ptr [rbx + 0x98], Q120
    mov   dword ptr [rbx + 0xb0], 497760
    jmp   2f
1:  mov   dword ptr [rbx + 0x98], Q60
    mov   dword ptr [rbx + 0xb0], 241699
2:  cmp   dword ptr [rbx + 0xb4], 1920
    jne   3f
    mov   dword ptr [rbx + 0xb4], 2560
3:  mov   al, 1
    ret

# instead of the check of the link's pixel format (rdi); the timing just checked is FMTTIM bytes on in the caller's frame
.globl h_fmt
h_fmt:
    movabs r11, offset DATA
    cmp   dword ptr [r11 + ON], 0
    je    DPCHK
    cmp   dword ptr [rdi + FMTTIM + 0x58], Q120
    jne   DPCHK
    cmp   dword ptr [rdi], 1               # 4:2:2
    je    DPCHK
    cmp   dword ptr [rdi + 4], 1
    jbe   DPCHK
    mov   dword ptr [rdi + 4], 1           # 8 bit
    jmp   DPCHK

# instead of the menu script decryption: rdi = the caller's buffer, esi = its size. The PS5 decrypts Settings' own
# script each time Settings opens. Its function that builds the Resolution list, known by its hash, is swapped right
# there for ours (menu.js), which has the same length and adds 1440p. In memory only.
.globl h_menu
h_menu:
    push  rbp
    push  rbx
    push  r12
    push  r13
    push  r14
    push  r15
    sub   rsp, 712                         # MENULEN and a bit
    mov   r12, rdi
    mov   r13d, esi
    call  DECRYPT
    test  eax, eax
    jnz   9f
    xor   ebp, ebp                         # how far we are
1:  mov   edx, r13d
    sub   edx, ebp
    cmp   edx, MENULEN
    jb    8f
    mov   edx, MENULEN
    call  50f
    jnz   8f
    movabs r8, 0x6e6f6974636e7566          # "function"
    movabs r9, 0x61767b29742c6528          # "(e,t){va"
    xor   ebx, ebx
2:  cmp   qword ptr [rsp + rbx], r8
    je    4f
3:  inc   ebx
    cmp   ebx, MENULEN - 18
    jbe   2b
    add   ebp, ebx
    jmp   1b
4:  cmp   byte ptr [rsp + rbx + 8], 0x20
    jne   3b
    cmp   qword ptr [rsp + rbx + 10], r9
    jne   3b
    add   ebp, ebx                         # one that starts like it: all of it
    mov   edx, r13d
    sub   edx, ebp
    cmp   edx, MENULEN
    jb    8f
    mov   edx, MENULEN
    call  50f
    jnz   8f
# the one-letter names it has for itself and for the modules it uses can differ between versions of Settings: r15 = them
    xor   r15d, r15d
    movabs rsi, offset DATA + MENUOLDNAMES
5:  movzx eax, word ptr [rsi]
    add   rsi, 2
    test  eax, eax
    jz    6f
    mov   ecx, eax
    shr   ecx, 12
    shl   ecx, 3
    and   eax, 0xfff
    movzx edx, byte ptr [rsp + rax]
    mov   byte ptr [rsp + rax], 0
    mov   rax, r15
    shr   rax, cl
    and   eax, 0xff
    jnz   51f
    shl   rdx, cl
    or    r15, rdx
    jmp   5b
51: cmp   eax, edx                         # one name for two modules: something else
    je    5b
    jmp   7f
6:  movabs rax, 0xcbf29ce484222325         # FNV-1a, 64 bit
    movabs r8, 0x100000001b3
    xor   ecx, ecx
61: movzx edx, byte ptr [rsp + rcx]
    xor   rax, rdx
    imul  rax, r8
    inc   ecx
    cmp   ecx, MENULEN
    jb    61b
    movabs r11, offset DATA
    cmp   rax, qword ptr [r11 + MENUHASH]
    je    62f
7:  inc   ebp
    jmp   1b
62: cld
    movabs rsi, offset DATA + MENUNEW
    mov   rdi, rsp
    mov   ecx, MENULEN
    rep movsb
    movabs rsi, offset DATA + MENUNEWNAMES
63: movzx eax, word ptr [rsi]
    add   rsi, 2
    test  eax, eax
    jz    64f
    mov   ecx, eax
    shr   ecx, 12
    shl   ecx, 3
    and   eax, 0xfff
    mov   rdx, r15
    shr   rdx, cl
    mov   byte ptr [rsp + rax], dl
    jmp   63b
64: mov   rdi, rsp
    lea   rsi, [r12 + rbp]
    mov   edx, MENULEN
    call  COPYOUT
    movabs r11, offset DATA
    lock inc dword ptr [r11 + ON + 4]      # how many times, to look up when something is wrong
8:  xor   eax, eax
9:  add   rsp, 712
    pop   r15
    pop   r14
    pop   r13
    pop   r12
    pop   rbx
    pop   rbp
    ret
50: lea   rdi, [r12 + rbp]                 # reads edx bytes of the script from there; not zero = failed
    lea   rsi, [rsp + 8]
    sub   rsp, 8
    call  COPYIN
    add   rsp, 8
    test  eax, eax
    ret
