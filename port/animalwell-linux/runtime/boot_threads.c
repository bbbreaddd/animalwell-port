#include "cpu.h"
#ifdef AW_BOOT_TLS
#include "boot_tls.h"
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

struct BootThread {
  pthread_t thread;
  pthread_mutex_t mutex;
  pthread_cond_t ready;
  uint64_t entry, argument;
  uint32_t id;
  atomic_uint references;
};
static void release_thread(struct BootThread *thread) {
  if (atomic_fetch_sub(&thread->references, 1) == 1) {
    pthread_cond_destroy(&thread->ready);
    pthread_mutex_destroy(&thread->mutex);
    free(thread);
  }
}
static void *thread_main(void *argument) {
  struct BootThread *thread = argument;
  uint64_t *stack = calloc(1, 2 * 1024 * 1024);
  if (!stack) {
    fprintf(stderr, "Guest thread stack allocation failed\n");
    exit(3);
  }
  CPU c = {0};
  c.rcx = thread->argument;
  c.rsp = (uintptr_t)stack + 2 * 1024 * 1024 - 40;
  c.stack_lo = (uintptr_t)stack;
  c.stack_hi = (uintptr_t)stack + 2 * 1024 * 1024;
  c.mxcsr = 0x1f80;
  c.fcw=0x37f;
#ifdef AW_BOOT_TLS
  void* tls=aw_tls_attach(&c,c.stack_lo,c.stack_hi);
  if(!tls){fprintf(stderr,"Cannot initialize guest TLS\n");exit(3);}
#endif
  pthread_mutex_lock(&thread->mutex);
  thread->id = (uint32_t)syscall(SYS_gettid);
  pthread_cond_signal(&thread->ready);
  pthread_mutex_unlock(&thread->mutex);
  uint64_t entry = thread->entry;
  call_ind_slow(&c, entry);
#ifdef AW_BOOT_TLS
  aw_tls_detach(tls);
#endif
  free(stack);
  release_thread(thread);
  return (void *)(uintptr_t)(uint32_t)c.rax;
}
void F_14011f080(CPU *c) {
  if (rd32(c->rsp + 40) != 0) {
    fprintf(stderr, "Suspended guest thread creation is unsupported\n");
    exit(3);
  }
  struct BootThread *thread = calloc(1, sizeof(*thread));
  if (!thread) {
    fprintf(stderr, "Thread allocation failed\n");
    exit(3);
  }
  atomic_init(&thread->references, 2);
  thread->entry = c->r8;
  thread->argument = c->r9;
  pthread_mutex_init(&thread->mutex, NULL);
  pthread_cond_init(&thread->ready, NULL);
  pthread_mutex_lock(&thread->mutex);
  int result = pthread_create(&thread->thread, NULL, thread_main, thread);
  if (result) {
    fprintf(stderr, "pthread_create failed: %d\n", result);
    exit(3);
  }
  while (!thread->id)
    pthread_cond_wait(&thread->ready, &thread->mutex);
  pthread_mutex_unlock(&thread->mutex);
  uint64_t idptr = rd64(c->rsp + 48);
  if (idptr)
    wr32(idptr, thread->id);
  c->rax = (uintptr_t)thread;
  c->rsp += 8;
}
void F_140105df0(CPU *c) {
  struct BootThread *thread = (void *)(uintptr_t)rd64(c->rcx);
  void *result = NULL;
  int status = pthread_join(thread->thread, &result);
  if (!status) {
    if (c->rdx)
      wr32(c->rdx, (uint32_t)(uintptr_t)result);
    release_thread(thread);
  }
  c->rax = status ? 4 : 0;
  c->rsp += 8;
}
void F_140105e60(CPU *c) {
  c->rax = (uint32_t)syscall(SYS_gettid);
  c->rsp += 8;
}
// Native pthreads own thread teardown; the Windows CRT exit registry is unused.
void F_140105d10(CPU *c) { c->rsp += 8; }
void F_140104e50(CPU *c) {
  free((void *)(uintptr_t)c->rcx);
  c->rsp += 8;
}

void F_140105dd0(CPU *c) {
  struct BootThread *thread = (void *)(uintptr_t)rd64(c->rcx);
  int status = pthread_detach(thread->thread);
  if (!status) release_thread(thread);
  c->rax = status ? 4 : 0;
  c->rsp += 8;
}
