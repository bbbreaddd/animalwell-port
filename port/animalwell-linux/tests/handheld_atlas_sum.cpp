#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include <GLES3/gl31.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool okay, const std::string& reason) {
    if (!okay) throw std::runtime_error(reason);
}
GLuint compile(GLenum type, const std::filesystem::path& path) {
    const auto bytes = aw::read(path);
    const auto* text = reinterpret_cast<const char*>(bytes.data());
    const GLint length = GLint(bytes.size());
    const auto shader = glCreateShader(type);
    glShaderSource(shader, 1, &text, &length);
    glCompileShader(shader);
    GLint okay;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &okay);
    require(okay, "Canonical shader compilation failed");
    return shader;
}
struct Vertex {
    float xyuv[4];
    std::uint32_t color;
    std::uint32_t padding[3];
};
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        require(aw_renderer_init(argv[1]), "Renderer initialization failed");
        struct Shutdown { ~Shutdown() { aw_renderer_shutdown(); } } shutdown;
        const auto cache = std::filesystem::path(argv[1]);
        const GLuint vertex = compile(GL_VERTEX_SHADER, cache / "628.glsl");
        const GLuint fragment = compile(GL_FRAGMENT_SHADER, cache / "553.glsl");
        const GLuint original = glCreateProgram();
        glAttachShader(original, vertex);
        glAttachShader(original, fragment);
        glLinkProgram(original);
        GLint okay;
        glGetProgramiv(original, GL_LINK_STATUS, &okay);
        require(okay, "Canonical atlas-sum program link failed");
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        glUseProgram(original);
        glUniform1i(glGetUniformLocation(original, "separated_lights"), 0);
        glUniform1f(glGetUniformLocation(original, "aw_clip_y"), -1);

        CPU cpu{};
        std::array<std::uint64_t, 16> stack{};
        cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
        auto call = [&](unsigned offset) {
            require(aw_render_call(&cpu, offset), "Missing renderer callback");
        };
        cpu.rdx = cpu.r8 = 1;
        stack[8] = 15;
        call(0x158); // Overwrite, full color mask.
        const auto blend = cpu.rax;
        const auto shader_bytes = aw::read(cache / "553.bin");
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
        GLint transformed;
        glGetIntegerv(GL_CURRENT_PROGRAM, &transformed);
        const auto active = glGetUniformLocation(GLuint(transformed), "aw_active_lights");
        require(active >= 0, "Production atlas shader was not transformed");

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
            return handle;
        };
        const std::array<float, 4> size{320, 180, 0, 0};
        const std::array<std::uint32_t, 4> uv_size{1, 1, 0, 0};
        buffer(2, size.data(), sizeof size);
        buffer(3, uv_size.data(), sizeof uv_size);
        std::array<std::byte, 1408> globals{};
        const auto frame_buffer = buffer(0, globals.data(), globals.size());
        const std::array<Vertex, 6> vertices{{
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{0, 180, 0, 1}, 0xffffffff, {}},
            {{320, 180, 1, 1}, 0xffffffff, {}}, {{320, 0, 1, 0}, 0xffffffff, {}},
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{320, 180, 1, 1}, 0xffffffff, {}}}};
        call(0x218);
        std::memcpy(reinterpret_cast<void*>(cpu.rax), vertices.data(), sizeof vertices);
        stack[0] = 0x140104875ull;
        cpu.rax = vertices.size();
        call(0x220);
        const std::array<float, 4> black{0, 0, 0, 1};
        auto target = [&](const char* name) {
            cpu.rcx = reinterpret_cast<std::uintptr_t>(name);
            cpu.rdx = 0;
            cpu.r8 = 320;
            cpu.r9 = 180;
            stack[5] = reinterpret_cast<std::uintptr_t>(black.data());
            call(0x1d0);
            return cpu.rax;
        };
        const std::array<std::uint64_t, 2> outputs{target("Atlas Test"), target("Shadow Mask")};
        unsigned comparisons = 0, negative_controls = 0;
        std::uint64_t pixels_checked = 0;
        for (unsigned divisor : {1u, 2u}) {
            const unsigned width = 1280 / divisor, height = 720 / divisor;
            std::vector<unsigned char> pixels(std::size_t(width) * height * 4);
            cpu.rcx = reinterpret_cast<std::uintptr_t>(pixels.data());
            cpu.rdx = width;
            cpu.r8 = height;
            call(0x1d8);
            const auto atlas = cpu.rax;
            for (unsigned pattern = 0; pattern < 4; ++pattern) {
                for (int requested = 0; requested <= 19; ++requested) {
                    // Additional cases exercise outside-room fallback and both clamps.
                    const bool in_room = requested != 17;
                    const int packed_count = requested == 19 ? 99 : requested == 18 ? -7 : requested == 17 ? 0 : requested;
                    const int count = in_room ? std::clamp(packed_count, 0, 16) : 16;
                    for (unsigned y = 0; y < height; ++y) {
                        for (unsigned x = 0; x < width; ++x) {
                            const unsigned cell = (y / (height / 4)) * 4 + x / (width / 4);
                            const auto offset = (std::size_t(y) * width + x) * 4;
                            for (unsigned lane = 0; lane < 3; ++lane)
                                pixels[offset + lane] = cell < unsigned(count)
                                    ? (pattern == 0 ? 0 : (cell * (lane + 1) + x / 3 + y / 5 + pattern) % 13)
                                    : 0;
                            pixels[offset + 3] = cell < unsigned(count)
                                ? (pattern == 0 ? 0 : (cell * 17 + x + y) % 256) : 255;
                        }
                    }
                    cpu.rcx = atlas;
                    cpu.rdx = reinterpret_cast<std::uintptr_t>(pixels.data());
                    cpu.r8 = width;
                    cpu.r9 = height;
                    call(0x1e0);
                    cpu.rcx = 0;
                    cpu.rdx = atlas;
                    call(0x1c0);
                    std::memcpy(globals.data() + 1404, &packed_count, sizeof packed_count);
                    cpu.rcx = frame_buffer;
                    cpu.rdx = reinterpret_cast<std::uintptr_t>(globals.data());
                    cpu.r8 = globals.size();
                    call(0x1f0);
                    aw_renderer_handheld_room(in_room);
                    for (unsigned output = 0; output < outputs.size(); ++output) {
                        cpu.rcx = outputs[output];
                        call(0x1b0);
                        cpu.xmm[0].f[0] = cpu.xmm[1].f[0] = 0;
                        cpu.xmm[2].f[0] = 320;
                        cpu.xmm[3].f[0] = 180;
                        call(0x228);
                        cpu.rcx = pipeline;
                        call(0x188);
                        cpu.rcx = 0;
                        cpu.rdx = 6;
                        call(0x208);
                        GLint observed;
                        glGetUniformiv(GLuint(transformed), active, &observed);
                        require(observed == count, "Actual backend light-count uniform is wrong");
                        const unsigned scale = in_room && output == 1 ? 2 : 1;
                        const unsigned w = 320 / scale, h = 180 / scale;
                        std::vector<unsigned char> candidate(std::size_t(w) * h * 4), baseline(candidate.size());
                        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, candidate.data());
                        glUseProgram(original);
                        glDrawArrays(GL_TRIANGLES, 0, 6);
                        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, baseline.data());
                        require(candidate == baseline, "Atlas sum differs: count=" + std::to_string(count) +
                            " pattern=" + std::to_string(pattern) + " divisor=" + std::to_string(divisor));
                        require(glGetError() == GL_NO_ERROR, "GLES error during atlas comparison");
                        ++comparisons;
                        pixels_checked += std::uint64_t(w) * h;
                    }
                }
            }
            // Demonstrate that opaque unused-cell alpha is a necessary premise.
            std::fill(pixels.begin(), pixels.end(), 0);
            cpu.rcx = atlas;
            cpu.rdx = reinterpret_cast<std::uintptr_t>(pixels.data());
            cpu.r8 = width;
            cpu.r9 = height;
            call(0x1e0);
            std::memset(globals.data(), 0, globals.size());
            cpu.rcx = frame_buffer;
            cpu.rdx = reinterpret_cast<std::uintptr_t>(globals.data());
            cpu.r8 = globals.size();
            call(0x1f0);
            aw_renderer_handheld_room(1);
            cpu.rcx = outputs[0];
            call(0x1b0);
            cpu.rcx = pipeline;
            call(0x188);
            cpu.rcx = 0;
            cpu.rdx = 6;
            call(0x208);
            std::array<unsigned char, 4> candidate{}, baseline{};
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, candidate.data());
            glUseProgram(original);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, baseline.data());
            require(candidate != baseline && candidate[3] == 255 && baseline[3] == 0,
                    "Invalid transparent-clear negative control was not detected");
            ++negative_controls;
        }
        glDeleteProgram(original);
        std::printf("PASS %u exact production-vs-canonical atlas comparisons, %llu pixels, %u alpha-clear negative controls\n",
            comparisons, static_cast<unsigned long long>(pixels_checked), negative_controls);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
