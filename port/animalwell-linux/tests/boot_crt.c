#include "cpu.h"
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define DECLARE(address) void F_##address(CPU *);
DECLARE(1401217b0) DECLARE(140122a90) DECLARE(140122dc0)
DECLARE(14012309c) DECLARE(140123ef0) DECLARE(140124060)
DECLARE(140124590) DECLARE(140124b50) DECLARE(1401261f0)
DECLARE(140127520) DECLARE(1401285b0) DECLARE(140128670)
DECLARE(140128770) DECLARE(140128b40) DECLARE(140128b80)
DECLARE(140128ba0) DECLARE(140123070) DECLARE(1401234d0)
DECLARE(140123770) DECLARE(140129000) DECLARE(1401270c0) DECLARE(140105500)
DECLARE(140117610) DECLARE(14011786c)
DECLARE(14011f080) DECLARE(140105dd0) DECLARE(140105df0)
static int nested_sort_done;
struct Worker { pthread_mutex_t mutex; pthread_cond_t condition; int release, done; };
void call_ind_slow(CPU *c, uint64_t target) {
  assert(c->rsp % 16 == 8);
  if (target == 3) {
    struct Worker *worker = (void *)(uintptr_t)c->rcx;
    pthread_mutex_lock(&worker->mutex);
    while (!worker->release) pthread_cond_wait(&worker->condition, &worker->mutex);
    worker->done = 1; pthread_cond_signal(&worker->condition);
    pthread_mutex_unlock(&worker->mutex); c->rax = 73;
  } else {
    assert(target == 1 || target == 2);
    if (target == 1 && !nested_sort_done) {
      nested_sort_done = 1;
      int values[] = {3, 1, 2};
      CPU nested = *c;
      nested.rcx = (uintptr_t)values;
      nested.rdx = 3;
      nested.r8 = sizeof(int);
      nested.r9 = 2;
      F_1401270c0(&nested);
      assert(values[0] == 1 && values[1] == 2 && values[2] == 3);
    }
    int left = *(const int *)(uintptr_t)c->rcx;
    int right = *(const int *)(uintptr_t)c->rdx;
    c->rax = (uint32_t)((left > right) - (left < right));
    c->rbx = 0;
  }
  c->rsp += 8;
}
static void call(CPU *c, void (*function)(CPU *)) {
  uint64_t stack = c->rsp; c->rbx = 0x123456789abcdef0ull;
  function(c); assert(c->rsp == stack + 8); assert(c->rbx == 0x123456789abcdef0ull); c->rsp = stack;
}
int main(void) {
  uint64_t stack[4096] = {0}; CPU c = {0};
  c.stack_lo = (uintptr_t)stack; c.stack_hi = (uintptr_t)(stack + 4096);
  c.rsp = ((uintptr_t)(stack + 4096) & ~15ull) - 168;
  c.xmm[0].f[0] = 1; call(&c,F_1401217b0); assert(fabsf(c.xmm[0].f[0] - 0.78539816339f) < 1e-7f);
  c.xmm[0].d[0] = -3; call(&c,F_140122a90); assert(c.xmm[0].d[0] == .125);
  c.xmm[0].f[0] = 4; call(&c,F_140122dc0); assert(c.xmm[0].f[0] == 16);
  c.xmm[0].d[0] = -.25; call(&c,F_14012309c); assert(c.xmm[0].d[0] == -1);
  c.xmm[0].d[0] = -0.0; call(&c,F_14012309c); assert(signbit(c.xmm[0].d[0]));
  c.xmm[0].d[0] = .75; c.rdx = (uint32_t)-3; call(&c,F_140123ef0); assert(c.xmm[0].d[0] == .09375);
  c.xmm[0].d[0] = 1; call(&c,F_140124060); assert(c.xmm[0].d[0] == 0);
  c.xmm[0].d[0] = 100; call(&c,F_140124590); assert(c.xmm[0].d[0] == 2);
  c.xmm[0].d[0] = 2; c.xmm[1].d[0] = 3; call(&c,F_140124b50); assert(c.xmm[0].d[0] == 8);
  c.xmm[0].f[0] = -2; c.xmm[1].f[0] = 3; call(&c,F_1401261f0); assert(c.xmm[0].f[0] == -8);
  c.xmm[0].f[0] = -2; c.xmm[1].f[0] = .5; call(&c,F_1401261f0); assert(isnan(c.xmm[0].f[0]));
  c.rcx = 0; c.rdx = 16; call(&c,F_140127520); assert(c.rax); memset((void *)(uintptr_t)c.rax,0x5a,16);
  c.rcx = c.rax; c.rdx = 128; call(&c,F_140127520); assert(c.rax);
  for(int i=0;i<16;++i) assert(((unsigned char *)(uintptr_t)c.rax)[i] == 0x5a);
  c.rcx = c.rax; c.rdx = 0; call(&c,F_140127520); assert(!c.rax);
  uint16_t text[] = {0x41,0xd83d,0xde00,0}; uint16_t copied[6] = {0xffff,0,0,0,0,0xffff};
  c.rcx = (uintptr_t)text; call(&c,F_140128ba0); assert(c.rax == 3);
  c.rcx = (uintptr_t)(copied+1); c.rdx = (uintptr_t)text; call(&c,F_140128b80); assert(c.rax == (uintptr_t)(copied+1)); assert(copied[0]==0xffff && copied[5]==0xffff);
  c.rcx = (uintptr_t)text; c.rdx = (uintptr_t)(copied+1); call(&c,F_140128b40); assert(!c.rax);
  copied[1] = 0x42; call(&c,F_140128b40); assert((int32_t)c.rax == -1);
  c.rcx = (uintptr_t)"abc"; call(&c,F_1401285b0); assert(c.rax == 3);
  c.rdx = (uintptr_t)"abd"; c.r8 = 2; call(&c,F_140128670); assert(!c.rax);
  char *end = NULL; c.rcx = (uintptr_t)"2147483648!"; c.rdx = (uintptr_t)&end; c.r8 = 10; errno=0; call(&c,F_140128770); assert(c.rax == INT32_MAX && errno == ERANGE && *end=='!');
  const uint16_t lever_text[] = {'O', 'n', 0};
  uint16_t lever_buffer[130];
  memset(lever_buffer, 0xff, sizeof(lever_buffer));
  c.rcx = (uintptr_t)(lever_buffer + 1);
  c.rdx = (uintptr_t)lever_text;
  c.r8 = 128;
  c.r9 = 0xe; // The guest call does not pass a fourth argument.
  call(&c,F_140129000);
  assert(c.rax == (uintptr_t)(lever_buffer + 1));
  assert(lever_buffer[0] == 0xffff && lever_buffer[129] == 0xffff);
  assert(lever_buffer[1] == 'O' && lever_buffer[2] == 'n');
  for (size_t i = 3; i < 129; ++i)
    assert(lever_buffer[i] == 0);
  lever_buffer[2] = 0xffff;
  c.r8 = 1;
  call(&c,F_140129000);
  assert(lever_buffer[1] == 'O' && lever_buffer[2] == 0xffff);
  c.rcx = c.rdx = c.r8 = 0;
  call(&c,F_140129000);
  assert(c.rax == 0);
  int values[] = {7, 2, -1, 2, 0};
  const int sorted[] = {-1, 0, 2, 2, 7};
  c.rcx = (uintptr_t)values;
  c.rdx = 5;
  c.r8 = sizeof(int);
  c.r9 = 1;
  call(&c, F_1401270c0);
  assert(nested_sort_done && !memcmp(values, sorted, sizeof(values)));
  c.rcx = c.rdx = 0;
  call(&c, F_1401270c0);
  c.rdx = 1;
  errno = 0;
  call(&c, F_1401270c0);
  assert(errno == EINVAL);
  FILE *file = tmpfile(); assert(file); assert(fwrite("abcd",1,4,file)==4);
  c.rcx=(uintptr_t)file;c.rdx=0;c.r8=SEEK_SET;call(&c,F_140123770);assert(!c.rax);
  char content[4];c.rcx=(uintptr_t)content;c.rdx=1;c.r8=4;c.r9=(uintptr_t)file;call(&c,F_1401234d0);assert(c.rax==4 && !memcmp(content,"abcd",4));
  c.rcx=(uintptr_t)content;c.rdx=2;c.r8=1;c.r9=(uintptr_t)file;call(&c,F_1401234d0);assert(c.rax==0 && feof(file));
  c.rcx=(uintptr_t)file;c.rdx=(uint32_t)-2;c.r8=SEEK_END;call(&c,F_140123770);assert(!c.rax);
  c.rcx=(uintptr_t)content;c.rdx=1;c.r8=2;c.r9=(uintptr_t)file;call(&c,F_1401234d0);assert(c.rax==2 && !memcmp(content,"cd",2));
  c.rcx=(uintptr_t)file;call(&c,F_140123070);assert(!c.rax);
  pid_t child=fork();assert(child>=0);if(!child)F_140105500(&c);int status;assert(waitpid(child,&status,0)==child);assert(WIFEXITED(status)&&WEXITSTATUS(status)==3);
  uint16_t format[] = {'%','s','/','%','s',0}, left[]={'a',0}, right[]={'b',0}, wide_output[16];
  uint64_t arguments[]={(uintptr_t)left,(uintptr_t)right};
  wr64(c.rsp+48,(uintptr_t)arguments);c.rcx=0x24;c.rdx=(uintptr_t)wide_output;c.r8=16;c.r9=(uintptr_t)format;call(&c,F_140117610);
  assert(c.rax==3 && wide_output[0]=='a' && wide_output[1]=='/' && wide_output[2]=='b' && !wide_output[3]);
  char narrow_output[16];arguments[0]=42;c.rcx=0x25;c.rdx=(uintptr_t)narrow_output;c.r8=SIZE_MAX;c.r9=(uintptr_t)"%02d";call(&c,F_14011786c);assert(c.rax==2 && !strcmp(narrow_output,"42"));
  struct Worker worker={PTHREAD_MUTEX_INITIALIZER,PTHREAD_COND_INITIALIZER,0,0};
  c.r8=3;c.r9=(uintptr_t)&worker;wr32(c.rsp+40,0);wr64(c.rsp+48,0);call(&c,F_14011f080);uint64_t handle=c.rax;c.rcx=(uintptr_t)&handle;call(&c,F_140105dd0);assert(!c.rax);
  pthread_mutex_lock(&worker.mutex);worker.release=1;pthread_cond_signal(&worker.condition);while(!worker.done)pthread_cond_wait(&worker.condition,&worker.mutex);pthread_mutex_unlock(&worker.mutex);
  pthread_cond_destroy(&worker.condition);pthread_mutex_destroy(&worker.mutex);
  puts("PASS: CRT math, UTF-16, reallocation, bounded UTF-16 copies, file I/O, detached thread ownership and fatal diagnostics");
}
