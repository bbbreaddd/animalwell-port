#include "cpu.h"
#include "funcs.h"
#include "game_platform.hpp"
#include "boot_tls.h"
#include "game_renderer.hpp"
#include "vorbis_stream.h"
#include "handheld_profile.hpp"
#include "frame_clock.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

void (**rt_fast_tab)(CPU *);
uint64_t rt_fast_lo, rt_fast_n;
void F_140116d10(CPU *c) {
  c->rax = (uintptr_t)memset((void *)(uintptr_t)c->rcx, (int)c->rdx, c->r8);
  c->rsp += 8;
}
void F_140116660(CPU *c) {
  c->rax = (uintptr_t)memmove((void *)(uintptr_t)c->rcx,
                              (const void *)(uintptr_t)c->rdx, c->r8);
  c->rsp += 8;
}
void F_140104e10(CPU *c) {
  c->rax = (uintptr_t)malloc(c->rcx);
  if (!c->rax) {
    fprintf(stderr, "Native operator new allocation failed\n");
    exit(3);
  }
  c->rsp += 8;
}
extern uintptr_t aw_boot_decrypt(unsigned, const uint8_t *);
void F_140001650(CPU *c) {
  if (c->rcx >= 676) {
    fprintf(stderr, "Invalid asset id %llu\n", (unsigned long long)c->rcx);
    exit(3);
  }
  c->rax =
      aw_boot_decrypt((unsigned)c->rcx, (const uint8_t *)(uintptr_t)c->rdx);
  c->rsp += 8;
}
void call_ind_slow(CPU *c, uint64_t target) {
  if (target == 0x14013acd0ull) {
    call_ind_slow(c, c->rax);
    return;
  }
  struct BootFunction {
    uint64_t address;
    gfn function;
  };
  extern const struct BootFunction boot_functions[];
  extern const size_t boot_function_count;
  size_t lower = 0, upper = boot_function_count;
  while (lower < upper) {
    size_t middle = lower + (upper - lower) / 2;
    if (boot_functions[middle].address == target) {
      boot_functions[middle].function(c);
      return;
    }
    if (boot_functions[middle].address < target)
      lower = middle + 1;
    else
      upper = middle;
  }
  if (target == 0x102b0 || target == 0x10038) {
    c->rax = (uintptr_t)malloc(c->rcx);
    if (!c->rax) {
      fprintf(stderr, "Guest allocation failed\n");
      exit(3);
    }
    c->rsp += 8;
    return;
  }
  if (target == 0x102b8 || target == 0x10040) {
    aw_audio_free((void *)(uintptr_t)c->rcx);
    c->rsp += 8;
    return;
  }
  if (target == 0x102c0) {
    F_1400015d0(c);
    return;
  }
  if (target == 0x102c8) {
    F_140001650(c);
    return;
  }
  if (target >= 0x10000 && target < 0x102d0) {
    size_t offset = target - 0x10000;
    if (aw_platform_call(c, offset) || aw_render_call(c, offset)) {
      c->rsp += 8;
      return;
    }
    switch (offset) {
    case 0x160:
    case 0x170:
    case 0x240:
    case 0x248:
    case 0x250:
    case 0x270:
    case 0x278:
    case 0x280:
    case 0x288:
      c->rsp += 8;
      return;
    }
  }
  if (target >= 0x10000 && target < 0x102d0) {
    fprintf(
        stderr,
        "Unimplemented platform context callback +%#llx return_address=%#llx\n",
        (unsigned long long)(target - 0x10000),
        (unsigned long long)rd64(c->rsp));
    exit(3);
  }
  fprintf(stderr,
          "Unresolved platform call target=%#llx return_address=%#llx "
          "last_function=%#llx\n",
          (unsigned long long)target, (unsigned long long)rd64(c->rsp),
          (unsigned long long)c->fn);
  exit(3);
}
void bad_insn(CPU *c, uint64_t address, const char *what) {
  (void)c;
  fprintf(stderr, "Unsupported instruction at %#llx: %s\n",
          (unsigned long long)address, what);
  exit(3);
}
void bad_jump(CPU *c, uint64_t target, uint64_t from) {
  (void)c;
  fprintf(stderr, "Unresolved jump %#llx from %#llx\n",
          (unsigned long long)target, (unsigned long long)from);
  exit(3);
}
void missing_func(CPU *c, uint64_t target, uint64_t from) {
  bad_jump(c, target, from);
}
double sse_round(CPU *c, double value) {
  switch ((c->mxcsr >> 13) & 3) {
  case 0:
    return nearbyint(value);
  case 1:
    return floor(value);
  case 2:
    return ceil(value);
  default:
    return trunc(value);
  }
}
static uint64_t exit_callbacks[64];
static size_t exit_callback_count;
static double monotonic_seconds(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return now.tv_sec + now.tv_nsec / 1e9;
}
static double main_cpu_seconds(void) {
  struct timespec now;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
  return now.tv_sec + now.tv_nsec / 1e9;
}
void F_140104ef0(CPU* c){
  if(exit_callback_count==64){fprintf(stderr,"Too many guest exit callbacks\n");exit(3);}
  exit_callbacks[exit_callback_count++]=c->rcx;c->rax=0;c->rsp+=8;
}
// The graphics menu cycles the same effect level read by the scene renderer.
static uint64_t graphics_quality_address(void) {
  uint64_t scene = rd64(0x142d285f8ull);
  return scene ? scene + 0x75459 : 0;
}
static void apply_graphics_quality(void) {
  int quality = aw_graphics_quality();
  if (quality >= 0) {
    uint64_t address = graphics_quality_address();
    if (address)
      wr8(address, (uint8_t)quality);
  }
}
void __real_F_14001e2f0(CPU *);
void __wrap_F_14001e2f0(CPU *c) {
  apply_graphics_quality();
  __real_F_14001e2f0(c);
  if (aw_graphics_quality() >= 0)
    aw_set_graphics_quality(rd8(graphics_quality_address()));
}
void __real_F_14001e320(CPU *);
void __wrap_F_14001e320(CPU *c) {
  apply_graphics_quality();
  __real_F_14001e320(c);
  if (aw_graphics_quality() >= 0)
    aw_set_graphics_quality(rd8(graphics_quality_address()));
}
void __real_F_14001e350(CPU *);
void __wrap_F_14001e350(CPU *c) {
  __real_F_14001e350(c);
  int quality = aw_graphics_quality();
  if (quality >= 0)
    c->rax = (uint32_t)quality;
}
void aw_boot_run(void *context, unsigned frames) {
  uint64_t *stack = calloc(1, 2 * 1024 * 1024);
  if (!stack) {
    fprintf(stderr, "Guest stack allocation failed\n");
    exit(3);
  }
  CPU c = {0};
  c.rcx = (uintptr_t)context;
  c.rsp = (uintptr_t)stack + 2 * 1024 * 1024 - 40;
  c.stack_lo = (uintptr_t)stack;
  c.stack_hi = (uintptr_t)stack + 2 * 1024 * 1024;
  c.mxcsr = 0x1f80;
  c.fcw=0x37f;
  void* tls=aw_tls_attach(&c,c.stack_lo,c.stack_hi);
  if(!tls){fprintf(stderr,"Cannot initialize guest TLS\n");exit(3);}
  fprintf(stderr, "Calling translated setupGame with native asset and "
                  "allocation callbacks\n");
  gfn initializers[]={F_1400026b0,F_1400118a0,F_1400178e0,F_1400620e0};
  for(size_t i=0;i<sizeof(initializers)/sizeof(initializers[0]);++i){c.rsp=(uintptr_t)stack+2*1024*1024-40;initializers[i](&c);}
  c.rcx=(uintptr_t)context;c.rsp=(uintptr_t)stack+2*1024*1024-40;
  F_14001bab0(&c);
  fprintf(stderr, "Translated setupGame returned; game state=%#llx\n",
          (unsigned long long)rd64((uintptr_t)context + 0xb01c08));
  struct timespec deadline;
  clock_gettime(CLOCK_MONOTONIC, &deadline);
  unsigned render_fps = 60;
  if (getenv("AW_RENDER_FPS")) {
    const char *value = getenv("AW_RENDER_FPS");
    char *end;
    unsigned long requested = strtoul(value, &end, 10);
    if (!*value || *end || requested < 30 || requested > 60) {
      fprintf(stderr, "AW_RENDER_FPS must be between 30 and 60\n");
      exit(3);
    }
    render_fps = (unsigned)requested;
  }
  AwFrameClock frame_clock = {
      (int64_t)deadline.tv_sec * 1000000000 + deadline.tv_nsec,
      render_fps, 60 - render_fps, 0};
  const int profile = getenv("AW_PROFILE") != NULL;
  FILE *frame_times = NULL;
  if (getenv("AW_FRAME_TIMES")) {
    frame_times = fopen(getenv("AW_FRAME_TIMES"), "w");
    if (!frame_times) {
      perror("Cannot open frame timing output");
      exit(3);
    }
    fprintf(frame_times, "frame,logic_ticks,game_ticks,update_ms,present_ms,frame_ms,cpu_ms\n");
  }
  double profile_start = monotonic_seconds(), update_seconds = 0, present_seconds = 0;
  unsigned measured_frames = 0;
  unsigned logic_ticks = 0;
  double frame_start = frame_times ? monotonic_seconds() : 0;
  double cpu_start = frame_times ? main_cpu_seconds() : 0;
  double frame_update_seconds = 0;
  for (unsigned frame = 0; frames==0||frame<frames;) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    const int draw_frame = aw_frame_clock_step(&frame_clock,
        (int64_t)now.tv_sec * 1000000000 + now.tv_nsec);
    aw_renderer_set_draw_frame(draw_frame);
    double update_start = profile || frame_times ? monotonic_seconds() : 0;
    if (!aw_platform_poll())
      break;
    unsigned width, height;
    aw_renderer_dimensions(&width, &height);
    wr32((uintptr_t)context + 0x89ffa8, width);
    wr32((uintptr_t)context + 0x89ffac, height);
    c.rcx = (uintptr_t)context;
    c.rsp = (uintptr_t)stack + 2 * 1024 * 1024 - 40;
    c.xmm[0].f[0] = rdcf(0x14209b588ull);
    if (!aw_platform_call(&c, 0x78)) {
      fprintf(stderr, "Native master audio callback unavailable\n");
      exit(3);
    }
    apply_graphics_quality();
    F_14001bbb0(&c);
    ++logic_ticks;
    if (rd8((uintptr_t)context + 0x89ff6b))
      break;
    double present_start = profile || frame_times ? monotonic_seconds() : 0;
    if(draw_frame && !aw_render_call(&c,0x238)){fprintf(stderr,"Native presentation callback unavailable\n");exit(3);}
    double present_end = profile || frame_times ? monotonic_seconds() : 0;
    if (frame_times) frame_update_seconds += present_start-update_start;
    if(profile){
      update_seconds += present_start-update_start;
      present_seconds += present_end-present_start;
      if(draw_frame) ++measured_frames;
      if(draw_frame && measured_frames%60==0)
        fprintf(stderr,"AW_PROFILE frames=%u ticks=%u fps=%.2f update_ms=%.3f present_ms=%.3f\n",
                measured_frames,logic_ticks,measured_frames/(monotonic_seconds()-profile_start),
                update_seconds*1000/measured_frames,present_seconds*1000/measured_frames);
    }
    if(rd8((uintptr_t)context+0x89ff6b))break;
    if (logic_ticks == 1)
      fprintf(stderr, "First translated updateGame returned\n");
    deadline.tv_sec = frame_clock.next_tick / 1000000000;
    deadline.tv_nsec = frame_clock.next_tick % 1000000000;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    if (frame_times && draw_frame) {
      fprintf(frame_times, "%u,%u,%u,%.6f,%.6f,%.6f,%.6f\n", frame, logic_ticks,
              rd32(rd64((uintptr_t)context + 0xb01c08) + 0x93648),
              frame_update_seconds*1000,
              (present_end-present_start)*1000,
              (monotonic_seconds()-frame_start)*1000,
              (main_cpu_seconds()-cpu_start)*1000);
      frame_start = monotonic_seconds();
      cpu_start = main_cpu_seconds();
      frame_update_seconds = 0;
    }
    if(draw_frame) ++frame;
  }
  aw_renderer_set_draw_frame(1);
  if (frame_times)
    fclose(frame_times);
  while(exit_callback_count){
    uint64_t target=exit_callbacks[--exit_callback_count];
    // SDL/GLES owns teardown in place of the original Windows backend.
    if(target==0x140010ca0ull)continue;
    c.rsp=(uintptr_t)stack+2*1024*1024-40;call_ind_slow(&c,target);
  }
  aw_tls_detach(tls);
  free(stack);
}
void cpu_cpuid(CPU *c) {
  uint32_t leaf = (uint32_t)c->rax;
  c->rax = c->rbx = c->rcx = c->rdx = 0;
  // Advertise the translated baseline, not the host ARM instruction set.
  if (leaf == 0) {
    c->rax = 1;
    c->rbx = 0x756e6547;
    c->rdx = 0x49656e69;
    c->rcx = 0x6c65746e;
  } else if (leaf == 1) {
    c->rax = 0x306a9;
    c->rbx = 1u << 16;
    c->rdx = 0x07008001;
  } else if (leaf == 0x80000000u)
    c->rax = 0x80000000u;
}
void F_140104ea0(CPU *c) {
  if (c->rsp < c->stack_lo + 8 || c->rax > c->rsp - c->stack_lo - 8) {
    fprintf(stderr, "Guest stack probe exceeds allocated stack\n");
    exit(3);
  }
  c->rsp += 8;
}

