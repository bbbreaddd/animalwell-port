#include "cpu.h"
#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include <GLES3/gl31.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
unsigned uploads;
void require(bool okay, const std::string& reason) {
    if (!okay) throw std::runtime_error(reason);
}
}
extern "C" void __real_glBufferSubData(GLenum, GLintptr, GLsizeiptr, const void*);
extern "C" void __wrap_glBufferSubData(GLenum target, GLintptr offset,
                                      GLsizeiptr size, const void* data) {
    ++uploads;
    __real_glBufferSubData(target, offset, size, data);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        require(aw_renderer_init(argv[1]), "Renderer initialization failed");
        struct Shutdown { ~Shutdown() { aw_renderer_shutdown(); } } shutdown;
        CPU cpu{};
        std::array<std::uint64_t, 16> stack{};
        cpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data());
        auto call = [&](unsigned offset) {
            require(aw_render_call(&cpu, offset), "Missing renderer callback");
        };
        const bool profile = aw::handheld_profile() == aw::HandheldProfile::handheld;
        struct Buffer { std::uint64_t handle; GLuint gpu; };
        auto make = [&] {
            cpu.rcx = 32;
            call(0x1f8);
            GLint name;
            glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &name);
            require(name != 0, "Buffer creation did not allocate GPU storage");
            return Buffer{cpu.rax, GLuint(name)};
        };
        unsigned checks = 0, expected_skips = 0;
        auto upload = [&](Buffer buffer, const auto& data, unsigned size,
                          bool may_skip, const char* label) {
            const auto before = uploads;
            cpu.rcx = buffer.handle;
            cpu.rdx = reinterpret_cast<std::uintptr_t>(data.data());
            cpu.r8 = size;
            call(0x1f0);
            const bool skip = may_skip && profile;
            require(uploads - before == (skip ? 0u : 1u),
                    std::string(label) + ": wrong actual GPU upload count");
            expected_skips += skip;
            ++checks;
        };
        auto contents = [&](Buffer buffer, const auto& expected, unsigned size,
                            const char* label) {
            glBindBuffer(GL_COPY_READ_BUFFER, buffer.gpu);
            const void* bytes = glMapBufferRange(GL_COPY_READ_BUFFER, 0, size, GL_MAP_READ_BIT);
            require(bytes != nullptr, std::string(label) + ": GPU read mapping failed");
            const bool same = std::memcmp(bytes, expected.data(), size) == 0;
            require(glUnmapBuffer(GL_COPY_READ_BUFFER) == GL_TRUE, "GPU read unmap failed");
            require(same, std::string(label) + ": actual GPU bytes differ");
            require(glGetError() == GL_NO_ERROR, "GLES error during buffer validation");
        };
        const std::array<unsigned char, 32> zero{};
        aw_renderer_handheld_room(1);
        const auto buffer = make();
        upload(buffer, zero, 16, false, "Initial zero prefix must initialize undefined GPU storage");
        contents(buffer, zero, 16, "Initial zero prefix");
        upload(buffer, zero, 16, true, "Repeated zero prefix");
        upload(buffer, zero, 32, false, "Larger zero prefix must initialize the untouched tail");
        contents(buffer, zero, 32, "Larger zero prefix");
        upload(buffer, zero, 32, true, "Repeated complete zeros");

        auto expected = zero;
        for (unsigned i = 0; i < 8; ++i) expected[i] = static_cast<unsigned char>(31 + i);
        upload(buffer, expected, 8, false, "Changed prefix");
        contents(buffer, expected, 32, "Changed prefix preserves initialized zero tail");
        upload(buffer, expected, 8, true, "Repeated changed prefix");
        upload(buffer, expected, 32, true, "Complete matching prefix after a partial write");

        for (unsigned i = 0; i < expected.size(); ++i)
            expected[i] = static_cast<unsigned char>(i * 7 + 1);
        upload(buffer, expected, 32, false, "Changed complete buffer");
        contents(buffer, expected, 32, "Complete patterned buffer");
        for (unsigned i = 0; i < 16; ++i) expected[i] ^= 0x55;
        upload(buffer, expected, 16, false, "Partial replacement");
        contents(buffer, expected, 32, "Partial replacement preserves nonzero tail");
        upload(buffer, expected, 16, true, "Repeated partial replacement");
        upload(buffer, expected, 32, true, "Full comparison retains the nonzero tail");
        contents(buffer, expected, 32, "Repeated upload leaves actual GPU contents intact");

        aw_renderer_handheld_room(0);
        upload(buffer, expected, 32, false, "Room exit retains canonical upload behavior");
        contents(buffer, expected, 32, "Canonical upload after room exit");
        const auto outside = make();
        upload(outside, zero, 32, false, "Canonical zero initialization");
        contents(outside, zero, 32, "Canonical zero initialization");
        aw_renderer_handheld_room(1);
        upload(outside, zero, 32, true, "Canonical writes also establish the initialized prefix");
        contents(outside, zero, 32, "Entry after a canonical upload");
        aw_renderer_handheld_room(0);
        upload(outside, zero, 16, false, "Repeated partial upload outside the first room");
        contents(outside, zero, 32, "Canonical partial upload preserves the tail");
        std::printf("PASS %u upload decisions, %u actual GL uploads, %u exact repeats suppressed; GPU initialization and partial tails verified by read mapping\n",
            checks, uploads, expected_skips);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
