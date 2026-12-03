#include "x86_semantics.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
static uint32_t random_state = 0x837e1942;
static uint32_t random_bits(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
static void equal(const void *expected, const void *actual, size_t size, const char *operation) {
    ++checks;
    if (memcmp(expected, actual, size)) {
        fprintf(stderr, "%s differs at comparison %u\n", operation, checks);
        exit(1);
    }
}
static void floating_point(void) {
    static const uint32_t fbits[] = {0,0x80000000,1,0x80000001,0x3f800000,0xbf800000,
        0x3f000000,0x7f7fffff,0xff7fffff,0x7f800000,0xff800000,0x7fc12345,0xffc6789a,0x7f812345,0xff86789a};
    static const uint64_t dbits[] = {0,UINT64_C(0x8000000000000000),1,UINT64_C(0x8000000000000001),
        UINT64_C(0x3ff0000000000000),UINT64_C(0xbff0000000000000),UINT64_C(0x3fe0000000000000),
        UINT64_C(0x7fefffffffffffff),UINT64_C(0xffefffffffffffff),UINT64_C(0x7ff0000000000000),
        UINT64_C(0xfff0000000000000),UINT64_C(0x7ff8123456789abc),UINT64_C(0xfff8abcdef123456),
        UINT64_C(0x7ff0123456789abc),UINT64_C(0xfff0abcdef123456)};
    for (unsigned i=0; i<15; ++i) {
        float a; double da;
        memcpy(&a, &fbits[i], 4); memcpy(&da, &dbits[i], 8);
        float square; double dsquare;
        __asm__ volatile("sqrtss %1, %0" : "=x"(square) : "x"(a));
        __asm__ volatile("sqrtsd %1, %0" : "=x"(dsquare) : "x"(da));
        float actual = aw_x86_sqrtf(a); double dactual = aw_x86_sqrt(da);
        equal(&square, &actual, 4, "sqrtss"); equal(&dsquare, &dactual, 8, "sqrtsd");
        for (unsigned j=0; j<15; ++j) {
            float b; double db;
            memcpy(&b, &fbits[j], 4); memcpy(&db, &dbits[j], 8);
            for (unsigned op=0; op<4; ++op) {
                float expected = a; double dexpected = da;
                switch (op) {
#define OP(n, instruction) case n: \
    __asm__ volatile(instruction "ss %1, %0" : "+x"(expected) : "x"(b)); \
    __asm__ volatile(instruction "sd %1, %0" : "+x"(dexpected) : "x"(db)); break
                    OP(0,"add"); OP(1,"sub"); OP(2,"mul"); OP(3,"div");
#undef OP
                }
                actual = aw_x86_binaryf(a, b, "+-*/"[op]);
                dactual = aw_x86_binary(da, db, "+-*/"[op]);
                equal(&expected, &actual, 4, "scalar float arithmetic");
                equal(&dexpected, &dactual, 8, "scalar double arithmetic");
            }
        }
    }
}
static void aes(void) {
    for (unsigned trial=0; trial<1000; ++trial) {
        XMM a, key;
        for (unsigned lane=0; lane<4; ++lane) { a.u[lane] = random_bits(); key.u[lane] = random_bits(); }
        if (trial % 3 == 0) key = a;
        XMM expected, actual;
        __asm__ volatile("aesimc %1, %0" : "=x"(expected.vq) : "x"(a.vq));
        actual = aw_x86_aesimc(a); equal(&expected, &actual, 16, "aesimc");
        expected = a;
        __asm__ volatile("aesdec %1, %0" : "+x"(expected.vq) : "x"(key.vq));
        actual = aw_x86_aesdec(a, key, 0); equal(&expected, &actual, 16, "aesdec");
        expected = a;
        __asm__ volatile("aesdeclast %1, %0" : "+x"(expected.vq) : "x"(key.vq));
        actual = aw_x86_aesdec(a, key, 1); equal(&expected, &actual, 16, "aesdeclast");
    }
}
static void strings(void) {
    for (unsigned alen=0; alen<=8; ++alen)
        for (unsigned blen=0; blen<=8; ++blen)
            for (unsigned start=0; start<8; ++start)
                for (unsigned variant=0; variant<3; ++variant) {
                    XMM a = {0}, b = {0};
                    for (unsigned i=0; i<alen; ++i) a.w[i] = (uint16_t)(1 + i % 3);
                    for (unsigned i=0; i<blen; ++i) b.w[i] = (uint16_t)(1 + random_bits() % 3);
                    for (unsigned i=0; i<alen && start+i<blen; ++i) b.w[start+i] = a.w[i];
                    if (variant == 1 && start<blen) b.w[start] ^= 4;
                    if (variant == 2) for (unsigned i=0; i<8; ++i) { a.w[i] = i<alen ? 1 : 0; b.w[i] = i<blen ? 1 : 0; }
                    unsigned index;
                    uint8_t cf, zf, sf, of, pf;
                    __asm__ volatile("pcmpistri $13, %7, %6; setc %1; setz %2; sets %3; seto %4; setp %5"
                        : "=c"(index), "=qm"(cf), "=qm"(zf), "=qm"(sf), "=qm"(of), "=qm"(pf)
                        : "x"(a.vq), "x"(b.vq) : "cc");
                    AWStringResult expected = {index, cf | ((unsigned)zf<<6) | ((unsigned)sf<<7) | ((unsigned)of<<11) | ((unsigned)pf<<2)};
                    AWStringResult actual = aw_x86_pcmpistri_words(a, b);
                    equal(&expected, &actual, sizeof actual, "pcmpistri 0x0d");
                }
}
int main(void) {
    unsigned mxcsr = 0x1f80;
    __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr));
    floating_point(); aes(); strings();
    printf("PASS %u x86 semantic helper comparisons\n", checks);
}
