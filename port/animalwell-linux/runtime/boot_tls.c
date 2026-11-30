#include "boot_tls.h"
#include "cpu.h"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#define IMAGE_BASE UINT64_C(0x140000000)
#define GLOBAL_EPOCH UINT64_C(0x1420daa5c)
#define TLS_EPOCH_OFFSET 4
struct ThreadTls {
  _Alignas(16) unsigned char teb[0x2000];
  uint64_t slots[64];
  unsigned char *data;
  CPU *cpu;
};
static pthread_mutex_t guard_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t guard_changed = PTHREAD_COND_INITIALIZER;

static int inside(uint64_t address, uint64_t bytes, uint64_t image_size) {
  return address >= IMAGE_BASE && address - IMAGE_BASE <= image_size &&
         bytes <= image_size - (address - IMAGE_BASE);
}
void *aw_tls_attach(CPU *cpu, uint64_t stack_lo, uint64_t stack_hi) {
  if (!cpu || cpu->gsbase || stack_lo >= stack_hi) {
    fprintf(stderr, "Invalid guest TLS attachment\n");
    return NULL;
  }
  unsigned char resident;
  if (mincore((void *)(uintptr_t)IMAGE_BASE, 4096, &resident)) {
    fprintf(stderr, "Guest TLS requires a mapped PE image\n");
    return NULL;
  }
  uint32_t pe = rd32(IMAGE_BASE + 0x3c);
  if (rd16(IMAGE_BASE) != 0x5a4d || pe > 4096 - 0xd8 ||
      rd32(IMAGE_BASE + pe) != 0x4550 || rd16(IMAGE_BASE + pe + 24) != 0x20b) {
    fprintf(stderr, "Invalid guest PE TLS headers\n");
    return NULL;
  }
  uint64_t image_size = rd32(IMAGE_BASE + pe + 0x50);
  uint32_t tls_rva = rd32(IMAGE_BASE + pe + 0xd0),
           tls_size = rd32(IMAGE_BASE + pe + 0xd4);
  if (tls_size < 40 || !inside(IMAGE_BASE + tls_rva, 40, image_size)) {
    fprintf(stderr, "Invalid guest TLS directory\n");
    return NULL;
  }
  uint64_t directory = IMAGE_BASE + tls_rva, start = rd64(directory),
           end = rd64(directory + 8), index_address = rd64(directory + 16);
  uint32_t zero_fill = rd32(directory + 32);
  if (end < start || end - start > 1024 * 1024 || zero_fill > 1024 * 1024 ||
      !inside(start, end - start, image_size) ||
      !inside(index_address, 4, image_size)) {
    fprintf(stderr, "Invalid guest TLS template bounds\n");
    return NULL;
  }
  uint32_t index = rd32(index_address);
  size_t bytes = (size_t)(end - start) + zero_fill;
  if (index >= 64 || bytes < TLS_EPOCH_OFFSET + 4) {
    fprintf(stderr, "Unsupported guest TLS slot or epoch layout\n");
    return NULL;
  }
  struct ThreadTls *tls = calloc(1, sizeof(*tls));
  if (!tls) {
    fprintf(stderr, "Guest TEB allocation failed\n");
    return NULL;
  }
  tls->data = calloc(1, bytes);
  if (!tls->data) {
    free(tls);
    fprintf(stderr, "Guest TLS data allocation failed\n");
    return NULL;
  }
  memcpy(tls->data, (const void *)(uintptr_t)start, (size_t)(end - start));
  tls->slots[index] = (uintptr_t)tls->data;
  tls->cpu = cpu;
  uint64_t teb = (uintptr_t)tls->teb;
  wr64(teb + 0x08, stack_hi);
  wr64(teb + 0x10, stack_lo);
  wr64(teb + 0x30, teb);
  wr64(teb + 0x40, (uint64_t)getpid());
  wr64(teb + 0x48, (uint64_t)syscall(SYS_gettid));
  wr64(teb + 0x58, (uintptr_t)tls->slots);
  cpu->gsbase = teb;
  return tls;
}
void aw_tls_detach(void *allocation) {
  struct ThreadTls *tls = allocation;
  if (!tls)
    return;
  if (tls->cpu && tls->cpu->gsbase == (uintptr_t)tls->teb)
    tls->cpu->gsbase = 0;
  free(tls->data);
  free(tls);
}
static uint64_t thread_epoch(CPU *cpu) {
  if (!cpu->gsbase) {
    fprintf(stderr, "Guest static guard requires attached TLS\n");
    exit(3);
  }
  uint64_t vector = rd64(cpu->gsbase + 0x58);
  uint32_t index = rd32(UINT64_C(0x142da43b4));
  if (index >= 64) {
    fprintf(stderr, "Invalid guest static TLS index\n");
    exit(3);
  }
  uint64_t data = rd64(vector + index * 8);
  if (!data) {
    fprintf(stderr, "Guest static TLS slot is empty\n");
    exit(3);
  }
  return data + TLS_EPOCH_OFFSET;
}
void F_140114730(CPU *cpu) {
  uint64_t epoch = thread_epoch(cpu), guard = cpu->rcx;
  pthread_mutex_lock(&guard_mutex);
  for (;;) {
    int32_t value = (int32_t)rd32(guard);
    if (value == 0) {
      wr32(guard, UINT32_MAX);
      break;
    }
    if (value != -1) {
      wr32(epoch, rd32(GLOBAL_EPOCH));
      break;
    }
    pthread_cond_wait(&guard_changed, &guard_mutex);
  }
  pthread_mutex_unlock(&guard_mutex);
  cpu->rsp += 8;
}
void F_1401147a0(CPU *cpu) {
  uint64_t epoch = thread_epoch(cpu), guard = cpu->rcx;
  pthread_mutex_lock(&guard_mutex);
  uint32_t next = rd32(GLOBAL_EPOCH) + 1;
  wr32(GLOBAL_EPOCH, next);
  wr32(guard, next);
  wr32(epoch, next);
  pthread_cond_broadcast(&guard_changed);
  pthread_mutex_unlock(&guard_mutex);
  cpu->rsp += 8;
}
void aw_tls_guard_abort(CPU *cpu) {
  thread_epoch(cpu);
  pthread_mutex_lock(&guard_mutex);
  wr32(cpu->rcx, 0);
  pthread_cond_broadcast(&guard_changed);
  pthread_mutex_unlock(&guard_mutex);
  cpu->rsp += 8;
}
