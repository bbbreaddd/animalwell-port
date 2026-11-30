#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include <GLES3/gl31.h>
#include <SDL.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
struct Vertex {
  float xyuv[4];
  uint32_t color;
  uint32_t padding[3];
};
}
int main(int argc, char **argv) {
  if (argc != 2 || !aw_renderer_init(argv[1]))
    return 1;
  uint64_t stack[16]{};
  CPU cpu{};
  cpu.rsp = reinterpret_cast<uintptr_t>(stack);
  auto call = [&](size_t offset) {
    uint64_t before = cpu.rsp;
    require(aw_render_call(&cpu, offset), "Missing renderer callback");
    require(before == cpu.rsp, "Renderer callback modified the guest stack");
  };
  cpu.rcx = 0;
  cpu.rdx = 1;
  cpu.r8 = 1;
  cpu.r9 = 0;
  stack[8] = 15;
  call(0x158);
  uint64_t blend = cpu.rax;
  auto unkeyed = aw::read(std::filesystem::path(argv[1]) / "548.bin");
  auto keyed = aw::read(std::filesystem::path(argv[1]) / "545.bin");
  cpu.rcx = reinterpret_cast<uintptr_t>(unkeyed.data());
  cpu.rdx = unkeyed.size();
  call(0x168);
  uint64_t shader = cpu.rax;
  cpu.rcx = shader;
  cpu.rdx = blend;
  cpu.r8 = cpu.r9 = 0;
  call(0x180);
  uint64_t pipeline = cpu.rax;
  cpu.rcx = pipeline;
  call(0x188);
  GLint original_program;
  glGetIntegerv(GL_CURRENT_PROGRAM, &original_program);
  cpu.rcx = shader;
  cpu.rdx = reinterpret_cast<uintptr_t>(keyed.data());
  cpu.r8 = keyed.size();
  call(0x190);
  GLint current_program;
  glGetIntegerv(GL_CURRENT_PROGRAM, &current_program);
  require(current_program == original_program,
          "Shader registration unexpectedly replaced a live pipeline");
  cpu.rcx = reinterpret_cast<uintptr_t>(&pipeline);
  cpu.rdx = shader;
  cpu.r8 = blend;
  cpu.r9 = 0;
  stack[5] = 0;
  call(0x198);
  require(cpu.rax == pipeline, "Pipeline replacement did not update its handle");
  glGetIntegerv(GL_CURRENT_PROGRAM, &current_program);
  require(current_program != original_program,
          "Bound pipeline replacement did not install its new program");
  require(!glIsProgram(original_program), "Replaced pipeline program leaked");
  auto uniform = [&](unsigned slot, const void *bytes) {
    cpu.rcx = 16;
    call(0x1f8);
    uint64_t handle = cpu.rax;
    cpu.rcx = handle;
    cpu.rdx = reinterpret_cast<uintptr_t>(bytes);
    cpu.r8 = 16;
    call(0x1f0);
    cpu.rcx = slot;
    cpu.rdx = handle;
    call(0x200);
  };
  float size[4] = {320, 180, 0, 0};
  uint32_t dims[4] = {2, 2, 0, 0};
  uniform(2, size);
  uniform(3, dims);
  std::array<uint8_t, 16> pixels = {255, 0, 0, 255, 0, 255, 0, 255,
                                   0, 0, 255, 255, 0, 255, 255, 255};
  cpu.rcx = reinterpret_cast<uintptr_t>(pixels.data());
  cpu.rdx = cpu.r8 = 2;
  call(0x1d8);
  cpu.rcx = 0;
  cpu.rdx = cpu.rax;
  call(0x1c0);
  float black[4] = {0, 0, 0, 1};
  stack[5] = reinterpret_cast<uintptr_t>(black);
  cpu.rdx = 0;
  cpu.r8 = cpu.r9 = 2;
  call(0x1d0);
  cpu.rcx = cpu.rax;
  call(0x1b0);
  cpu.xmm[0].f[0] = cpu.xmm[1].f[0] = 0;
  cpu.xmm[2].f[0] = cpu.xmm[3].f[0] = 2;
  call(0x228);
  std::array<Vertex, 6> vertices = {{{{0, 0, 0, 0}, 0xffffffff, {}},
                                     {{0, 180, 0, 2}, 0xffffffff, {}},
                                     {{320, 180, 2, 2}, 0xffffffff, {}},
                                     {{320, 0, 2, 0}, 0xffffffff, {}},
                                     {{0, 0, 0, 0}, 0xffffffff, {}},
                                     {{320, 180, 2, 2}, 0xffffffff, {}}}};
  call(0x218);
  std::memcpy(reinterpret_cast<void *>(cpu.rax), vertices.data(), sizeof(vertices));
  cpu.rcx = 0;
  cpu.rdx = 6;
  stack[0] = 0x140104875ull;
  cpu.rax = 6;
  call(0x220);
  cpu.rcx = 0;
  cpu.rdx = 6;
  call(0x208);
  std::array<uint8_t, 16> result{};
  glReadPixels(0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
  pixels[13] = pixels[14] = 0;
  require(result == pixels, "Pipeline replacement did not change cyan-key rendering");
  if (std::getenv("AW_VBO_RING")) {
    stack[5] = reinterpret_cast<uintptr_t>(black);
    cpu.rcx = cpu.rdx = 0;
    cpu.r8 = 14;
    cpu.r9 = 2;
    call(0x1d0);
    cpu.rcx = cpu.rax;
    call(0x1b0);
    // Queue enough batches to reuse each slot before presentation or readback.
    for (unsigned batch = 0; batch < 7; ++batch) {
      cpu.xmm[0].f[0] = float(batch * 2);
      cpu.xmm[1].f[0] = 0;
      cpu.xmm[2].f[0] = cpu.xmm[3].f[0] = 2;
      call(0x228);
      uint32_t tint = 0xff000000u | (255u << (8 * (batch % 3)));
      for (auto &vertex : vertices)
        vertex.color = tint;
      call(0x218);
      std::memcpy(reinterpret_cast<void *>(cpu.rax), vertices.data(), sizeof(vertices));
      stack[0] = 0x140104875ull;
      cpu.rax = 6;
      call(0x220);
      cpu.rcx = 0;
      cpu.rdx = 6;
      call(0x208);
    }
    std::array<uint8_t, 112> mosaic{};
    glReadPixels(0, 0, 14, 2, GL_RGBA, GL_UNSIGNED_BYTE, mosaic.data());
    for (unsigned batch = 0; batch < 7; ++batch)
      for (unsigned y = 0; y < 2; ++y)
        for (unsigned x = 0; x < 2; ++x)
          for (unsigned lane = 0; lane < 4; ++lane) {
            uint8_t expected = pixels[(y * 2 + x) * 4 + lane];
            if (lane < 3 && lane != batch % 3)
              expected = 0;
            require(mosaic[(y * 14 + batch * 2 + x) * 4 + lane] == expected,
                    "In-frame ring wrap overwrote an earlier queued draw");
          }

    // A source may be cleared repeatedly without becoming a draw destination.
    float green[4] = {0, 1, 0, 1};
    stack[5] = reinterpret_cast<uintptr_t>(green);
    cpu.rcx = cpu.rdx = 0;
    cpu.r8 = cpu.r9 = 2;
    call(0x1d0);
    uint64_t source = cpu.rax;
    float blue[4] = {0, 0, 1, 1};
    std::memcpy(reinterpret_cast<void *>(source + 40), blue, sizeof(blue));
    cpu.rcx = source;
    call(0x1a0);
    call(0x1a0);
    stack[5] = reinterpret_cast<uintptr_t>(black);
    cpu.rcx = cpu.rdx = 0;
    cpu.r8 = cpu.r9 = 2;
    call(0x1d0);
    cpu.rcx = cpu.rax;
    call(0x1b0);
    cpu.xmm[0].f[0] = cpu.xmm[1].f[0] = 0;
    cpu.xmm[2].f[0] = cpu.xmm[3].f[0] = 2;
    call(0x228);
    cpu.rcx = 0;
    cpu.rdx = source;
    call(0x1c0);
    for (auto &vertex : vertices)
      vertex.color = 0xffffffff;
    call(0x218);
    std::memcpy(reinterpret_cast<void *>(cpu.rax), vertices.data(), sizeof(vertices));
    stack[0] = 0x140104875ull;
    cpu.rax = 6;
    call(0x220);
    cpu.rcx = 0;
    cpu.rdx = 6;
    call(0x208);
    glReadPixels(0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
    for (unsigned pixel = 0; pixel < 4; ++pixel)
      require(result[pixel * 4] == 0 && result[pixel * 4 + 1] == 0 &&
              result[pixel * 4 + 2] == 255 && result[pixel * 4 + 3] == 255,
              "Pending source clear was not resolved before sampling");
  }
  std::array<uint8_t, 0x112> adapter;
  adapter.fill(0xa5);
  cpu.rcx = reinterpret_cast<uintptr_t>(adapter.data() + 1);
  call(0x258);
  require(adapter.front() == 0xa5 && adapter.back() == 0xa5,
          "Adapter information overwrote its destination bounds");
  require(adapter[1] && adapter[256] == 0,
          "Adapter name is missing or unterminated");
  require(aw::le({adapter.data() + 1, 0x110}, 0x100, 8) == 0 &&
              aw::le({adapter.data() + 1, 0x110}, 0x108, 8) == 0,
          "Adapter information invented dedicated memory capacities");
  SDL_Window *window = SDL_GL_GetCurrentWindow();
  require(SDL_SetWindowFullscreen(window, 0) == 0,
          "Unable to enter a resizable test window");
  SDL_SetWindowSize(window, 640, 480);
  uint32_t width = 700, height = 500;
  cpu.rdx = reinterpret_cast<uintptr_t>(&width);
  cpu.r8 = reinterpret_cast<uintptr_t>(&height);
  unsigned original_drawable_width, original_drawable_height;
  aw_renderer_dimensions(&original_drawable_width, &original_drawable_height);
  call(0x230);
  int before_width, before_height;
  SDL_GetWindowSize(window, &before_width, &before_height);
  require(before_width == 640 && before_height == 480,
          "Resize request was applied before presentation");
  call(0x238);
  unsigned actual_width, actual_height;
  aw_renderer_dimensions(&actual_width, &actual_height);
  if (!std::strcmp(SDL_GetCurrentVideoDriver(), "mali")) {
    require(actual_width == original_drawable_width && actual_height == original_drawable_height,
            "Fixed-display backend reported an unexpected drawable size");
  } else {
    require(actual_width == width && actual_height == height,
            "Deferred native resize did not update the desktop drawable");
  }
  aw_renderer_shutdown();
  std::puts("PASS: shader/pipeline replacement, bound handle safety, exact cyan-key pixels, bounded UTF-16 adapter info, deferred resize, stack preservation");
}
