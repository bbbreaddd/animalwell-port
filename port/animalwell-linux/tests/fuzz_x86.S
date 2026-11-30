/* Adapted from Recomp-Framework tests/fuzz_x86.S.
MIT License

Copyright (c) 2026 NightSightProductions

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
    .text
    .globl run_snippet
run_snippet:
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rdi, g_state(%rip)
    mov %rsi, g_code(%rip)
    movdqu 128(%rdi), %xmm0
    movdqu 144(%rdi), %xmm1
    movdqu 160(%rdi), %xmm2
    movdqu 176(%rdi), %xmm3
    movdqu 192(%rdi), %xmm4
    movdqu 208(%rdi), %xmm5
    movdqu 224(%rdi), %xmm6
    movdqu 240(%rdi), %xmm7
    movdqu 256(%rdi), %xmm8
    movdqu 272(%rdi), %xmm9
    movdqu 288(%rdi), %xmm10
    movdqu 304(%rdi), %xmm11
    movdqu 320(%rdi), %xmm12
    movdqu 336(%rdi), %xmm13
    movdqu 352(%rdi), %xmm14
    movdqu 368(%rdi), %xmm15
    pushq 384(%rdi)                 // Only arithmetic status bits are randomized.
    popfq
    mov 0(%rdi), %rax
    mov 8(%rdi), %rcx
    mov 16(%rdi), %rdx
    mov 24(%rdi), %rbx
    mov 40(%rdi), %rbp
    mov 48(%rdi), %rsi
    mov 64(%rdi), %r8
    mov 72(%rdi), %r9
    mov 80(%rdi), %r10
    mov 88(%rdi), %r11
    mov 96(%rdi), %r12
    mov 104(%rdi), %r13
    mov 112(%rdi), %r14
    mov 120(%rdi), %r15
    mov 56(%rdi), %rdi
    call *g_code(%rip)
    pushfq
    popq g_flags(%rip)
    push %rdi
    mov g_state(%rip), %rdi
    mov %rax, 0(%rdi)
    pop %rax
    mov %rax, 56(%rdi)
    mov %rcx, 8(%rdi)
    mov %rdx, 16(%rdi)
    mov %rbx, 24(%rdi)
    mov %rbp, 40(%rdi)
    mov %rsi, 48(%rdi)
    mov %r8, 64(%rdi)
    mov %r9, 72(%rdi)
    mov %r10, 80(%rdi)
    mov %r11, 88(%rdi)
    mov %r12, 96(%rdi)
    mov %r13, 104(%rdi)
    mov %r14, 112(%rdi)
    mov %r15, 120(%rdi)
    movdqu %xmm0, 128(%rdi)
    movdqu %xmm1, 144(%rdi)
    movdqu %xmm2, 160(%rdi)
    movdqu %xmm3, 176(%rdi)
    movdqu %xmm4, 192(%rdi)
    movdqu %xmm5, 208(%rdi)
    movdqu %xmm6, 224(%rdi)
    movdqu %xmm7, 240(%rdi)
    movdqu %xmm8, 256(%rdi)
    movdqu %xmm9, 272(%rdi)
    movdqu %xmm10, 288(%rdi)
    movdqu %xmm11, 304(%rdi)
    movdqu %xmm12, 320(%rdi)
    movdqu %xmm13, 336(%rdi)
    movdqu %xmm14, 352(%rdi)
    movdqu %xmm15, 368(%rdi)
    mov g_flags(%rip), %rax
    mov %rax, 384(%rdi)
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    ret
    .data
g_state: .quad 0
g_code: .quad 0

g_flags: .quad 0
.section .note.GNU-stack,"",@progbits
