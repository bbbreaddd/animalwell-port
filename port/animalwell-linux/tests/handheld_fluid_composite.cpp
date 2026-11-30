#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include <GLES3/gl31.h>
#include <sys/mman.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace {
unsigned gpu_draws;
void require(bool okay, const char* reason) {
    if (!okay) throw std::runtime_error(reason);
}
struct Vertex {
    float xyuv[4];
    std::uint32_t color;
    std::uint32_t padding[3];
};
}
extern "C" void __real_glDrawArrays(GLenum, GLint, GLsizei);
extern "C" void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    ++gpu_draws;
    __real_glDrawArrays(mode, first, count);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        // The production fullscreen callback reads the original guest quad.
        // Supply that read-only input without loading or modifying game state.
        void* page = mmap(reinterpret_cast<void*>(0x14209b000ull), 4096,
            PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        require(page != MAP_FAILED, "Cannot map the fixture fullscreen quad");
        struct Mapping { void* p; ~Mapping() { munmap(p, 4096); } } mapping{page};
        const std::array<Vertex, 6> vertices{{
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{0, 180, 0, 1}, 0xffffffff, {}},
            {{320, 180, 1, 1}, 0xffffffff, {}}, {{320, 0, 1, 0}, 0xffffffff, {}},
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{320, 180, 1, 1}, 0xffffffff, {}}}};
        std::memcpy(reinterpret_cast<void*>(0x14209b600ull), vertices.data(), sizeof vertices);
        require(aw_renderer_init(argv[1]), "Renderer initialization failed");
        struct Shutdown { ~Shutdown() { aw_renderer_shutdown(); } } shutdown;
        CPU cpu{};
        std::array<std::uint64_t, 16> stack{};
        cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
        auto call = [&](unsigned offset) {
            require(aw_render_call(&cpu, offset), "Missing renderer callback");
        };
        auto blend = [&](unsigned mode) {
            cpu.rcx = mode != 0;
            cpu.rdx = mode ? 6 : 1;
            cpu.r8 = 1;
            cpu.r9 = 0;
            stack[5] = mode == 1 ? 4 : 0;
            stack[6] = mode == 1 ? 7 : 1;
            stack[7] = 1;
            stack[8] = 15;
            call(0x158);
            return cpu.rax;
        };
        const auto standard = blend(1), overwrite = blend(0), additive = blend(2);
        auto pipeline = [&](unsigned asset, std::uint64_t blending) {
            const auto bytes = aw::read(std::filesystem::path(argv[1]) / (std::to_string(asset) + ".bin"));
            cpu.rcx = reinterpret_cast<std::uintptr_t>(bytes.data());
            cpu.rdx = bytes.size();
            call(0x168);
            cpu.rcx = cpu.rax;
            cpu.rdx = blending;
            cpu.r8 = cpu.r9 = 0;
            call(0x180);
            return cpu.rax;
        };
        const auto composite = pipeline(576, standard);
        const auto replace_composite = pipeline(576, overwrite);
        const auto copy = pipeline(548, overwrite);
        const auto alpha_copy = pipeline(548, standard);
        const auto additive_copy = pipeline(548, additive);
        auto buffer = [&](unsigned slot, const void* data, unsigned size) {
            cpu.rcx = size;
            call(0x1f8);
            const auto handle = cpu.rax;
            cpu.rcx = handle;
            cpu.rdx = reinterpret_cast<std::uintptr_t>(data);
            cpu.r8 = size;
            call(0x1f0);
            cpu.rcx = slot;
            cpu.rdx = handle;
            call(0x200);
        };
        std::array<float, 324> frame{};
        for (unsigned lane = 0; lane < 3; ++lane) {
            frame[78 * 4 + lane] = 0.5f;
            frame[79 * 4 + lane] = frame[80 * 4 + lane] = 1;
        }
        buffer(0, frame.data(), sizeof frame);
        const std::array<float, 4> size{320, 180, 0, 0};
        const std::array<std::uint32_t, 4> uv{1, 1, 0, 0};
        buffer(2, size.data(), sizeof size);
        buffer(3, uv.data(), sizeof uv);
        const std::array<float, 4> zero{}, background{0.25f, 0.5f, 0.75f, 0.5f}, color{0.5f, 0.25f, 0.75f, 1};
        auto target = [&](const std::array<float, 4>& clear, unsigned format = 0) {
            cpu.rcx = reinterpret_cast<std::uintptr_t>("Composite Test");
            cpu.rdx = format;
            cpu.r8 = 320;
            cpu.r9 = 180;
            stack[5] = reinterpret_cast<std::uintptr_t>(clear.data());
            call(0x1d0);
            return cpu.rax;
        };
        const auto transparent = target(zero), colored = target(color);
        const auto hdr = target(zero, 4), output = target(background), readback = target(zero);
        auto bind = [&](std::uint64_t destination) {
            cpu.rcx = destination;
            call(0x1b0);
            cpu.xmm[0].f[0] = cpu.xmm[1].f[0] = 0;
            cpu.xmm[2].f[0] = 320;
            cpu.xmm[3].f[0] = 180;
            call(0x228);
        };
        auto texture = [&](unsigned slot, std::uint64_t source) {
            cpu.rcx = slot;
            cpu.rdx = source;
            call(0x1c0);
        };
        auto prime_pending_clear = [&](std::uint64_t destination) {
            bind(destination);
            glClearColor(1, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            cpu.rcx = destination;
            call(0x1a0);
        };
        auto observe = [&](std::uint64_t source) {
            texture(0, source);
            bind(readback);
            cpu.rcx = copy;
            call(0x188);
            call(0x210);
            std::vector<unsigned char> result(320 * 180 * 4);
            glReadPixels(0, 0, 320, 180, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
            return result;
        };
        const bool profile = aw::handheld_profile() == aw::HandheldProfile::handheld;
        enum class Expected { unchanged, shaded, zero, changed, unchecked };
        struct Case {
            std::uint64_t source, pipeline;
            bool shared_geometry, rewrite_source, skip;
            Expected expected;
        };
        const std::array cases{
            Case{transparent, composite, false, false, true, Expected::unchanged},
            Case{colored, composite, false, false, false, Expected::shaded},
            Case{transparent, replace_composite, false, false, false, Expected::zero},
            Case{hdr, composite, false, false, false, Expected::unchecked},
            Case{transparent, composite, true, false, false, Expected::unchecked},
            Case{transparent, composite, false, true, false, Expected::unchecked},
            Case{transparent, alpha_copy, false, false, true, Expected::unchanged},
            Case{transparent, additive_copy, false, false, true, Expected::unchanged},
            Case{colored, alpha_copy, false, false, false, Expected::changed},
            Case{colored, additive_copy, false, false, false, Expected::changed},
            Case{transparent, copy, false, false, false, Expected::zero},
            Case{hdr, alpha_copy, false, false, false, Expected::unchecked},
            Case{transparent, alpha_copy, true, false, false, Expected::unchecked},
            Case{transparent, additive_copy, false, true, false, Expected::unchecked},
        };
        unsigned comparisons = 0, skipped = 0;
        for (const auto& scenario : cases) {
            const auto source = scenario.source;
            const auto selected = scenario.pipeline;
            std::array<std::vector<unsigned char>, 2> pixels, source_pixels;
            for (unsigned candidate = 0; candidate < 2; ++candidate) {
                aw_renderer_handheld_room(candidate != 0);
                prime_pending_clear(source);
                if (scenario.rewrite_source) {
                    // A draw into a formerly zero source must invalidate its
                    // zero-content flag before the later composite guard.
                    texture(0, colored);
                    bind(source);
                    cpu.rcx = copy;
                    call(0x188);
                    call(0x210);
                }
                prime_pending_clear(output);
                texture(0, source);
                texture(1, transparent);
                texture(4, transparent);
                texture(7, transparent);
                bind(output);
                cpu.rcx = selected;
                call(0x188);
                const auto before = gpu_draws;
                if (scenario.shared_geometry) {
                    // Shared geometry is deliberately outside the fullscreen guard.
                    call(0x218);
                    std::memcpy(reinterpret_cast<void*>(cpu.rax), vertices.data(), sizeof vertices);
                    stack[0] = 0x140104875ull;
                    cpu.rax = 6;
                    call(0x220);
                    cpu.rcx = 0;
                    cpu.rdx = 6;
                    call(0x208);
                } else call(0x210);
                const bool should_skip = profile && candidate && scenario.skip;
                require(gpu_draws - before == (should_skip ? 0u : 1u),
                        "Production transparent-composite guard selected the wrong draw");
                skipped += should_skip;
                pixels[candidate] = observe(output);
                source_pixels[candidate] = observe(source);
                require(glGetError() == GL_NO_ERROR, "GLES error during composite validation");
            }
            require(pixels[0] == pixels[1], "Composite changed destination pixels");
            require(source_pixels[0] == source_pixels[1], "Skipped composite lost the pending source clear");
            const auto& result = pixels[1];
            if (scenario.expected == Expected::unchanged) {
                require(result[0] >= 63 && result[0] <= 64 && result[1] == 128 &&
                    result[2] >= 191 && result[2] <= 192 && result[3] == 128,
                    "Pending destination clear was lost by the skipped composite");
            } else if (scenario.expected == Expected::shaded) {
                require(result[0] < 63 && result[3] == 255,
                        "Nonzero source did not visibly composite");
            } else if (scenario.expected == Expected::zero) {
                require(result[0] == 0 && result[1] == 0 && result[2] == 0 && result[3] == 0,
                        "Overwrite blend was incorrectly treated as a transparent no-op");
            } else if (scenario.expected == Expected::changed) {
                require(result[0] > 64 && result[3] == 255,
                        "Nonzero alpha/additive copy did not visibly draw");
            }
            ++comparisons;
        }
        std::printf("PASS %u exact 576/548 composite comparisons; %u actual fullscreen skips; nonzero/blend/HDR/shared-geometry/rewritten-source/canonical paths draw; pending clears preserved\n",
            comparisons, skipped);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
