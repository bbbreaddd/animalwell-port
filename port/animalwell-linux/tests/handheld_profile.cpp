#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include <GLES3/gl31.h>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool okay, const char* reason) {
    if (!okay) throw std::runtime_error(reason);
}

struct Target {
    std::uint64_t handle;
    bool reduced;
};

void check_targets(const char* cache) {
    require(aw_renderer_init(cache), "Renderer initialization failed");
    struct Shutdown {
        ~Shutdown() { aw_renderer_shutdown(); }
    } shutdown;
    std::array<std::uint64_t, 16> stack{};
    CPU cpu{};
    cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
    auto call = [&](std::size_t offset) {
        const auto before = cpu.rsp;
        require(aw_render_call(&cpu, offset), "Missing renderer callback");
        require(cpu.rsp == before, "Callback changed the guest stack");
    };
    // A valid zero-vertex draw flushes deferred clears through the public
    // callback path before readback, without overwriting the inspected pixel.
    cpu.rdx = cpu.r8 = 1;
    stack[8] = 15;
    call(0x158);
    const auto blend = cpu.rax;
    const auto shader_bytes = aw::read(std::filesystem::path(cache) / "548.bin");
    cpu.rcx = reinterpret_cast<std::uintptr_t>(shader_bytes.data());
    cpu.rdx = shader_bytes.size();
    call(0x168);
    cpu.rcx = cpu.rax;
    cpu.rdx = blend;
    cpu.r8 = cpu.r9 = 0;
    call(0x180);
    const auto pipeline = cpu.rax;
    cpu.rcx = pipeline;
    call(0x188);
    const std::array<float, 4> logical_size{320, 180, 0, 0};
    const std::array<std::uint32_t, 4> texture_size{1, 1, 0, 0};
    auto uniform = [&](unsigned slot, const void* bytes) {
        cpu.rcx = 16;
        call(0x1f8);
        const auto handle = cpu.rax;
        cpu.rcx = handle;
        cpu.rdx = reinterpret_cast<std::uintptr_t>(bytes);
        cpu.r8 = 16;
        call(0x1f0);
        cpu.rcx = slot;
        cpu.rdx = handle;
        call(0x200);
    };
    uniform(2, logical_size.data());
    uniform(3, texture_size.data());
    const std::uint32_t white = 0xffffffff;
    cpu.rcx = reinterpret_cast<std::uintptr_t>(&white);
    cpu.rdx = cpu.r8 = 1;
    call(0x1d8);
    cpu.rcx = 0;
    cpu.rdx = cpu.rax;
    call(0x1c0);
    const std::array<float, 4> clear{0.25f, 0.5f, 0.75f, 1};
    auto make = [&](const char* name, unsigned format, bool reduced) {
        cpu.rcx = reinterpret_cast<std::uintptr_t>(name);
        cpu.rdx = format;
        cpu.r8 = 320;
        cpu.r9 = 180;
        stack[5] = reinterpret_cast<std::uintptr_t>(clear.data());
        call(0x1d0);
        return Target{cpu.rax, reduced};
    };
    auto bind = [&](Target target) {
        cpu.rcx = target.handle;
        call(0x1b0);
        cpu.xmm[0].f[0] = cpu.xmm[1].f[0] = 0;
        cpu.xmm[2].f[0] = 320;
        cpu.xmm[3].f[0] = 180;
        call(0x228);
    };
    const bool profile = aw::handheld_profile() == aw::HandheldProfile::handheld;
    auto inspect = [&](Target target, bool active) {
        bind(target);
        cpu.rcx = cpu.rdx = 0;
        call(0x208);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "Room transition invalidated the framebuffer");
        GLint texture = 0;
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &texture);
        glBindTexture(GL_TEXTURE_2D, GLuint(texture));
        GLint width = 0, height = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
        const int divisor = active && profile && target.reduced ? 2 : 1;
        require(width == 320 / divisor && height == 180 / divisor,
                "Wrong physical target size after a room transition");
        std::array<GLint, 4> viewport{}, scissor{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetIntegerv(GL_SCISSOR_BOX, scissor.data());
        require(viewport == std::array<GLint, 4>{0, 0, width, height},
                "Logical viewport did not track target scaling");
        require(scissor == viewport, "Scissor did not track target scaling");
        require(glGetError() == GL_NO_ERROR, "GLES error during target inspection");
    };
    auto pixel = [&] {
        std::array<unsigned char, 4> result{};
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    };
    std::vector<Target> targets;
    for (const char* name : {"Seperated Lights", "Shadow Mask", "Foreground Lights"})
        targets.push_back(make(name, 0, true));
    targets.push_back(make("Foreground", 0, false));
    targets.push_back(make("Background", 0, false));
    targets.push_back(make("Separated Lights", 0, false)); // Exact shipped spelling matters.
    targets.push_back(make("Shadow Mask", 4, false)); // HDR never becomes RGBA8.
    for (auto target : targets) inspect(target, false);

    // Eligibility is scene-specific; unsupported effects restore full targets
    // even though the readable policy now applies across rooms and worlds.
    aw_renderer_handheld_room(0);
    for (auto target : targets) inspect(target, false);
    aw_renderer_handheld_room(0);
    for (auto target : targets) inspect(target, false);
    aw_renderer_handheld_room(aw::readable_profile_active());
    targets.push_back(make("Shadow Mask", 0, true)); // Created while already inside.
    for (auto target : targets) inspect(target, profile);

    // Repeating the same room notification must preserve rendered contents.
    inspect(targets[0], profile);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const auto painted = pixel();
    aw_renderer_handheld_room(aw::readable_profile_active());
    inspect(targets[0], profile);
    require(pixel() == painted, "Repeated room notification discarded target contents");

    aw_renderer_handheld_room(0);
    for (auto target : targets) inspect(target, false);
    if (profile) {
        inspect(targets[0], false);
        const auto restored = pixel();
        require(restored[0] >= 63 && restored[0] <= 64 && restored[1] == 128 &&
                    restored[2] >= 191 && restored[2] <= 192 && restored[3] == 255,
                "Canonical restoration retained stale reduced target contents");
    }
    aw_renderer_handheld_room(1);
    for (auto target : targets) inspect(target, profile);
    aw_renderer_handheld_room(0);
    for (auto target : targets) inspect(target, false);
    if (profile) {
        require(aw_graphics_quality() == 1, "Medium should be the handheld default");
        auto bind_program = [&] {
            cpu.rcx = pipeline;
            call(0x188);
            GLint program = 0;
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            return program;
        };
        const auto medium = bind_program();
        aw_set_graphics_quality(2);
        require(!aw::readable_profile_active(), "Max must disable the reduced scene");
        const auto maximum = bind_program();
        require(maximum != medium, "Max must bind the full shader program");
        aw_renderer_handheld_room(1);
        for (auto target : targets) inspect(target, false);
        aw_set_graphics_quality(1);
        require(aw::readable_profile_active() && bind_program() == medium,
                "Returning to Medium must restore its shader");
        aw_renderer_handheld_room(1);
        for (auto target : targets) inspect(target, true);
    }
    std::puts("PASS target creation, room gating, repeated entry, viewport/scissor scaling and restoration");
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "parser") {
            const bool reduced = aw::handheld_profile() == aw::HandheldProfile::handheld;
            require(aw::readable_profile_active() == reduced, "Global readable profile gate");
            std::puts(reduced ? "handheld" : "canonical");
        } else if (argc == 3 && std::string(argv[1]) == "preferences") {
            aw::load_graphics_quality(argv[2]);
            require(aw_graphics_quality() == 1, "Missing preference should default to Medium");
            aw_set_graphics_quality(2);
            aw::load_graphics_quality(argv[2]);
            require(aw_graphics_quality() == 2, "Saved Max preference was lost");
            std::ofstream(std::filesystem::path(argv[2]) / "graphics-quality") << "invalid";
            aw::load_graphics_quality(argv[2]);
            require(aw_graphics_quality() == 1, "Invalid preference should default to Medium");
        } else if (argc == 3 && std::string(argv[1]) == "renderer") {
            check_targets(argv[2]);
        } else {
            return 2;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
