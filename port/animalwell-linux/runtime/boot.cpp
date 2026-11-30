#include "assets.hpp"
#include "game_platform.hpp"
#include "game_renderer.hpp"
#include "guest_image.hpp"
#include "handheld_profile.hpp"
#include <cstring>
#include <cstdlib>
#include <iostream>
extern "C" void aw_boot_run(void *, unsigned);
int main(int argc, char **argv) {
  if (argc != 3 && argc != 4) {
    std::cerr << "Usage: aw-boot EXE PREPARED_CACHE [FRAMES]\n";
    return 2;
  }
  try {
    aw::GuestImage image(aw::read_executable(argv[1]));
    // Match the original CRT startup printf compatibility flags.
    auto *printf_options = reinterpret_cast<uint64_t *>(0x1420dc6c0ull);
    *printf_options |= 0x24;
    if (!aw_renderer_init(argv[2]))
      throw std::runtime_error("Native renderer initialization failed");
    struct RendererGuard {
      ~RendererGuard() { aw_renderer_shutdown(); }
    } renderer_guard;
    auto save_directory =
        (std::filesystem::path(argv[2]).parent_path().parent_path() / "saves")
            .string();
    if (const char *override_directory = std::getenv("AW_SAVE_DIR"))
      save_directory = override_directory;
    if (!aw_platform_init(save_directory.c_str()))
      throw std::runtime_error("Native platform initialization failed");
    struct PlatformGuard {
      ~PlatformGuard() { aw_platform_shutdown(); }
    } platform_guard;
    std::span<uint8_t> context{reinterpret_cast<uint8_t*>(0x1420dc700ull),0xb01c20};
    unsigned width,height;aw_renderer_dimensions(&width,&height);
    std::memcpy(context.data()+0x89ffa8,&width,4);std::memcpy(context.data()+0x89ffac,&height,4);
    constexpr size_t callbacks[] = {
        0x0,   0x8,   0x10,  0x18,  0x20,  0x28,  0x30,  0x38,  0x40,  0x48,
        0x50,  0x58,  0x60,  0x68,  0x70,  0x78,  0x80,  0x88,  0x90,  0x98,
        0xa0,  0xa8,  0xb0,  0xb8,  0xc0,  0xc8,  0xd0,  0xd8,  0xe0,  0xe8,
        0xf0,  0xf8,  0x100, 0x108, 0x110, 0x120, 0x128, 0x130, 0x138, 0x140,
        0x148, 0x150, 0x158, 0x160, 0x168, 0x170, 0x178, 0x180, 0x188, 0x190,
        0x198, 0x1a0, 0x1a8, 0x1b0, 0x1b8, 0x1c0, 0x1c8, 0x1d0, 0x1d8, 0x1e0,
        0x1f0, 0x1f8, 0x200, 0x208, 0x210, 0x218, 0x220, 0x228, 0x230, 0x238,
        0x240, 0x248, 0x250, 0x258, 0x268, 0x270, 0x278, 0x280, 0x288, 0x290,
        0x298, 0x2b0, 0x2b8, 0x2c0, 0x2c8};
    for (size_t offset : callbacks) {
      uint64_t target = 0x10000 + offset;
      std::memcpy(context.data() + offset, &target, 8);
    }
    if (aw::handheld_profile() == aw::HandheldProfile::handheld) {
      const char *materials = std::getenv("AW_COMPACT_SHADER_DIR");
      if (!materials || !*materials)
        throw std::runtime_error("AW_COMPACT_SHADER_DIR is required for handheld graphics");
    }
    aw::load_graphics_quality(save_directory.c_str());
    unsigned frames = argc == 4 ? std::stoul(argv[3]) : 0;
    aw_boot_run(context.data(), frames);
    std::cout << "Native game frame run returned\n";
  } catch (const std::exception &e) {
    std::cerr << "Boot failed: " << e.what() << '\n';
    return 1;
  }
}
