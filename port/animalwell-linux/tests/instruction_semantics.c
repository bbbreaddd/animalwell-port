#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#if defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
#include <cpuid.h>
#endif

extern gfn instruction_functions[];
extern gfn instruction_edge_functions[];
extern uint64_t fuzz_flags;
static unsigned long checks;
static uint32_t random_state = 0x19283746;
static uint32_t random_bits(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static int native_estimates;

static XMM oracle(unsigned op, XMM a, XMM b) {
#if defined(__x86_64__) || defined(__i386__)
    // Inline assembly prevents constant folding and tests the actual instruction.
    if (op < 6 || native_estimates) switch (op) {
#define NATIVE(n, ins) case n: __asm__ volatile(ins " %1, %0" : "+x"(a.vq) : "x"(b.vq)); break
        NATIVE(0, "xorps"); NATIVE(1, "xorpd"); NATIVE(2, "pxor");
        NATIVE(3, "andnps"); NATIVE(4, "andnpd"); NATIVE(5, "pandn");
        NATIVE(6, "rsqrtss"); NATIVE(7, "rcpss"); NATIVE(8, "rcpps");
#undef NATIVE
    }
    if (op < 6 || native_estimates) return a;
#endif
    if (op < 6) {
        for (unsigned i = 0; i < 4; ++i)
            a.u[i] = op < 3 ? a.u[i] ^ b.u[i] : ~a.u[i] & b.u[i];
    } else {
        // Independent Intel-reference bit fixtures, including subnormals and NaNs.
        static const uint32_t inputs[] = {0,0x80000000,1,0x80000001,0x3f800000,
            0x40800000,0x41800000,0xbf800000,0x7f800000,0xff800000,
            0x7fc12345,0x7f812345,0xff812345};
        static const uint32_t rsqrt[] = {0x7f800000,0xff800000,0x7f800000,0xff800000,
            0x3f7ff000,0x3efff000,0x3e7ff000,0xffc00000,0,0xffc00000,
            0x7fc12345,0x7fc12345,0xffc12345};
        static const uint32_t rcp[] = {0x7f800000,0xff800000,0x7f800000,0xff800000,
            0x3f7ff000,0x3e7ff000,0x3d7ff000,0xbf7ff000,0,0x80000000,
            0x7fc12345,0x7fc12345,0xffc12345};
        for (unsigned lane = 0; lane < (op == 8 ? 4u : 1u); ++lane) {
            unsigned i;
            for (i = 0; i < sizeof(inputs)/sizeof(*inputs); ++i)
                if (b.u[lane] == inputs[i]) break;
            if (i == sizeof(inputs)/sizeof(*inputs)) abort();
            a.u[lane] = op == 6 ? rsqrt[i] : rcp[i];
        }
    }
    return a;
}

static void check(unsigned op, unsigned form, XMM a, XMM b) {
    CPU c = {0};
    c.xmm[0] = a;
    c.xmm[1] = b;
    c.rdx = (uintptr_t)&b;
    uint64_t stack[8] = {0};
    c.rsp = (uintptr_t)stack;
    XMM expected = oracle(op, a, form == 2 ? a : b);
    instruction_functions[op * 3 + form](&c);
    ++checks;
    if (memcmp(&expected, &c.xmm[0], sizeof(XMM)) ||
        memcmp(&b, &c.xmm[1], sizeof(XMM)) || c.rsp != (uintptr_t)stack + 8) {
        fprintf(stderr, "instruction %u form %u failed, input=%08x/%08x expected=%08x actual=%08x\n",
                op, form, a.u[0], b.u[0], expected.u[0], c.xmm[0].u[0]);
        exit(1);
    }
}
static void require_edge(int condition, const char *name) {
    ++checks;
    if (!condition) { fprintf(stderr, "instruction edge failed: %s\n", name); exit(1); }
}
static void check_edges(void) {
    CPU c = {0};
    uint64_t stack[8] = {0};
    c.rsp = (uintptr_t)stack;
    for (unsigned op=0; op<4; ++op) {
        for (unsigned count=0; count<=64; count+=32) {
            c.rax = UINT64_C(0xdeadbeef87654321); c.rcx = count;
            fuzz_flags = 0x8c5;
            instruction_edge_functions[op](&c);
            require_edge(c.rax == 0x87654321 && fuzz_flags == 0x8c5, "32-bit zero-count write");
        }
    }
    c.rax = UINT64_C(0x123456789abc8000); c.rcx = 31; fuzz_flags = 0;
    instruction_edge_functions[4](&c);
    require_edge(c.rax == UINT64_C(0x123456789abcff00) && (fuzz_flags & 0xc5) == 0x85, "SAR AH saturated carry");
    c.rax = 0x81; c.rcx = 8; fuzz_flags = 0;
    instruction_edge_functions[5](&c);
    require_edge(c.rax == 0x81 && (fuzz_flags & 1), "full-width ROL carry");
    c.rax = UINT64_C(0xdeadbeef00000001); fuzz_flags = 1;
    instruction_edge_functions[6](&c);
    require_edge(c.rax == 0x80000000 && (fuzz_flags & 0x801) == 0x801, "RCR uses incoming carry");
    for (unsigned op=7; op<=8; ++op) {
        c.rdx = 0; fuzz_flags = 0;
        instruction_edge_functions[op](&c);
        require_edge(fuzz_flags & 0x40, "zero bit scan");
        c.rdx = 0x810; fuzz_flags = 0x40;
        instruction_edge_functions[op](&c);
        require_edge(c.rax == (op == 7 ? 4u : 11u) && !(fuzz_flags & 0x40), "nonzero bit scan");
    }
    uint8_t bytes[16] = {7,2,3,4,5,6};
    c.rsi = (uintptr_t)bytes; c.rdi = (uintptr_t)(bytes+1); c.rcx = 5; fuzz_flags = 0x8c5;
    instruction_edge_functions[9](&c);
    require_edge(!memcmp(bytes, (uint8_t[]){7,7,7,7,7,7}, 6) && c.rcx == 0 && fuzz_flags == 0x8c5, "overlapping REP MOVSB propagation");
    memset(bytes, 0xa5, sizeof bytes); c.rdi = (uintptr_t)(bytes+2); c.rcx = 3; c.rax = 0x1234;
    instruction_edge_functions[10](&c);
    require_edge(!memcmp(bytes, (uint8_t[]){0xa5,0xa5,0x34,0x12,0x34,0x12,0x34,0x12,0xa5}, 9) && c.rcx == 0, "REP STOSW bounds");
    uint32_t word = UINT32_MAX;
    c.rdx = (uintptr_t)&word; c.rax = 1; fuzz_flags = 0;
    instruction_edge_functions[11](&c);
    require_edge(word == 0 && c.rax == UINT32_MAX && fuzz_flags == 0x45, "locked XADD flags and source");
    memset(bytes, 0xa5, sizeof bytes); c.rdx = (uintptr_t)(bytes+1); c.xmm[0].q[0] = UINT64_C(0x0123456789abcdef);
    c.rsi = 0; c.rdi = 0;
    instruction_edge_functions[12](&c);
    require_edge(!memcmp(bytes+1, &c.xmm[0].q[0], 8) && bytes[0] == 0xa5 && bytes[9] == 0xa5 && !c.rsi && !c.rdi, "MOVSD store is not a string instruction");
    word = 7; c.rax = (uintptr_t)&word;
    instruction_edge_functions[13](&c);
    require_edge(word == 7 + (uint32_t)(uintptr_t)&word && c.rax == 7, "XADD address evaluated before source write");
}

int main(int argc, char** argv) {
#if defined(__x86_64__) || defined(__i386__)
    unsigned eax, ebx, ecx, edx;
    __cpuid(0, eax, ebx, ecx, edx);
    native_estimates = ebx == 0x756e6547 && edx == 0x49656e69 && ecx == 0x6c65746e;
    unsigned saved = _mm_getcsr();
    _mm_setcsr(0x1f80);
#endif
    if (argc == 2 && strcmp(argv[1], "--fixtures") == 0) native_estimates = 0;
    static const uint32_t edge[] = {0,0x80000000,1,0x80000001,0x3f800000,
        0x40800000,0x41800000,0xbf800000,0x7f800000,0xff800000,
        0x7fc12345,0x7f812345,0xff812345};
    for (unsigned op = 0; op < 9; ++op) {
        for (unsigned i = 0; i < sizeof(edge)/sizeof(*edge); ++i) {
            XMM a, b;
            for (unsigned lane = 0; lane < 4; ++lane) {
                a.u[lane] = op < 6 ? random_bits() : edge[i];
                b.u[lane] = edge[(i + lane) % (sizeof(edge)/sizeof(*edge))];
            }
            for (unsigned form = 0; form < 3; ++form) check(op, form, a, b);
        }
        for (unsigned i = 0; i < 1000; ++i) {
            if (op >= 6 && !native_estimates) break;
            XMM a, b;
            for (unsigned lane = 0; lane < 4; ++lane) {
                a.u[lane] = random_bits(); b.u[lane] = random_bits();
            }
            for (unsigned form = 0; form < 3; ++form) check(op, form, a, b);
        }
#if defined(__x86_64__) || defined(__i386__)
        if (op >= 6 && native_estimates) {
            // Every exponent and mantissa table cell, including either side of its boundary.
            unsigned shift = op == 6 ? 13 : 12;
            for (unsigned exp = 0; exp < 256; ++exp)
                for (unsigned cell = 0; cell < (1u << (23 - shift)); ++cell) {
                    XMM a = {.u={0xdeadbeef,0x87654321,0,0xffffffff}}, b;
                    uint32_t bits = (exp << 23) | (cell << shift);
                    b.u[0] = bits; b.u[1] = bits | 0x80000000;
                    b.u[2] = bits | ((1u << shift)-1); b.u[3] = b.u[2] | 0x80000000;
                    // Scalar forms also exercise signed inputs and the cell end.
                    for (unsigned lane = 0; lane < 4; ++lane) {
                        XMM source = b; source.u[0] = b.u[lane];
                        check(op, 0, a, source);
                        check(op, 1, a, source);
                    }
                }
        }
#endif
    }
    check_edges();
    // The sign mask must flip -3.5 to +3.5, preserving every other bit.
    XMM value = {.u={0xc0600000,0x40600000,0,0x80000000}};
    XMM sign = {.u={0x80000000,0x80000000,0x80000000,0x80000000}};
    for (unsigned op = 0; op < 3; ++op) check(op, 1, value, sign);
#if defined(__x86_64__) || defined(__i386__)
    _mm_setcsr(saved);
#endif
    printf("PASS %lu emitted instruction comparisons\n", checks);
}
