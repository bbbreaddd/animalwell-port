#define _GNU_SOURCE
#include "cpu.h"
#include <errno.h>
#include <fenv.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define BUF 0x2a0000000ull
#define SIZE (1u << 20)
#define CODE 0x150000000ull
#define SLOT 64

typedef struct { uint64_t g[16]; uint8_t x[256]; uint64_t flags; } State;
_Static_assert(sizeof(State) == 392, "State wire size");
static uint8_t *buffer, reference[SIZE];
static sigjmp_buf recovery;
static volatile sig_atomic_t active;
uint64_t fuzz_flags;
#ifdef X86
void run_snippet(State*, void*);
#else
extern const gfn fuzz_fns[];
extern const unsigned fuzz_n;
void (**rt_fast_tab)(CPU*); uint64_t rt_fast_lo, rt_fast_n;
static void trap(void) { if (active) siglongjmp(recovery, 256); _exit(2); }
void bad_insn(CPU *c, uint64_t a, const char *s) { (void)c; (void)a; (void)s; trap(); }
void bad_jump(CPU *c, uint64_t t, uint64_t f) { (void)c; (void)t; (void)f; trap(); }
void missing_func(CPU *c, uint64_t t, uint64_t f) { (void)c; (void)t; (void)f; trap(); }
void call_ind_slow(CPU *c, uint64_t t) { (void)c; (void)t; trap(); }
void cpu_cpuid(CPU *c) { (void)c; trap(); }
void cpu_syscall_trap(CPU *c, uint64_t a) { (void)c; (void)a; trap(); }
void unimpl_import(CPU *c, const char *n) { (void)c; (void)n; trap(); }
double sse_round(CPU *c, double v) {
    switch ((c->mxcsr >> 13) & 3) {
        case 1: return floor(v); case 2: return ceil(v); case 3: return trunc(v);
        default: return nearbyint(v);
    }
}
#endif
static void fault(int sig) { if (active) siglongjmp(recovery, sig); _exit(128 + sig); }
static void fail(const char *message) { perror(message); exit(2); }
static void read_exact(void *data, size_t size, FILE *f) {
    if (fread(data, 1, size, f) != size) { errno = EIO; fail("short input"); }
}
static void write_exact(const void *data, size_t size) {
    if (fwrite(data, 1, size, stdout) != size) fail("output");
}
static void *mapping(uint64_t address, size_t size, int protection) {
    void *p = mmap((void*)address, size, protection, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) fail("fixed mapping");
    if (p != (void*)address) { munmap(p, size); errno = EADDRNOTAVAIL; fail("fixed mapping address"); }
    return p;
}
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    struct sigaction action = {0};
    action.sa_handler = fault;
    sigemptyset(&action.sa_mask);
    for (unsigned i = 0; i < 5; ++i) {
        const int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP};
        if (sigaction(signals[i], &action, NULL)) fail("sigaction");
    }
    buffer = mapping(BUF, SIZE, PROT_READ | PROT_WRITE);
    FILE *input = fopen(argv[1], "rb");
    if (!input) fail("inputs");
    uint32_t count;
    read_exact(&count, 4, input);
#ifdef X86
    FILE *code = fopen(argv[2], "rb");
    if (!code) fail("code");
    if (fseek(code, 0, SEEK_END)) fail("code seek");
    long length = ftell(code);
    if (length <= 0 || length % SLOT) { errno = EINVAL; fail("code length"); }
    rewind(code);
    void *instructions = mapping(CODE, length, PROT_READ | PROT_WRITE);
    read_exact(instructions, length, code);
    fclose(code);
    if (mprotect(instructions, length, PROT_READ | PROT_EXEC)) fail("code protection");
#else
    static CPU cpu;
    static uint64_t stack[8192];
#endif
    fenv_t environment;
    if (fegetenv(&environment)) fail("floating point environment");
    for (uint32_t trial = 0; trial < count; ++trial) {
        uint32_t index, seed;
        State state;
        read_exact(&index, 4, input);
        read_exact(&state, sizeof state, input);
        read_exact(&seed, 4, input);
#ifdef X86
        if ((uint64_t)index * SLOT >= (uint64_t)length) { errno = EINVAL; fail("code index"); }
#else
        if (index >= fuzz_n) { errno = EINVAL; fail("function index"); }
#endif
        memset(reference, 0, SIZE);
        uint32_t random = seed | 1;
        for (unsigned i = SIZE / 2 - 2048; i < SIZE / 2 + 2048; ++i) {
            random ^= random << 13; random ^= random >> 17; random ^= random << 5;
            reference[i] = random;
        }
        memcpy(buffer, reference, SIZE);
        fesetenv(&environment);
        fesetround(FE_TONEAREST);
#if defined(__x86_64__)
        unsigned mxcsr = 0x1f80;
        __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
#endif
        volatile uint32_t status = 0;
        int signal = sigsetjmp(recovery, 1);
        if (signal) { status = signal; memset(&state, 0, sizeof state); }
        else {
            active = 1;
#ifdef X86
            run_snippet(&state, (void*)(CODE + (uint64_t)index * SLOT));
#else
            memset(&cpu, 0, sizeof cpu);
            memcpy(&cpu.rax, state.g, sizeof state.g);
            memcpy(cpu.xmm, state.x, sizeof state.x);
            cpu.mxcsr = 0x1f80;
            cpu.rsp = (uintptr_t)(stack + 8192 - 8);
            *(uint64_t*)cpu.rsp = 0x1234;
            fuzz_flags = state.flags;
            if (!fuzz_fns[index]) trap();
            fuzz_fns[index](&cpu);
            memcpy(state.g, &cpu.rax, sizeof state.g);
            memcpy(state.x, cpu.xmm, sizeof state.x);
            state.flags = fuzz_flags;
#endif
        }
        active = 0;
        state.g[4] = 0;
        uint32_t changes = 0;
        // Compare every byte; block comparison avoids scanning unchanged bytes individually.
        for (unsigned block = 0; block < SIZE; block += 4096)
            if (memcmp(buffer + block, reference + block, 4096))
                for (unsigned j = block; j < block + 4096; ++j)
                    changes += buffer[j] != reference[j];
        write_exact((const void*)&status, 4);
        write_exact(&state, sizeof state);
        write_exact(&changes, 4);
        for (unsigned block = 0; block < SIZE; block += 4096)
            if (memcmp(buffer + block, reference + block, 4096))
                for (uint32_t j = block; j < block + 4096; ++j)
                    if (buffer[j] != reference[j]) { write_exact(&j, 4); write_exact(buffer + j, 1); }
    }
    if (fgetc(input) != EOF || ferror(input)) { errno = EINVAL; fail("trailing input"); }
    fclose(input);
    fesetenv(&environment);
    if (fflush(stdout)) fail("flush");
    return 0;
}
