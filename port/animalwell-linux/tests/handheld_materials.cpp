#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include <GLES3/gl31.h>
#include <SDL.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace {
void require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
struct Fixture {
  CPU cpu{};
  std::array<std::uint64_t, 16> stack{};
  std::array<float, 352> frame{};
  std::uint64_t frame_buffer{}, black{}, white{}, pipeline{}, cyan{},
      art_texture{}, neutral{};
  Fixture(const char *cache) {
    require(aw_renderer_init(cache) != 0, "renderer init");
    cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
    cpu.xmm[2].f[0] = 320;
    cpu.xmm[3].f[0] = 180;
    call(0x228);
    const std::array<float, 4> viewport{320, 180, 0, 0};
    const std::array<int, 4> atlas{1, 1, 0, 0};
    frame_buffer = buffer(frame.data(), sizeof frame);
    bind_buffer(0, frame_buffer);
    bind_buffer(2, buffer(viewport.data(), sizeof viewport));
    bind_buffer(3, buffer(atlas.data(), sizeof atlas));
    const std::array<unsigned char, 4> clear{0, 0, 0, 0},
        art{150, 220, 175, 128}, key{0, 255, 255, 255};
    neutral = texture(clear.data());
    for (unsigned slot = 0; slot < 10; ++slot)
      bind_texture(slot, neutral);
    art_texture = texture(art.data());
    bind_texture(0, art_texture);
    bind_texture(2, art_texture);
    cyan = texture(key.data());
    black = target({0, 0, 0, .4f});
    white = target({1, 1, 1, .4f});
    struct Vertex {
      float x, y, u, v;
      std::uint32_t color, pad[3];
    };
    const Vertex vertices[]{
        {0, 0, 0, 0, 0xffffffff, {}},     {0, 180, 0, 1, 0xffffffff, {}},
        {320, 180, 1, 1, 0xffffffff, {}}, {320, 0, 1, 0, 0xffffffff, {}},
        {0, 0, 0, 0, 0xffffffff, {}},     {320, 180, 1, 1, 0xffffffff, {}}};
    const auto mapped = call(0x218);
    std::memcpy(reinterpret_cast<void *>(mapped), vertices, sizeof vertices);
    call(0x220);
    for (unsigned field = 78; field <= 80; ++field)
      for (unsigned c = 0; c < 4; ++c)
        frame[field * 4 + c] = .4f;
    frame[81 * 4 + 3] = .2f;
    frame[86 * 4] = .4f;
    frame[86 * 4 + 1] = .4f;
    frame[86 * 4 + 2] = .5f;
    frame[86 * 4 + 3] = 1;
    frame[46 * 4] = 160;
    frame[46 * 4 + 1] = 90;
    frame[46 * 4 + 2] = 300;
    frame[62 * 4] = .9f;
    frame[62 * 4 + 1] = .2f;
    frame[62 * 4 + 2] = .8f;
    const int count = 1;
    std::memcpy(frame.data() + 351, &count, 4);
    upload_frame();
  }
  ~Fixture() { aw_renderer_shutdown(); }
  std::uint64_t call(std::size_t offset, std::uint64_t a = 0,
                     std::uint64_t b = 0, std::uint64_t c = 0,
                     std::uint64_t d = 0) {
    cpu.rcx = a;
    cpu.rdx = b;
    cpu.r8 = c;
    cpu.r9 = d;
    require(aw_render_call(&cpu, offset) == 1, "renderer callback");
    return cpu.rax;
  }
  std::uint64_t buffer(const void *bytes, std::size_t size) {
    auto result = call(0x1f8, size);
    call(0x1f0, result, reinterpret_cast<std::uintptr_t>(bytes), size);
    return result;
  }
  void bind_buffer(unsigned slot, std::uint64_t handle) {
    call(0x200, slot, handle);
  }
  void bind_texture(unsigned slot, std::uint64_t handle) {
    call(0x1c0, slot, handle);
  }
  void upload_frame() {
    call(0x1f0, frame_buffer, reinterpret_cast<std::uintptr_t>(frame.data()),
         sizeof frame);
  }
  std::uint64_t texture(const void *bytes, unsigned width = 1) {
    return call(0x1d8, reinterpret_cast<std::uintptr_t>(bytes), width, 1);
  }
  std::uint64_t target(std::array<float, 4> color) {
    stack[5] = reinterpret_cast<std::uintptr_t>(color.data());
    return call(0x1d0, 0, 0, 320, 180);
  }
  void shader(const char *cache, unsigned asset) {
    const auto bytes = aw::read(std::filesystem::path(cache) /
                                (std::to_string(asset) + ".bin"));
    auto shader = call(0x168, reinterpret_cast<std::uintptr_t>(bytes.data()),
                       bytes.size());
    // Win64 argument5 is alpha operation; argument6/7 are destination factors.
    stack[5] = 4;
    stack[6] = 7;
    stack[7] = 1;
    stack[8] = 15;
    auto blend = call(0x158, 1, 6, 1, 0);
    pipeline = call(0x180, shader, blend, 0, 0);
    call(0x188, pipeline);
  }
  std::vector<unsigned char> draw(bool room, bool compact,
                                  bool light_target = false) {
    aw_renderer_handheld_room(room);
    aw_renderer_compact_active(compact);
    auto handle = light_target ? white : black;
    call(0x1a0, handle);
    call(0x1b0, handle);
    call(0x208, 0, 6);
    std::vector<unsigned char> image(320 * 180 * 4);
    glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    require(glGetError() == GL_NO_ERROR, "readback");
    return image;
  }
};
} // namespace
int main(int argc, char **argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: verify-handheld-materials CACHE MATERIALS\n");
    return 2;
  }
  try {
    setenv("AW_HANDHELD_PROFILE", "handheld", 1);
    setenv("AW_COMPACT_SHADER_DIR", argv[2], 1);
    if (!std::getenv("SDL_VIDEODRIVER"))
      setenv("SDL_VIDEODRIVER", "offscreen", 1);
    Fixture f(argv[1]);
    f.shader(argv[1], 576);
    const auto outside = f.draw(false, false);
    GLint original_program;
    glGetIntegerv(GL_CURRENT_PROGRAM, &original_program);
    const auto fallback = f.draw(true, false), compact = f.draw(true, true);
    GLint compact_program;
    glGetIntegerv(GL_CURRENT_PROGRAM, &compact_program);
    require(outside == fallback,
            "unsupported-mode fallback must retain canonical pixels");
    require(original_program != compact_program,
            "supported mode must select the compact material program");
    const std::array<unsigned char, 4> emission{0, 0, 200, 255};
    f.bind_texture(1, f.texture(emission.data()));
    const auto lit = f.draw(true, true);
    const auto sprite_center = (90 * 320 + 160) * 4;
    require(lit[sprite_center + 2] > compact[sprite_center + 2] &&
                lit[sprite_center] == compact[sprite_center],
            "authored blue emission must illuminate compact sprites");
    f.bind_texture(1, f.neutral);
    require(f.draw(false, true) == outside,
            "compact flag cannot leak outside room");
    f.bind_texture(0, f.cyan);
    const auto keyed = f.draw(true, true);
    for (std::size_t i = 0; i < keyed.size(); i += 4)
      require(keyed[i] == 0 && keyed[i + 1] == 0 && keyed[i + 2] == 0,
              "sprite cyan key");
    // Source alpha128 blended over alpha.4 with original MAX alpha =>128.
    for (std::size_t i = 3; i < compact.size(); i += 4)
      require(compact[i] == 128, "sprite source alpha");
    f.shader(argv[1], 585);
    const auto dark = f.draw(true, true), light = f.draw(true, true, true);
    unsigned covered = 0;
    for (std::size_t i = 0; i < dark.size(); ++i)
      if (i % 4 != 3) {
        int delta = int(light[i]) - dark[i];
        require(delta >= 164 && delta <= 255, "water must preserve background");
        covered += delta < 255;
      }
    require(covered > 0, "water fixture coverage");
    f.bind_texture(0, f.art_texture);
    f.shader(argv[1], 543);
    const std::array<unsigned char, 16> lights{
        255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 0, 0, 0, 0, 0, 0};
    f.bind_texture(9, f.texture(lights.data(), 4));
    std::memcpy(f.frame.data() + 47 * 4, f.frame.data() + 46 * 4, 16);
    const auto center = (90 * 320 + 160) * 4;
    auto draw_lights = [&](int count) {
      std::memcpy(f.frame.data() + 351, &count, 4);
      f.upload_frame();
      return f.draw(true, true);
    };
    const auto inactive = draw_lights(0);
    const auto first = draw_lights(1);
    const auto both = draw_lights(2);
    require(first[center] > inactive[center] &&
                first[center + 2] == inactive[center + 2] &&
                both[center] == first[center] &&
                both[center + 2] > first[center + 2],
            "the second atlas light must add its blue color");
    std::puts("PASS public renderer: compact selection, sprite alpha/cyan, "
              "translucent water, multiple atlas lights");
    return 0;
  } catch (const std::exception &error) {
    std::fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
  }
}