void F_140124b40(CPU *c) {
  c->rax = (uintptr_t)malloc(c->rcx);
  c->rsp += 8;
}
void F_140123750(CPU *c) {
  aw_audio_free((void *)(uintptr_t)c->rcx);
  c->rsp += 8;
}
void F_1401231d0(CPU *c) {
  c->xmm[0].f[0] = fmodf(c->xmm[0].f[0], c->xmm[1].f[0]);
  c->rsp += 8;
}

void F_140121f30(CPU *c) {
  c->xmm[0].f[0] = cosf(c->xmm[0].f[0]);
  c->rsp += 8;
}
void F_140127e00(CPU *c) {
  c->xmm[0].f[0] = sinf(c->xmm[0].f[0]);
  c->rsp += 8;
}
void F_1401219b0(CPU *c) {
  c->xmm[0].d[0] = cos(c->xmm[0].d[0]);
  c->rsp += 8;
}
void F_140122430(CPU *c) {
  c->xmm[0].d[0] = exp(c->xmm[0].d[0]);
  c->rsp += 8;
}
void F_1401277b0(CPU *c) {
  c->xmm[0].d[0] = round(c->xmm[0].d[0]);
  c->rsp += 8;
}
void F_1401213b0(CPU *c) {
  c->xmm[0].f[0] = atan2f(c->xmm[0].f[0], c->xmm[1].f[0]);
  c->rsp += 8;
}
void cpu_syscall_trap(CPU *c, uint64_t address) {
  bad_insn(c, address, "Guest system call is unsupported");
}
static _Thread_local uint32_t crt_random_state=1;
void F_1401274d0(CPU* c){crt_random_state=(uint32_t)c->rcx;c->rsp+=8;}
void F_1401274f0(CPU* c){crt_random_state=crt_random_state*214013u+2531011u;c->rax=(crt_random_state>>16)&32767;c->rsp+=8;}
void F_140123150(CPU* c){c->xmm[0].f[0]=floorf(c->xmm[0].f[0]);c->rsp+=8;}

void F_140127530(CPU *c) {
  c->xmm[0].f[0] = remainderf(c->xmm[0].f[0], c->xmm[1].f[0]);
  c->rsp += 8;
}

void F_140127820(CPU *c) {
  c->xmm[0].f[0] = roundf(c->xmm[0].f[0]);
  c->rsp += 8;
}

void F_140127890(CPU *c) {
  c->xmm[0].d[0] = sin(c->xmm[0].d[0]);
  c->rsp += 8;
}

void F_140017480(CPU *c) {
  if (!aw_platform_call(c, 0x20)) {
    fprintf(stderr, "Native speech callback unavailable\n");
    exit(3);
  }
  c->rsp += 8;
}
