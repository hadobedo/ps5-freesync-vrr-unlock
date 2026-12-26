# service.s - 1440p as its own Resolution setting in SceSysAvControl, the console's display service (4.51).
# Goes after the service's own code (0x491f40). gen.py assembles this file and has the places that jump here (EDITS).
# The setting's value for 1440p is 6, the number Sony's own 1440p has on newer firmware.
.intel_syntax noprefix
.text
.set MAGIC, 0xb1440a
# in the choice of the base mode (0x419d2e): ecx = Resolution setting, r8 = flags. Tells the kernel hooks whether 1440p is
# picked, then 1440p (6) takes the 1080p road, everything else as before. Ends with the compare the next jump needs.
.globl c_base
c_base:
    push  rcx
    push  rdx
    push  rsi
    push  rdi
    push  r8
    push  r9
    push  r10
    push  r11
    sub   rsp, 16
    xor   eax, eax
    cmp   ecx, 6
    sete  al
    mov   edx, eax
    shl   edx, 29
    or    dword ptr [rbx + 4], edx         # an unused flag of the new mode, so 1080p <-> 1440p counts as a mode change
    add   eax, MAGIC
    mov   dword ptr [rsp], 0
    mov   dword ptr [rsp + 4], eax
    mov   edi, dword ptr [rip + FD]
    mov   esi, 0xc0089a0d
    mov   rdx, rsp
    xor   eax, eax
    call  IOCTL
    add   rsp, 16
    pop   r11
    pop   r10
    pop   r9
    pop   r8
    pop   rdi
    pop   rsi
    pop   rdx
    pop   rcx
    mov   eax, r8d
    and   al, 2
    or    al, cl
    cmp   al, 6
    mov   eax, ecx
    jne   1f
    xor   eax, eax
1:  cmp   eax, 3
    jmp   0x419d40
# in the HDR choice (0x41a077): keeps the settings' address in r11 (free there)
.globl c_keep
c_keep:
    mov   rdi, qword ptr [rdi + 0x10]
    mov   r11, rdi
    cmp   dword ptr [rdi + 0x160], 4
    jmp   0x41a082
# HDR of an RGB mode (0x41a140): 1440p at 120 Hz goes out as 4:2:2 12-bit, as on 13.60. r8 = mode, rcx = result
.globl c_hdr
c_hdr:
    cmp   eax, 1
    jne   0x41a149
    mov   edx, dword ptr [r8 + 0x10]
    and   edx, 0x7fff
    cmp   edx, 0x23
    je    1f
    cmp   edx, 0x0d
    jne   0x41a2bb
1:  cmp   dword ptr [r8 + 0x14], 0x0b
    jne   0x41a2bb
    cmp   dword ptr [r11 + 0x160], 6
    jne   0x41a2bb
    xor   eax, eax
    xor   esi, esi
    jmp   0x41a36e
# the "picture ready" signal to other programs (0x405a1b): without the mark
.globl c_sig
c_sig:
    mov   edi, dword ptr [rax + 4]
    and   edi, 0xdfffffff
    mov   esi, dword ptr [rax + 0xf0]
    jmp   0x405a24
# in the choice between a full mode change and only new colour settings (0x40e0cb): eax = Sony's answer (1 = full).
# 1080p and 1440p look the same to it, so a change of the mark since the last mode change is a full one too.
.globl c_full
c_full:
    mov   ebx, eax
    cmp   r13d, 1                          # the other port only
    je    1f
    mov   rcx, qword ptr [rbp + 0x18]
    mov   ecx, dword ptr [rcx + 4]
    shr   ecx, 29
    and   ecx, 1
    cmp   ecx, dword ptr [rip + LAST]
    je    1f
    mov   dword ptr [rip + LAST], ecx
    mov   ebx, 1
1:  mov   rdi, qword ptr [rbp - 0x68]
    jmp   0x40e0d1
.globl av_end
av_end:
