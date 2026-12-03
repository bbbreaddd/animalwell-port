#include "assets.hpp"
#include "cpu.h"
#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include <GLES3/gl31.h>
#include <sys/mman.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Counts {
    unsigned active_texture{}, texture{}, uniform{}, viewport{}, scissor{};
    unsigned array_buffer{}, attributes{}, draws{};
    unsigned uniform_buffer{}, sampler{}, sampler_uniform{};
} counts;
bool measuring;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Vertex {
    float xyuv[4];
    std::uint32_t color;
    std::uint32_t padding[3];
};
using Pixel = std::array<unsigned char, 4>;
}

extern "C" void __real_glActiveTexture(GLenum);
extern "C" void __wrap_glActiveTexture(GLenum unit) {
    if (measuring) ++counts.active_texture;
    __real_glActiveTexture(unit);
}
extern "C" void __real_glBindTexture(GLenum, GLuint);
extern "C" void __wrap_glBindTexture(GLenum target, GLuint texture) {
    if (measuring) ++counts.texture;
    __real_glBindTexture(target, texture);
}
extern "C" void __real_glUniform1f(GLint, GLfloat);
extern "C" void __wrap_glUniform1f(GLint location, GLfloat value) {
    if (measuring) ++counts.uniform;
    __real_glUniform1f(location, value);
}
extern "C" void __real_glUniform2f(GLint, GLfloat, GLfloat);
extern "C" void __wrap_glUniform2f(GLint location, GLfloat x, GLfloat y) {
    if (measuring) ++counts.uniform;
    __real_glUniform2f(location, x, y);
}
extern "C" void __real_glViewport(GLint, GLint, GLsizei, GLsizei);
extern "C" void __wrap_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) {
    if (measuring) ++counts.viewport;
    __real_glViewport(x, y, w, h);
}
extern "C" void __real_glScissor(GLint, GLint, GLsizei, GLsizei);
extern "C" void __wrap_glScissor(GLint x, GLint y, GLsizei w, GLsizei h) {
    if (measuring) ++counts.scissor;
    __real_glScissor(x, y, w, h);
}
extern "C" void __real_glBindBuffer(GLenum, GLuint);
extern "C" void __wrap_glBindBuffer(GLenum target, GLuint buffer) {
    if (measuring && target == GL_ARRAY_BUFFER) ++counts.array_buffer;
    __real_glBindBuffer(target, buffer);
}
extern "C" void __real_glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean,
                                             GLsizei, const void*);
extern "C" void __wrap_glVertexAttribPointer(GLuint i, GLint size, GLenum type,
                                             GLboolean normalized, GLsizei stride,
                                             const void* pointer) {
    if (measuring) ++counts.attributes;
    __real_glVertexAttribPointer(i, size, type, normalized, stride, pointer);
}
extern "C" void __real_glDrawArrays(GLenum, GLint, GLsizei);
extern "C" void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    if (measuring) ++counts.draws;
    __real_glDrawArrays(mode, first, count);
}

extern "C" void __real_glBindBufferBase(GLenum, GLuint, GLuint);
extern "C" void __wrap_glBindBufferBase(GLenum target, GLuint index, GLuint buffer) {
    if (measuring && target == GL_UNIFORM_BUFFER) ++counts.uniform_buffer;
    __real_glBindBufferBase(target, index, buffer);
}
extern "C" void __real_glBindSampler(GLuint, GLuint);
extern "C" void __wrap_glBindSampler(GLuint unit, GLuint sampler) {
    if (measuring) ++counts.sampler;
    __real_glBindSampler(unit, sampler);
}
extern "C" void __real_glUniform1i(GLint, GLint);
extern "C" void __wrap_glUniform1i(GLint location, GLint value) {
    if (measuring) ++counts.sampler_uniform;
    __real_glUniform1i(location, value);
}

int main(int argc, char** argv) {
    if (argc < 2 || argc > 4) return 2;
    bool expect_cache = true, best = false;
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--allow-uncached") expect_cache = false;
        else if (std::string(argv[i]) == "--best") best = true;
        else return 2;
    }
    try {
        void* page = mmap(reinterpret_cast<void*>(0x14209b000ull), 4096,
            PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        require(page != MAP_FAILED, "Cannot map fixture fullscreen quad");
        struct Mapping { void* p; ~Mapping() { munmap(p, 4096); } } mapping{page};
        std::array<Vertex, 6> vertices{{
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{0, 180, 0, 1}, 0xffffffff, {}},
            {{320, 180, 1, 1}, 0xffffffff, {}}, {{320, 0, 1, 0}, 0xffffffff, {}},
            {{0, 0, 0, 0}, 0xffffffff, {}}, {{320, 180, 1, 1}, 0xffffffff, {}}}};
        std::memcpy(reinterpret_cast<void*>(0x14209b600ull), vertices.data(), sizeof vertices);
        require(aw_renderer_init(argv[1]), "Renderer initialization failed");
        struct Shutdown { ~Shutdown() { aw_renderer_shutdown(); } } shutdown;
        aw_set_graphics_quality(best ? 2 : 1);
        aw_renderer_handheld_room(1);
        CPU cpu{};
        std::array<std::uint64_t, 16> stack{};
        cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
        auto call = [&](unsigned offset) {
            require(aw_render_call(&cpu, offset), "Missing renderer callback");
        };
        cpu.rdx = cpu.r8 = 1;
        stack[8] = 15;
        call(0x158); // Overwrite blend, full RGBA mask.
        const auto blend = cpu.rax;
        auto pipeline = [&](unsigned asset) {
            const auto bytes = aw::read(std::filesystem::path(argv[1]) /
                                        (std::to_string(asset) + ".bin"));
            cpu.rcx = reinterpret_cast<std::uintptr_t>(bytes.data());
            cpu.rdx = bytes.size();
            call(0x168);
            cpu.rcx = cpu.rax;
            cpu.rdx = blend;
            cpu.r8 = cpu.r9 = 0;
            call(0x180);
            return cpu.rax;
        };
        const auto copy = pipeline(548), combine = pipeline(554), coordinates = pipeline(572);
        auto select = [&](std::uint64_t handle) { cpu.rcx = handle; call(0x188); };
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
        const std::array<float, 4> logical{320, 180, 0, 0};
        const std::array<std::uint32_t, 4> uv{1, 1, 0, 0};
        uniform(2, logical.data());
        uniform(3, uv.data());
        auto texture = [&](Pixel pixel) {
            cpu.rcx = reinterpret_cast<std::uintptr_t>(pixel.data());
            cpu.rdx = cpu.r8 = 1;
            call(0x1d8);
            return cpu.rax;
        };
        auto bind_texture = [&](unsigned slot, std::uint64_t handle) {
            cpu.rcx = slot;
            cpu.rdx = handle;
            call(0x1c0);
        };
        auto upload_texture = [&](std::uint64_t handle, Pixel color, unsigned dimension) {
            const std::vector<Pixel> pixels(dimension * dimension, color);
            cpu.rcx = handle;
            cpu.rdx = reinterpret_cast<std::uintptr_t>(pixels.data());
            cpu.r8 = cpu.r9 = dimension;
            call(0x1e0);
        };
        auto make_target = [&](const char* name, unsigned w, unsigned h) {
            const std::array<float, 4> black{};
            cpu.rcx = reinterpret_cast<std::uintptr_t>(name);
            cpu.rdx = 0;
            cpu.r8 = w;
            cpu.r9 = h;
            stack[5] = reinterpret_cast<std::uintptr_t>(black.data());
            call(0x1d0);
            return cpu.rax;
        };
        auto viewport = [&](float x, float y, float w, float h) {
            cpu.xmm[0].f[0] = x;
            cpu.xmm[1].f[0] = y;
            cpu.xmm[2].f[0] = w;
            cpu.xmm[3].f[0] = h;
            call(0x228);
        };
        auto upload = [&] {
            call(0x218);
            std::memcpy(reinterpret_cast<void*>(cpu.rax), vertices.data(), sizeof vertices);
            stack[0] = 0x140104875ull;
            cpu.rax = vertices.size();
            call(0x220);
        };
        auto draw = [&] { cpu.rcx = 0; cpu.rdx = 6; call(0x208); };
        unsigned pixel_checks = 0;
        auto check_pixels = [&](Pixel expected, const char* label) {
            std::array<Pixel, 64> pixels{};
            glReadPixels(0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            for (auto pixel : pixels) require(pixel == expected, label);
            require(glGetError() == GL_NO_ERROR, "GLES error during pixel validation");
            ++pixel_checks;
        };
        const auto a = texture({17, 31, 53, 79});
        const auto b = texture({89, 101, 127, 149});
        const auto c = texture({157, 173, 191, 211});
        bind_texture(0, a);
        bind_texture(3, a);
        bind_texture(2, b);
        bind_texture(5, c);
        const auto target = make_target("State test", 8, 8);
        cpu.rcx = target;
        call(0x1b0);
        viewport(0, 0, 8, 8);
        upload();
        select(combine);
        draw();
        check_pixels({255, 79, 149, 211}, "Initial three-sampler result differs");
        counts = {};
        measuring = true;
        for (unsigned i = 0; i < 100; ++i) draw();
        measuring = false;
        check_pixels({255, 79, 149, 211}, "Repeated three-sampler result differs");
        const auto repeated = counts;
        require(repeated.draws == 100, "State reuse omitted actual draw calls");
        if (expect_cache)
            require(repeated.active_texture + repeated.texture + repeated.uniform +
                    repeated.viewport + repeated.scissor + repeated.array_buffer +
                    repeated.attributes + repeated.uniform_buffer + repeated.sampler +
                    repeated.sampler_uniform == 0, "Repeated state reached the GLES driver");

        // Creation and both upload paths bind on the current texture unit.
        // They must invalidate bindings even when the resource is not sampled.
        const auto unrelated = texture({1, 2, 3, 4});
        draw();
        check_pixels({255, 79, 149, 211}, "Texture creation left a stale sampler binding");
        upload_texture(unrelated, {5, 6, 7, 8}, 1);
        draw();
        check_pixels({255, 79, 149, 211}, "Unrelated upload left a stale sampler binding");
        upload_texture(a, {23, 47, 71, 97}, 1);
        draw();
        check_pixels({255, 97, 149, 211}, "Same-size upload left stale pixels");
        select(copy);
        draw();
        check_pixels({23, 47, 71, 97}, "Pipeline switch did not restore its texture units");
        upload_texture(a, {29, 59, 89, 113}, 2);
        draw();
        check_pixels({29, 59, 89, 113}, "Texture reallocation left a stale GPU name");
        select(combine);
        draw();
        check_pixels({255, 113, 149, 211}, "Three-sampler switch after reallocation failed");

        // Replace a program after its coordinate/sampler caches have warmed.
        // The new GL program must initialize its own uniforms on first use.
        const auto replacement_bytes = aw::read(std::filesystem::path(argv[1]) / "554.bin");
        cpu.rcx = reinterpret_cast<std::uintptr_t>(replacement_bytes.data());
        cpu.rdx = replacement_bytes.size();
        call(0x168);
        const auto replacement_shader = cpu.rax;
        auto replaced_handle = combine;
        cpu.rcx = reinterpret_cast<std::uintptr_t>(&replaced_handle);
        cpu.rdx = replacement_shader;
        cpu.r8 = blend;
        cpu.r9 = 0;
        stack[5] = 0;
        GLint previous_program;
        glGetIntegerv(GL_CURRENT_PROGRAM, &previous_program);
        call(0x198);
        require(replaced_handle == combine, "Warm program replacement changed its handle");
        GLint replacement_program;
        glGetIntegerv(GL_CURRENT_PROGRAM, &replacement_program);
        require(previous_program != replacement_program, "Warm program was not replaced");
        cpu.rcx = target;
        call(0x1a0);
        draw();
        check_pixels({255, 113, 149, 211}, "Warm replacement inherited stale uniform caches");

        // Fullscreen and rotating shared buffers use one VAO. Switching either
        // source must update its captured buffer, not just GL_ARRAY_BUFFER.
        const auto white = texture({255, 255, 255, 255});
        bind_texture(0, white);
        select(copy);
        for (unsigned i = 0; i < 8; ++i) {
            const Pixel expected{static_cast<unsigned char>(31 + i * 17),
                                 static_cast<unsigned char>(207 - i * 13), 83, 255};
            std::uint32_t packed;
            std::memcpy(&packed, expected.data(), 4);
            for (auto& vertex : vertices) vertex.color = packed;
            upload();
            draw();
            check_pixels(expected, "Rotating shared VBO retained old attributes");
            call(0x210);
            check_pixels({255, 255, 255, 255}, "Fullscreen VBO retained shared attributes");
            draw();
            check_pixels(expected, "Shared VBO retained fullscreen attributes");
        }

        // Query actual program values through full/half target and backbuffer
        // transitions, including fractional viewport/scissor rounding.
        bind_texture(1, texture({0, 0, 0, 255}));
        select(coordinates);
        const auto scaled = make_target("Shadow Mask", 320, 180);
        unsigned coordinate_checks = 0;
        auto check_coordinates = [&](std::array<GLint, 4> expected_viewport,
                                     std::array<GLint, 4> expected_scissor,
                                     float scale, float clip, float offset, float sign) {
            std::array<GLint, 4> actual{};
            glGetIntegerv(GL_VIEWPORT, actual.data());
            require(actual == expected_viewport, "Actual viewport was stale");
            glGetIntegerv(GL_SCISSOR_BOX, actual.data());
            require(actual == expected_scissor, "Actual scissor was stale");
            GLint program;
            glGetIntegerv(GL_CURRENT_PROGRAM, &program);
            for (const auto& [name, expected] : std::array<std::pair<const char*, std::array<float, 2>>, 3>{{
                {"aw_fragment_scale", {scale, scale}}, {"aw_clip_y", {clip, 0}},
                {"aw_fragment_y", {offset, sign}}}}) {
                const auto location = glGetUniformLocation(GLuint(program), name);
                if (location < 0 && std::strcmp(name, "aw_fragment_scale") == 0 && scale == 1)
                    continue; // Canonical/full-quality shaders have no scale injection.
                require(location >= 0, "Coordinate test uniform optimized out");
                std::array<float, 2> observed{};
                glGetUniformfv(GLuint(program), location, observed.data());
                require(observed == expected, "Actual program coordinate uniform was stale");
            }
            require(glGetError() == GL_NO_ERROR, "GLES error during coordinate validation");
            ++coordinate_checks;
        };
        const bool handheld = aw::handheld_profile() == aw::HandheldProfile::handheld;
        for (unsigned quality : {1u, 2u, 1u}) {
            aw_set_graphics_quality(quality);
            aw_renderer_handheld_room(1);
            cpu.rcx = scaled;
            call(0x1b0);
            viewport(0, 0, 320, 180);
            draw();
            const int divisor = handheld && quality != 2 ? 2 : 1;
            check_coordinates({0, 0, 320 / divisor, 180 / divisor},
                              {0, 0, 320 / divisor, 180 / divisor},
                              float(divisor), -1, 0, 1);
        }
        call(0x1b8);
        unsigned drawable_width, drawable_height;
        aw_renderer_dimensions(&drawable_width, &drawable_height);
        viewport(10.25f, 8.75f, 12.5f, 10.5f);
        draw();
        check_coordinates({10, int(drawable_height) - 19, 12, 10},
                          {10, int(drawable_height) - 19, 12, 11},
                          1, 1, float(drawable_height), -1);
        cpu.rcx = scaled;
        call(0x1b0);
        viewport(0, 0, 320, 180);
        draw();
        const int divisor = handheld ? 2 : 1;
        check_coordinates({0, 0, 320 / divisor, 180 / divisor},
                          {0, 0, 320 / divisor, 180 / divisor},
                          float(divisor), -1, 0, 1);
        std::printf("PASS %u exact pixel comparisons, %u coordinate transitions; "
                    "100 repeated draws: active_texture=%u texture=%u coordinate_uniforms=%u "
                    "viewport=%u scissor=%u array_buffer=%u attributes=%u "
                    "uniform_buffer=%u sampler=%u sampler_uniforms=%u draws=%u\n",
            pixel_checks, coordinate_checks, repeated.active_texture, repeated.texture,
            repeated.uniform, repeated.viewport, repeated.scissor, repeated.array_buffer,
            repeated.attributes, repeated.uniform_buffer, repeated.sampler,
            repeated.sampler_uniform, repeated.draws);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
