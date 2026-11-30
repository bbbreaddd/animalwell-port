#define _GNU_SOURCE
#include "cpu.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLOAT_UNARY(address, operation) \
  void F_##address(CPU *c) { c->xmm[0].f[0] = operation(c->xmm[0].f[0]); c->rsp += 8; }
#define DOUBLE_UNARY(address, operation) \
  void F_##address(CPU *c) { c->xmm[0].d[0] = operation(c->xmm[0].d[0]); c->rsp += 8; }
FLOAT_UNARY(1401217b0, atanf)
DOUBLE_UNARY(140122a90, exp2)
FLOAT_UNARY(140122dc0, exp2f)
DOUBLE_UNARY(14012309c, floor)
DOUBLE_UNARY(140124060, log)
DOUBLE_UNARY(140124590, log10)
void F_140123ef0(CPU *c) {
  c->xmm[0].d[0] = ldexp(c->xmm[0].d[0], (int32_t)c->rdx);
  c->rsp += 8;
}
void F_140124b50(CPU *c) {
  c->xmm[0].d[0] = pow(c->xmm[0].d[0], c->xmm[1].d[0]); c->rsp += 8;
}
void F_1401261f0(CPU *c) {
  c->xmm[0].f[0] = powf(c->xmm[0].f[0], c->xmm[1].f[0]); c->rsp += 8;
}
void F_140127520(CPU *c) {
  if (!c->rdx) { free((void *)(uintptr_t)c->rcx); c->rax = 0; }
  else c->rax = (uintptr_t)realloc((void *)(uintptr_t)c->rcx, c->rdx);
  c->rsp += 8;
}
void F_1401285b0(CPU *c) {
  c->rax = strlen((const char *)(uintptr_t)c->rcx); c->rsp += 8;
}
void F_140128670(CPU *c) {
  c->rax = (uint32_t)strncmp((const char *)(uintptr_t)c->rcx,
                            (const char *)(uintptr_t)c->rdx, c->r8); c->rsp += 8;
}
void F_140128770(CPU *c) {
  char *end;
  long long value = strtoll((const char *)(uintptr_t)c->rcx, &end, (int)c->r8);
  if (value > INT32_MAX) { value = INT32_MAX; errno = ERANGE; }
  if (value < INT32_MIN) { value = INT32_MIN; errno = ERANGE; }
  if (c->rdx) wr64(c->rdx, (uintptr_t)end);
  c->rax = (uint32_t)(int32_t)value; c->rsp += 8;
}
void F_140128b40(CPU *c) {
  uint64_t left = c->rcx, right = c->rdx;
  uint16_t a, b;
  do { a = rd16(left); b = rd16(right); left += 2; right += 2; } while(a && a == b);
  c->rax = (uint32_t)((a > b) - (a < b)); c->rsp += 8;
}
void F_140128b80(CPU *c) {
  uint64_t destination = c->rcx, source = c->rdx;
  uint16_t unit;
  do { unit = rd16(source); wr16(destination, unit); source += 2; destination += 2; } while(unit);
  c->rax = c->rcx; c->rsp += 8;
}
void F_140128ba0(CPU *c) {
  uint64_t end = c->rcx;
  while (rd16(end)) end += 2;
  c->rax = (end - c->rcx) / 2; c->rsp += 8;
}
void F_140123070(CPU *c) {
  if (!c->rcx) { errno = EINVAL; c->rax = (uint32_t)EOF; }
  else c->rax = (uint32_t)fclose((FILE *)(uintptr_t)c->rcx);
  c->rsp += 8;
}
void F_1401234d0(CPU *c) {
  if ((!c->rcx && c->rdx && c->r8) || !c->r9 ||
      (c->rdx && c->r8 > SIZE_MAX / c->rdx)) { errno = EINVAL; c->rax = 0; }
  else c->rax = fread((void *)(uintptr_t)c->rcx, c->rdx, c->r8,
                       (FILE *)(uintptr_t)c->r9);
  c->rsp += 8;
}
void F_140123770(CPU *c) {
  if (!c->rcx) { errno = EINVAL; c->rax = UINT32_MAX; }
  else c->rax = (uint32_t)fseeko((FILE *)(uintptr_t)c->rcx,
                                (int32_t)c->rdx, (int32_t)c->r8);
  c->rsp += 8;
}
// Guest wcsncpy copies at most R8 UTF-16 code units and pads after a NUL.
void F_140129000(CPU *c) {
  uint64_t destination = c->rcx, source = c->rdx;
  uint16_t unit = 1;
  for (uint64_t i = 0; i < c->r8; ++i) {
    if (unit)
      unit = rd16(source + i * 2);
    wr16(destination + i * 2, unit);
  }
  c->rax = destination;
  c->rsp += 8;
}
struct SortContext { CPU *caller; uint64_t comparator; };
static int compare_guest(const void *left, const void *right, void *argument) {
  struct SortContext *sort = argument;
  CPU callback = *sort->caller;
  if (callback.rsp < 80 || (callback.stack_lo && callback.rsp < callback.stack_lo + 80)) {
    fprintf(stderr, "Guest sorting callback has no stack space\n"); exit(3);
  }
  callback.rsp = ((callback.rsp - 64) & ~15ull) - 8;
  uint64_t expected = callback.rsp + 8;
  wr64(callback.rsp, 0);
  callback.rcx = (uintptr_t)left; callback.rdx = (uintptr_t)right;
  call_ind_slow(&callback, sort->comparator);
  if (callback.rsp != expected) { fprintf(stderr, "Invalid sorting callback stack return\n"); exit(3); }
  return (int32_t)callback.rax;
}
void F_1401270c0(CPU *c) {
  if ((!c->rcx && c->rdx) || !c->r8 || !c->r9 || c->rdx > SIZE_MAX / c->r8) {
    errno = EINVAL;
  } else if (c->rdx > 1) {
    struct SortContext sort = {c, c->r9};
    qsort_r((void *)(uintptr_t)c->rcx, c->rdx, c->r8, compare_guest, &sort);
  }
  c->rsp += 8;
}
static _Noreturn void runtime_failure(CPU *c, const char *operation) {
  fprintf(stderr, "Native runtime %s (argument=%llu, return=%#llx)\n", operation,
          (unsigned long long)c->rcx, (unsigned long long)rd64(c->rsp));
  exit(3);
}
void F_140105500(CPU *c) { runtime_failure(c, "thread/system error"); }
void F_140105540(CPU *c) { runtime_failure(c, "C++ exception"); }
void F_140128b10(CPU *c) { runtime_failure(c, "terminate"); }
