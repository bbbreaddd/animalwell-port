#pragma once

#include "assets.hpp"

#include <GLES3/gl31.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace aw {
class ProgramBinaryCache {
public:
  void init(const std::filesystem::path &prepared, bool handheld) {
    const char *override = std::getenv("AW_SHADER_PROGRAM_CACHE");
    if (override ? !*override : !handheld)
      return;
    GLint count = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &count);
    if (count <= 0)
      return;
    formats.resize(count);
    glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, formats.data());
    for (auto name : {GL_VENDOR, GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION}) {
      const auto *value = glGetString(name);
      if (!value)
        return;
      driver += sha256(bytes(reinterpret_cast<const char *>(value)));
    }
    directory = override ? std::filesystem::path(override)
                         : prepared.parent_path() / "compiled-shaders";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error)
      directory.clear();
  }

  std::filesystem::path path(std::string_view vertex, std::string_view fragment) const {
    if (directory.empty())
      return {};
    return directory / sha256(bytes(driver + sha256(bytes(vertex)) + sha256(bytes(fragment))));
  }

  GLuint load(const std::filesystem::path &file) {
    if (file.empty())
      return 0;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    if (size <= digest_size + format_size || size > digest_size + format_size + max_binary_size)
      return 0;
    std::string digest(digest_size, '\0');
    Bytes data(static_cast<size_t>(size) - digest_size);
    input.seekg(0);
    if (!input.read(digest.data(), digest.size()) ||
        !input.read(reinterpret_cast<char *>(data.data()), data.size()) ||
        digest_for(file, data) != digest)
      return 0;
    const auto format = static_cast<GLenum>(le(data, 0, format_size));
    for (const GLint supported : formats) {
      if (static_cast<GLenum>(supported) != format)
        continue;
      const GLuint program = glCreateProgram();
      if (!program)
        return 0;
      glProgramBinary(program, format, data.data() + format_size,
                      static_cast<GLsizei>(data.size() - format_size));
      GLint linked = GL_FALSE;
      glGetProgramiv(program, GL_LINK_STATUS, &linked);
      if (linked) {
        ++hits;
        return program;
      }
      glGetError();
      glDeleteProgram(program);
      break;
    }
    return 0;
  }

  void save(const std::filesystem::path &file, GLuint program) {
    if (file.empty())
      return;
    ++source_links;
    GLint length = 0;
    glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
    if (length <= 0 || length > max_binary_size)
      return;
    Bytes data(format_size + length);
    GLenum format = 0;
    GLsizei written = 0;
    glGetProgramBinary(program, length, &written, &format, data.data() + format_size);
    if (written <= 0 || written > length)
      return;
    data.resize(format_size + written);
    for (unsigned i = 0; i < format_size; ++i)
      data[i] = static_cast<uint8_t>(format >> (8 * i));
    const auto digest = digest_for(file, data);

    // A reader must only ever see a complete program, including across launches.
    auto temp = file.string() + ".tmp-XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0)
      return;
    if (auto *output = fdopen(fd, "wb")) {
      const bool complete = fwrite(digest.data(), 1, digest.size(), output) == digest.size() &&
                            fwrite(data.data(), 1, data.size(), output) == data.size();
      if (fclose(output) == 0 && complete && rename(temp.c_str(), file.c_str()) == 0)
        return;
    } else {
      close(fd);
    }
    unlink(temp.c_str());
  }

  void report() const {
    if (!directory.empty())
      std::fprintf(stderr, "Shader program cache: hits=%u source_links=%u\n", hits, source_links);
  }

private:
  static constexpr int digest_size = 64, format_size = 4, max_binary_size = 16 * 1024 * 1024;
  static std::span<const uint8_t> bytes(std::string_view value) {
    return {reinterpret_cast<const uint8_t *>(value.data()), value.size()};
  }
  static std::string digest_for(const std::filesystem::path &file, std::span<const uint8_t> data) {
    return sha256(bytes(file.filename().string() + sha256(data)));
  }
  std::filesystem::path directory;
  std::string driver;
  std::vector<GLint> formats;
  unsigned hits = 0, source_links = 0;
};
} // namespace aw
