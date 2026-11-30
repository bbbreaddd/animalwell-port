#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>
void F_140062130(CPU *);
void F_140002500(CPU *);
void F_14011f080(CPU *);
void F_140105df0(CPU *);
void F_140105e60(CPU *);
static int failed;
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "Native ABI check failed at line %d: %s\n", __LINE__,    \
              #condition);                                                     \
      failed = 1;                                                              \
    }                                                                          \
  } while (0)
void call_ind_slow(CPU *c, uint64_t target) {
  CHECK(target == 0x200);
  CHECK(c->rsp % 16 == 8);
  wr64(c->rcx, 0x123456789abcdef0ull);
  c->rax = 42;
  c->rsp += 8;
}
int aw_test_native_adapters(const unsigned char *png, size_t png_size,
                            const unsigned char *ogg, size_t ogg_size) {
  unsigned char reader[216] = {0};
  wr64((uintptr_t)reader + 0xb8, (uintptr_t)png);
  wr64((uintptr_t)reader + 0xc0, (uintptr_t)png + png_size);
  uint64_t stack[16] = {0};
  stack[5] = 4;
  int width = -1, height = -1, channels = -1;
  CPU c = {0};
  c.rcx = (uintptr_t)reader;
  c.rdx = (uintptr_t)&width;
  c.r8 = (uintptr_t)&height;
  c.r9 = (uintptr_t)&channels;
  c.rsp = (uintptr_t)stack;
  F_140062130(&c);
  CHECK(c.rsp == (uintptr_t)stack + 8);
  CHECK(c.rax);
  CHECK(width == 1024 && height == 2048 && channels == 4);
  CHECK(rd32((uintptr_t)reader) == 1024);
  free((void *)(uintptr_t)c.rax);
  unsigned char guarded[64];
  memset(guarded, 0xa5, sizeof guarded);
  stack[5] = 1;
  stack[6] = 0x3e800000;
  c = (CPU){0};
  c.rdx = (uintptr_t)guarded + 8;
  c.r8 = (uintptr_t)ogg;
  c.r9 = ogg_size;
  c.rsp = (uintptr_t)stack;
  F_140002500(&c);
  CHECK(c.rsp == (uintptr_t)stack + 8);
  CHECK(rd32((uintptr_t)guarded + 8 + 12) == 48000);
  CHECK(rd32((uintptr_t)guarded + 8 + 8) > 0);
  CHECK(rd32((uintptr_t)guarded + 8 + 20) == 0x3e800000);
  CHECK(guarded[8 + 24] == 1);
  CHECK(guarded[8 + 18] == 0xa5 && guarded[8 + 19] == 0xa5);
  for (int i = 0; i < 8; ++i)
    CHECK(guarded[i] == 0xa5);
  for (int i = 8 + 25; i < 64; ++i)
    CHECK(guarded[i] == 0xa5);
  free((void *)(uintptr_t)rd64((uintptr_t)guarded + 8));
  uint64_t values[3] = {0};
  struct {
    uint64_t handle;
    uint32_t id;
    uint32_t padding;
  } threads[3] = {{0}};
  for (int i = 0; i < 3; ++i) {
    uint32_t id = 0;
    memset(stack, 0, sizeof stack);
    stack[6] = (uintptr_t)&id;
    c = (CPU){0};
    c.r8 = 0x200;
    c.r9 = (uintptr_t)&values[i];
    c.rsp = (uintptr_t)stack;
    F_14011f080(&c);
    CHECK(c.rsp == (uintptr_t)stack + 8);
    CHECK(id && c.rax);
    threads[i].handle = c.rax;
    threads[i].id = id;
  }
  for (int i = 0; i < 3; ++i) {
    uint32_t result = 0;
    c = (CPU){0};
    c.rcx = (uintptr_t)&threads[i];
    c.rdx = (uintptr_t)&result;
    c.rsp = (uintptr_t)stack;
    F_140105df0(&c);
    CHECK(c.rax == 0);
    CHECK(result == 42);
    CHECK(values[i] == 0x123456789abcdef0ull);
    CHECK(c.rsp == (uintptr_t)stack + 8);
  }
  c = (CPU){0};
  c.rsp = (uintptr_t)stack;
  F_140105e60(&c);
  CHECK(c.rax == (uint32_t)syscall(SYS_gettid));
  CHECK(c.rsp == (uintptr_t)stack + 8);
  return failed;
}
