#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include "program_binary_cache.hpp"
#include "assets.hpp"
#include "shader_domains.hpp"
#include "cpu.h"
#include <GLES3/gl31.h>
#include <SDL.h>
#include <array>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
struct Blend {
  std::array<uint32_t, 8> arguments;
};
struct Shader {
  unsigned asset;
};
struct UniformBinding {
  unsigned game, binding;
  size_t size;
};
struct SamplerBinding {
  unsigned texture, sampler, unit;
  GLint location;
};
struct Pipeline {
  GLuint program;
  unsigned asset = 0;
  GLint clip_y = -1, fragment_y = -1, fragment_scale = -1;
  std::unique_ptr<Pipeline> finite_field;
  std::unique_ptr<Pipeline> intro_field;
  std::unique_ptr<Pipeline> compact;
  std::unique_ptr<Pipeline> full_quality;
  bool sampler_units_initialized = false;
  bool coordinate_uniforms_initialized = false;
  std::array<float, 5> coordinate_uniforms{};
  GLint active_lights = -1;
  int previous_active_lights = -1;
  size_t blend;
  unsigned format, primitive;
  std::vector<UniformBinding> uniforms;
  std::vector<SamplerBinding> samplers;
};
struct Texture {
  // Game code reads width/height directly; the remaining 52 bytes are opaque.
  std::array<uint8_t, 56> descriptor{};
  GLuint texture = 0, framebuffer = 0;
  unsigned format = 0, physical_width = 0, physical_height = 0;
  bool stored_zero = false;
  bool pending_clear = false;
  std::array<float,4> pending_color{};
  bool handheld_light_target = false;
};
constexpr std::size_t shared_vertex_buffer_bytes = 2457600;

struct Buffer {
  GLuint gpu = 0;
  aw::Bytes bytes;
  std::size_t initialized_prefix = 0;
};
bool handheld_option(const char *name) {
  if (const char *value = std::getenv(name))
    return std::strcmp(value, "0") != 0;
  return aw::readable_profile_active();
}

struct Renderer {
  aw::ProgramBinaryCache program_cache;
  bool draw_frame = true;
  bool handheld_room = false;
  bool compact_active = false;
  bool intro_scene = false;
  bool defer_targets = aw::handheld_profile() == aw::HandheldProfile::handheld;
  bool defer_clear = std::getenv("AW_DEFER_CLEAR") != nullptr ||
                     aw::handheld_profile() == aw::HandheldProfile::handheld;
  uint64_t requested_clears = 0, materialized_clears = 0, replaced_clears = 0;
  uint64_t clear_bind_changes = 0;
  bool defer_bindings = std::getenv("AW_DEFER_BINDINGS") != nullptr ||
                        aw::handheld_profile() == aw::HandheldProfile::handheld;
  bool ring_vbo = handheld_option("AW_VBO_RING");
  std::array<GLuint, 3> ring_buffers{};
  std::array<GLsync, 3> ring_fences{};
  unsigned ring_slot = 0;
  bool ring_initialized = false;
  uint64_t ring_checks = 0, ring_busy = 0;
  double ring_wait_ms = 0, map_wall_ms = 0, upload_wall_ms = 0;
  bool direct_map = handheld_option("AW_DIRECT_MAP");
  bool prefix_upload = handheld_option("AW_PREFIX_UPLOAD");
  size_t uploaded_vertex_bytes = 0;
  uint64_t upload_bytes_window = 0, upload_full_bytes_window = 0;
  uint64_t upload_calls_window = 0, vertex_count_window = 0, max_vertex_count_window = 0;
  bool zero_fields = handheld_option("AW_ZERO_FIELDS");
  bool finite_field = handheld_option("AW_FINITE_FIELD");
  bool frame_error_checks = std::getenv("AW_FRAME_ERROR_CHECKS") != nullptr ||
                            aw::handheld_profile() == aw::HandheldProfile::handheld;
  std::array<unsigned, 45> zero_skipped{};
  bool profile = std::getenv("AW_PROFILE") != nullptr;
  std::array<double, 0x300> callback_seconds{};
  unsigned profile_frames = 0;
  std::array<bool, 45> described_draws{};
  SDL_Window *window = nullptr;
  SDL_GLContext context = nullptr;
  std::filesystem::path cache;
  std::thread::id owner;
  std::mutex mutex;
  std::vector<Blend> blends;
  std::vector<Shader> shaders;
  std::vector<std::unique_ptr<Pipeline>> pipelines;
  std::vector<std::unique_ptr<Texture>> textures;
  std::vector<std::unique_ptr<Buffer>> buffers;
  std::array<std::string, 45> shader_digests;
  std::array<Buffer *, 4> bound_uniforms{};
  std::array<Texture *, 10> bound_textures{};
  std::array<GLuint, 2> samplers{};
  std::array<GLuint, 24> uniform_bindings{};
  std::array<GLuint, 32> sampler_bindings{};
  std::array<GLuint, 32> texture_bindings{};
  std::array<bool, 32> texture_binding_valid{};
  unsigned active_texture_unit = UINT32_MAX;
  bool coordinates_initialized = false;
  std::array<GLint, 4> applied_viewport{}, applied_scissor{};
  GLuint vertex_layout_buffer = 0;
  Pipeline *pipeline = nullptr;
  Pipeline *canonical_pipeline = nullptr;
  unsigned primitive = 0;
  Texture *target = nullptr;
  Buffer vertices;
  GLuint vao = 0, fullscreen = 0;
  bool mapped = false;
  std::array<float, 4> viewport{};
  std::filesystem::path screenshot;
  uint64_t screenshot_frame = 120, presented_frames = 0;
  unsigned pending_width = 0, pending_height = 0;
};
std::unique_ptr<Renderer> renderer;

void fence_vbo(Renderer &r);
void rotate_vbo(Renderer &r) {
  if (!r.ring_vbo) return;
  if (!r.ring_initialized) {
    r.ring_buffers[0] = r.vertices.gpu;
    glGenBuffers(2, r.ring_buffers.data() + 1);
    for (unsigned i = 1; i < 3; ++i) {
      glBindBuffer(GL_ARRAY_BUFFER, r.ring_buffers[i]);
      glBufferData(GL_ARRAY_BUFFER, shared_vertex_buffer_bytes, nullptr, GL_DYNAMIC_DRAW);
    }
    r.ring_initialized = true;
  } else {
    fence_vbo(r);
    r.ring_slot = (r.ring_slot + 1) % 3;
  }
  GLsync &fence = r.ring_fences[r.ring_slot];
  if (fence) {
    if (r.profile) ++r.ring_checks;
    GLenum status = glClientWaitSync(fence, 0, 0);
    if (status == GL_TIMEOUT_EXPIRED) {
      if (r.profile) ++r.ring_busy;
      const auto begin = r.profile ? std::chrono::steady_clock::now()
                                   : std::chrono::steady_clock::time_point{};
      status = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 2000000000ull);
      if (r.profile)
        r.ring_wait_ms += std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - begin).count();
    }
    if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED)
      throw std::runtime_error("VBO ring slot did not complete within two seconds");
    glDeleteSync(fence); fence = nullptr;
  }
  r.vertices.gpu = r.ring_buffers[r.ring_slot];
}
void fence_vbo(Renderer &r) {
  GLsync &fence = r.ring_fences[r.ring_slot];
  if (fence) glDeleteSync(fence);
  fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!fence) throw std::runtime_error("Cannot fence VBO ring slot");
}

enum class FieldMode { original, finite, intro };

std::string finite_generated_field(const std::string &source, FieldMode mode) {
  // The generated shader inlines the distance field four times, each with
  // seven cylinder distances and 28 smooth unions. Leave shading math strict.
  constexpr std::string_view smooth_union = " * 0.012500000186264514923095703125 + ";
  static const std::regex guarded_reduction(
      R"(isnan\(([[:alnum:]_.]+)\) \? ([[:alnum:]_.]+) : \(isnan\(\2\) \? \1 : ((min|max)\((?:\1, \2|\2, \1)\))\))");
  auto simplify = [&](std::string &line, std::string_view operation) {
    std::smatch match;
    if (!std::regex_search(line, match, guarded_reduction) || match[4].str() != operation)
      return false;
    line.replace(match.position(), match.length(), match[3].str());
    return true;
  };

  std::istringstream input(source);
  std::vector<std::string> lines;
  for (std::string line; std::getline(input, line);)
    lines.push_back(std::move(line));
  unsigned unions = 0, cylinders = 0;
  for (size_t i = 3; i < lines.size(); ++i) {
    if (lines[i].find(smooth_union) == std::string::npos)
      continue;
    size_t overlap = i - 1;
    // One component assignment has a temporary vector declaration before it.
    if (lines[overlap].find("vec4 ") != std::string::npos)
      --overlap;
    if (!simplify(lines[i], "min") || !simplify(lines[overlap], "max") ||
        lines[overlap - 1].find("20.0 - abs(") == std::string::npos)
      throw std::runtime_error("544.glsl: unrecognized smooth union");
    ++unions;
    if (overlap >= 2 && simplify(lines[overlap - 2], "max"))
      ++cylinders;
  }
  if (unions != 112 || cylinders != 28)
    throw std::runtime_error("544.glsl: unexpected distance field layout");

  std::string result;
  result.reserve(source.size());
  for (const auto &line : lines)
    result += line + '\n';
  if (mode != FieldMode::intro) return result;
  // Keep the authored primitive order, step count and shading unchanged.
  const auto field_begin = result.find("        vec3 _120 = -_7826.xyz;");
  const auto field_end = result.find("        vec4 _8714 = _11520;", field_begin);
  const auto normal_begin = result.find("            vec3 _1967 = ", field_end);
  const auto normal_end = result.find("            vec3 _7348 = ", normal_begin);
  if (field_begin == std::string::npos || field_end == std::string::npos ||
      normal_begin == std::string::npos || normal_end == std::string::npos)
    throw std::runtime_error("544.glsl: unrecognized field evaluation sites");
  result.replace(normal_begin, normal_end - normal_begin,
      "            vec4 _5491;\n"
      "            _5491.x = aw_field(_7826.xyz + vec3(0.5, 0.0, 0.0));\n"
      "            _5491.y = aw_field(_7826.xyz + vec3(0.0, 0.5, 0.0));\n"
      "            _5491.z = aw_field(_7826.xyz + vec3(0.0, 0.0, 0.5));\n");
  result.replace(field_begin, field_end - field_begin,
      "        float _1945 = aw_field(_7826.xyz);\n");
  const auto main = result.find("void main()");
  result.insert(main, R"GLSL(
float aw_field(vec3 at) {
    float total = 10000.0;
    for (int i = 0; i < 7; ++i) {
        vec3 delta = vec3(float(i) * 54.0, 0.0, 100.0) - at;
        float distance = max(sqrt(dot(delta.xz, delta.xz)) + (-15.0), abs(delta.y) + (-180.0));
        float overlap = max(20.0 - abs((-total) + distance), 0.0);
        total = (-(overlap * overlap)) * 0.012500000186264514923095703125 + min(distance, total);
    }
    for (int group = 0; group < 7; ++group) {
        int base = 24 + group * 3;
        vec4 a = cb0_0._m0[base], b = cb0_0._m0[base + 1], c = cb0_0._m0[base + 2];
        float nearest_x = min(abs(a.x - at.x), min(abs(b.x - at.x), abs(c.x - at.x)));
        float bound = nearest_x - max(a.w, max(b.w, c.w));
        // The union's support is 20. Within these bounds, one extra unit
        // conservatively covers floating-point error in the distance bound.
        if (nearest_x <= 32768.0 && abs(total) <= 32768.0 && bound > total + 21.0) continue;
        for (int j = 0; j < 3; ++j) {
            vec4 sphere = j == 0 ? a : (j == 1 ? b : c);
            vec3 delta = (-at) + sphere.xyz;
            float distance = sqrt(dot(delta, delta)) + (-sphere.w);
            float overlap = max(20.0 - abs((-total) + distance), 0.0);
            total = (-(overlap * overlap)) * 0.012500000186264514923095703125 + min(distance, total);
        }
    }
    return total;
}
)GLSL");
  return result;
}

std::string shader_source(GLenum type, const std::filesystem::path &path, bool reduced = false, FieldMode field = FieldMode::original) {
  auto data = aw::read(path);
  std::string adjusted(reinterpret_cast<const char *>(data.data()), data.size());
  if (type == GL_FRAGMENT_SHADER && path.filename() == "544.glsl" &&
      field != FieldMode::original) {
    if (adjusted.find("#ifdef AW_FINITE_FIELD") == std::string::npos) {
      adjusted = finite_generated_field(adjusted, field);
    } else {
      const auto version = adjusted.find('\n');
      if (version == std::string::npos)
        throw std::runtime_error("Missing GLSL version");
      adjusted.insert(version + 1, "#define AW_FINITE_FIELD 1\n");
    }
  }
  if (type == GL_FRAGMENT_SHADER && reduced) {
    const std::string original = "return vec4(gl_FragCoord.x, aw_fragment_y.x + aw_fragment_y.y * gl_FragCoord.y, gl_FragCoord.zw);";
    size_t helper = adjusted.find(original);
    if (helper != std::string::npos)
      adjusted.replace(helper, original.size(), "return vec4(gl_FragCoord.x * aw_fragment_scale.x, aw_fragment_y.x + aw_fragment_y.y * gl_FragCoord.y * aw_fragment_scale.y, gl_FragCoord.zw);");
    size_t version = adjusted.find('\n');
    if (version == std::string::npos) throw std::runtime_error("Missing GLSL version");
    std::string scaling = "uniform highp vec2 aw_fragment_scale;\n";
    if (helper == std::string::npos) {
      scaling += "highp vec4 aw_scaled_fragcoord() { return vec4(gl_FragCoord.xy * aw_fragment_scale, gl_FragCoord.zw); }\n"
                 "#define gl_FragCoord aw_scaled_fragcoord()\n";
    }
    adjusted.insert(version + 1, scaling);
  }
  if (type == GL_FRAGMENT_SHADER && reduced &&
      (path.filename() == "543.glsl" || path.filename() == "553.glsl" ||
       path.filename() == "555.glsl")) {
    const std::string readable_loop = "for (int i=0;i<16;++i)";
    const auto readable_position = adjusted.find(readable_loop);
    const bool readable = readable_position != std::string::npos;
    if (readable) {
      adjusted.replace(readable_position, readable_loop.size(),
                       "for (int i=0;i<aw_active_lights;++i)");
    } else {
      // SPIRV-Cross emits the fixed light count as a loop break condition.
      const std::string guard = ">= 16) ? 4294967295u : 0u";
      const auto position = adjusted.find(guard);
      if (position == std::string::npos ||
          adjusted.find(guard, position + guard.size()) != std::string::npos)
        throw std::runtime_error(path.filename().string() + ": unrecognized lighting loop");
      adjusted.replace(position, guard.size(), ">= aw_active_lights) ? 4294967295u : 0u");
    }
    adjusted.insert(adjusted.find('\n') + 1, "uniform int aw_active_lights;\n");
    if (path.filename() == "553.glsl") {
      const std::string output = readable ? "result=sum;" : "o0 = r0;";
      const auto result = adjusted.find(output);
      if (result == std::string::npos)
        throw std::runtime_error("553.glsl: unrecognized light atlas output");
      // Unused atlas cells retain the opaque black clear value.
      adjusted.replace(result, output.size(),
                       std::string(readable ? "sum.a" : "r0.a") +
                           " += float(16-aw_active_lights); " + output);
    }
  }
  return adjusted;
}
GLuint compile(GLenum type, std::string_view text, const std::filesystem::path &path) {
  const char *source = text.data();
  GLint length = text.size();
  GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &source, &length);
  glCompileShader(shader);
  GLint ok;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[8192];
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    glDeleteShader(shader);
    throw std::runtime_error(path.filename().string() + ": " + log);
  }
  return shader;
}
GLuint link_sources(Renderer &r, const std::filesystem::path &fragment_path,
                    std::string_view fragment) {
  const auto vertex_path = r.cache / "628.glsl";
  const auto vertex = shader_source(GL_VERTEX_SHADER, vertex_path);
  const auto binary = r.program_cache.path(vertex, fragment);
  if (const auto program = r.program_cache.load(binary))
    return program;

  GLuint vs = compile(GL_VERTEX_SHADER, vertex, vertex_path), ps = 0, program = 0;
  try {
    ps = compile(GL_FRAGMENT_SHADER, fragment, fragment_path);
    program = glCreateProgram();
    if (!binary.empty())
      glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glAttachShader(program, vs);
    glAttachShader(program, ps);
    glLinkProgram(program);
    GLint ok;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
      char log[8192];
      glGetProgramInfoLog(program, sizeof(log), nullptr, log);
      throw std::runtime_error(log);
    }
    r.program_cache.save(binary, program);
  } catch (...) {
    if (program)
      glDeleteProgram(program);
    if (ps)
      glDeleteShader(ps);
    glDeleteShader(vs);
    throw;
  }
  glDeleteShader(vs);
  glDeleteShader(ps);
  return program;
}
GLuint link(Renderer &r, unsigned asset, bool reduced, FieldMode field) {
  const auto path = r.cache / (std::to_string(asset) + ".glsl");
  return link_sources(r, path, shader_source(GL_FRAGMENT_SHADER, path, reduced, field));
}
template <class T>
T &handle(const std::vector<std::unique_ptr<T>> &objects, uint64_t pointer) {
  for (const auto &object : objects)
    if (reinterpret_cast<uintptr_t>(object.get()) == pointer)
      return *object;
  throw std::runtime_error("Invalid native renderer handle");
}
void load_bindings(Renderer &r, Pipeline &p, unsigned shader) {
  for (unsigned asset : {628u, shader}) {
    std::ifstream input(r.cache / (std::to_string(asset) + ".bindings"));
    std::string line;
    if (!std::getline(input, line) || line != "aw-bindings-v1")
      throw std::runtime_error("Missing shader binding metadata");
    while (std::getline(input, line)) {
      std::istringstream fields(line);
      std::string kind;
      fields >> kind;
      if (kind == "ubo") {
        UniformBinding binding{};
        if (!(fields >> binding.game >> binding.binding >> binding.size) ||
            binding.game > 3 || binding.binding >= 24 || !binding.size)
          throw std::runtime_error("Invalid UBO metadata");
        p.uniforms.push_back(binding);
      } else if (kind == "sampler") {
        SamplerBinding binding{};
        std::string name;
        if (!(fields >> binding.texture >> binding.sampler >> name) ||
            binding.texture > 9 || binding.sampler > 1)
          throw std::runtime_error("Invalid sampler metadata");
        binding.location = glGetUniformLocation(p.program, name.c_str());
        binding.unit = p.samplers.size();
        if (binding.location >= 0)
          p.samplers.push_back(binding);
      } else
        throw std::runtime_error("Unknown shader binding metadata");
    }
  }
  GLint limit;
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &limit);
  if (p.samplers.size() > size_t(limit))
    throw std::runtime_error("Shader requires too many texture units");
}
unsigned shader_asset(Renderer &r, uint64_t pointer, uint32_t size) {
  if (!pointer || !size || size > 1024 * 1024)
    throw std::runtime_error("Invalid shader bytecode length or pointer");
  const auto digest = aw::sha256({reinterpret_cast<const uint8_t *>(pointer), size});
  for (size_t i = 0; i < r.shader_digests.size(); ++i) {
    if (r.shader_digests[i] == digest)
      return unsigned(i + 543);
  }
  throw std::runtime_error("Unrecognized pixel shader bytecode");
}
#include "handheld_materials.hpp"
std::unique_ptr<Pipeline> build_pipeline(Renderer &r, unsigned asset,
                                         uint64_t blend, unsigned format,
                                         unsigned primitive, bool reduced,
                                         FieldMode field = FieldMode::original) {
  auto p = std::make_unique<Pipeline>();
  p->asset = asset;
  p->blend = blend;
  p->format = format;
  p->primitive = primitive;
  p->program = link(r, asset, reduced, field);
  try {
    p->clip_y = glGetUniformLocation(p->program, "aw_clip_y");
    p->fragment_y = glGetUniformLocation(p->program, "aw_fragment_y");
    p->fragment_scale = glGetUniformLocation(p->program, "aw_fragment_scale");
    p->active_lights = glGetUniformLocation(p->program, "aw_active_lights");
    if (p->clip_y < 0)
      throw std::runtime_error("Prepared shader cache lacks native origin "
                               "convention; prepare a current shader cache");
    load_bindings(r, *p, asset);
  } catch (...) {
    glDeleteProgram(p->program);
    throw;
  }
  return p;
}
void delete_pipeline(const Pipeline &p) {
  if (p.compact) glDeleteProgram(p.compact->program);
  if (p.finite_field) glDeleteProgram(p.finite_field->program);
  if (p.intro_field) glDeleteProgram(p.intro_field->program);
  if (p.full_quality) glDeleteProgram(p.full_quality->program);
  glDeleteProgram(p.program);
}
std::unique_ptr<Pipeline> create_pipeline(Renderer &r, uint64_t shader_index,
                                         uint64_t blend, unsigned format,
                                         unsigned primitive) {
  if (shader_index >= r.shaders.size() || blend >= r.blends.size() ||
      format > 4 || primitive > 1)
    throw std::runtime_error("Unsupported pipeline descriptor");
  const auto asset = r.shaders[shader_index].asset;
  const bool reduced = aw::handheld_profile() == aw::HandheldProfile::handheld;
  auto p = build_pipeline(r, asset, blend, format, primitive, reduced);
  try {
    if (asset == 544 && r.finite_field)
      p->finite_field = build_pipeline(r, asset, blend, format, primitive, reduced, FieldMode::finite);
    p->compact = create_compact_pipeline(r, *p);
  } catch (...) {
    delete_pipeline(*p);
    throw;
  }
  return p;
}
Pipeline *select_pipeline(Renderer &r, Pipeline *requested) {
  if (requested && aw::graphics_quality_is_maximum()) {
    if (!requested->full_quality)
      requested->full_quality = build_pipeline(r, requested->asset, requested->blend,
                                               requested->format, requested->primitive, false);
    return requested->full_quality.get();
  }
  if (requested && requested->compact && r.handheld_room && r.compact_active)
    return requested->compact.get();
  return requested;
}
void apply_coordinates(Renderer &r) {
  // Offscreen row zero remains D3D logical top; the window uses GL presentation
  // orientation.
  int width, height;
  if (r.target) {
    width = aw::le(r.target->descriptor, 0, 2);
    height = aw::le(r.target->descriptor, 2, 2);
  } else
    SDL_GL_GetDrawableSize(r.window, &width, &height);
  float sx = r.target ? float(r.target->physical_width) / width : 1.0f;
  float sy = r.target ? float(r.target->physical_height) / height : 1.0f;
  if (r.pipeline) {
    const std::array<float, 5> values{1.0f / sx, 1.0f / sy,
        r.target ? -1.0f : 1.0f, r.target ? 0.0f : float(height),
        r.target ? 1.0f : -1.0f};
    if (!r.pipeline->coordinate_uniforms_initialized ||
        r.pipeline->coordinate_uniforms != values) {
      if (r.pipeline->fragment_scale >= 0)
        glUniform2f(r.pipeline->fragment_scale, values[0], values[1]);
      glUniform1f(r.pipeline->clip_y, values[2]);
      if (r.pipeline->fragment_y >= 0)
        glUniform2f(r.pipeline->fragment_y, values[3], values[4]);
      r.pipeline->coordinate_uniforms = values;
      r.pipeline->coordinate_uniforms_initialized = true;
    }
  }
  const auto &v = r.viewport;
  int y = r.target ? int(v[1]) : height - int(v[1] + v[3]);
  int x0 = int(std::lround(v[0] * sx)), x1 = int(std::lround((v[0] + v[2]) * sx));
  int y0 = int(std::lround(y * sy)), y1 = int(std::lround((y + v[3]) * sy));
  const std::array<GLint, 4> viewport = sx == 1.0f && sy == 1.0f
      ? std::array<GLint, 4>{int(v[0]), y, int(v[2]), int(v[3])}
      : std::array<GLint, 4>{x0, y0, x1 - x0, y1 - y0};
  const std::array<GLint, 4> scissor = sx == 1.0f && sy == 1.0f
      ? std::array<GLint, 4>{int(v[0]), y, int(v[0] + v[2]) - int(v[0]),
                           int(v[1] + v[3]) - int(v[1])}
      : viewport;
  if (!r.coordinates_initialized || r.applied_viewport != viewport)
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
  if (!r.coordinates_initialized || r.applied_scissor != scissor)
    glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
  r.applied_viewport = viewport;
  r.applied_scissor = scissor;
  r.coordinates_initialized = true;
  glEnable(GL_SCISSOR_TEST);
}
void apply_bindings(Renderer &r) {
  if (!r.pipeline)
    return;
  apply_coordinates(r);
  if (r.pipeline->active_lights >= 0) {
    int count = 16;
    const auto* frame = r.bound_uniforms[0];
    if (r.handheld_room && frame && frame->bytes.size() >= 1408) {
      std::int32_t used;
      std::memcpy(&used, frame->bytes.data() + 1404, sizeof used);
      count = std::clamp(used, 0, 16);
    }
    if (count != r.pipeline->previous_active_lights) {
      glUniform1i(r.pipeline->active_lights, count);
      r.pipeline->previous_active_lights = count;
    }
  }
  for (const auto &binding : r.pipeline->uniforms) {
    auto *b = r.bound_uniforms[binding.game];
    if (b) {
      if (b->bytes.size() < binding.size)
        throw std::runtime_error(
            "Constant buffer is smaller than shader declaration");
      if (r.uniform_bindings[binding.binding] != b->gpu) {
        glBindBufferBase(GL_UNIFORM_BUFFER, binding.binding, b->gpu);
        r.uniform_bindings[binding.binding] = b->gpu;
      }
    }
  }
  for (const auto &binding : r.pipeline->samplers) {
    auto *t = r.bound_textures[binding.texture];
    const GLuint texture = t ? t->texture : 0;
    if (!r.texture_binding_valid.at(binding.unit) ||
        r.texture_bindings.at(binding.unit) != texture) {
      if (r.active_texture_unit != binding.unit) {
        glActiveTexture(GL_TEXTURE0 + binding.unit);
        r.active_texture_unit = binding.unit;
      }
      glBindTexture(GL_TEXTURE_2D, texture);
      r.texture_bindings.at(binding.unit) = texture;
      r.texture_binding_valid.at(binding.unit) = true;
    }
    const auto sampler = r.samplers[binding.sampler];
    if (r.sampler_bindings.at(binding.unit) != sampler) {
      glBindSampler(binding.unit, sampler);
      r.sampler_bindings.at(binding.unit) = sampler;
    }
    if (!r.pipeline->sampler_units_initialized)
      glUniform1i(binding.location, binding.unit);
  }
  r.pipeline->sampler_units_initialized = true;
}
void apply_blend(const Blend &b) {
  static constexpr GLenum factors[] = {GL_ZERO,
                                       GL_ONE,
                                       GL_SRC_COLOR,
                                       GL_ONE_MINUS_SRC_COLOR,
                                       GL_DST_COLOR,
                                       GL_ONE_MINUS_DST_COLOR,
                                       GL_SRC_ALPHA,
                                       GL_ONE_MINUS_SRC_ALPHA,
                                       GL_DST_ALPHA,
                                       GL_ONE_MINUS_DST_ALPHA,
                                       GL_SRC_ALPHA_SATURATE};
  static constexpr GLenum operations[] = {
      GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
  auto factor = [&](unsigned n) {
    if (n >= std::size(factors))
      throw std::runtime_error("Unsupported blend factor");
    return factors[n];
  };
  auto op = [&](unsigned n) {
    if (n >= std::size(operations))
      throw std::runtime_error("Unsupported blend operation");
    return operations[n];
  };
  auto &a = b.arguments;
  if (a[0])
    glEnable(GL_BLEND);
  else
    glDisable(GL_BLEND);
  glBlendFuncSeparate(factor(a[1]), factor(a[5]), factor(a[2]), factor(a[6]));
  glBlendEquationSeparate(op(a[3]), op(a[4]));
  glColorMask(a[7] & 1, a[7] & 2, a[7] & 4, a[7] & 8);
}

void materialize_clear(Renderer &r, Texture *target) {
  if (!target || !target->pending_clear) return;
  GLint previous_draw;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw);
  GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), color_mask[4];
  GLfloat clear_color[4];
  glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
  glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_color);
  if (GLuint(previous_draw) != target->framebuffer) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target->framebuffer);
    if (r.profile) ++r.clear_bind_changes;
  }
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  const auto &color = target->pending_color;
  glClearColor(color[0], color[1], color[2], color[3]);
  glClear(GL_COLOR_BUFFER_BIT);
  target->pending_clear = false;
  if (r.profile) ++r.materialized_clears;
  glClearColor(clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
  if (scissor) glEnable(GL_SCISSOR_TEST);
  if (GLuint(previous_draw) != target->framebuffer) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous_draw);
    if (r.profile) ++r.clear_bind_changes;
  }
}
void materialize_all_clears(Renderer &r) {
  for (auto &texture : r.textures) materialize_clear(r, texture.get());
}

void clear_target(Renderer &r, Texture *target, const float *color) {
  static constexpr unsigned components[] = {4, 1, 2, 1, 4};
  bool zero = target != nullptr;
  if (target)
    for (unsigned i = 0; i < components[target->format]; ++i)
      zero = zero && std::bit_cast<uint32_t>(color[i]) == 0;
  if (r.zero_fields && !aw::graphics_quality_is_maximum() && target && target->stored_zero && zero)
    return;
  if (r.defer_clear && target) {
    if (r.profile) {
      ++r.requested_clears;
      if (target->pending_clear) ++r.replaced_clears;
    }
    std::copy_n(color, 4, target->pending_color.begin());
    target->pending_clear = true;
    target->stored_zero = zero;
    return;
  }
  GLint previous;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
  glBindFramebuffer(GL_FRAMEBUFFER,
                    target ? target->framebuffer : 0);
  GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glClearColor(color[0], color[1], color[2], color[3]);
  glClear(GL_COLOR_BUFFER_BIT);
  if (target) {
    target->stored_zero = zero;
    target->pending_clear = false;
  }
  if (scissor)
    glEnable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, previous);
  if (r.pipeline)
    apply_blend(r.blends[r.pipeline->blend]);
}
void draw(Renderer &r, GLuint buffer, unsigned first, unsigned count) {
  if (!r.pipeline)
    throw std::runtime_error("Draw without a pipeline");
  if (auto *selected = select_pipeline(r, r.canonical_pipeline);
      selected != r.pipeline) {
    r.pipeline = selected;
    glUseProgram(r.pipeline->program);
  }
  if (r.handheld_room &&
      (r.pipeline->asset == 576 || r.pipeline->asset == 548) &&
      buffer == r.fullscreen && first == 0 && count == 6 && !r.primitive &&
      r.target && r.target->format == 0 && r.bound_textures[0] &&
      r.bound_textures[0]->format == 0 && r.bound_textures[0]->stored_zero &&
      (r.blends[r.pipeline->blend].arguments ==
           std::array<std::uint32_t, 8>{1, 6, 1, 0, 4, 7, 1, 15} ||
       (r.pipeline->asset == 548 && r.blends[r.pipeline->blend].arguments ==
           std::array<std::uint32_t, 8>{1, 6, 1, 0, 0, 1, 1, 15}))) {
    // Transparent inputs leave these normalized alpha/additive targets unchanged.
    return;
  }
  unsigned shader_index = r.pipeline->asset - 543;
  if (r.profile && !r.described_draws[shader_index]) {
    r.described_draws[shader_index] = true;
    std::fprintf(stderr,
                 "AW_DRAW shader=%u viewport=%.0fx%.0f target=%ux%u format=%u vertices=%u\n",
                 r.pipeline->asset, r.viewport[2], r.viewport[3],
                 r.target ? unsigned(aw::le(r.target->descriptor, 0, 2)) : 0,
                 r.target ? unsigned(aw::le(r.target->descriptor, 2, 2)) : 0,
                 r.target ? r.target->format : 0, count);
    if (r.pipeline->asset == 544 && r.bound_uniforms[0] &&
        r.bound_uniforms[0]->bytes.size() >= 1408) {
      int lights;
      std::memcpy(&lights, r.bound_uniforms[0]->bytes.data() + 1404, 4);
      std::fprintf(stderr, "AW_DRAW shader=544 lights=%d\n", lights);
    }
  }
  for (const auto &binding : r.pipeline->uniforms)
    if (!r.bound_uniforms[binding.game])
      throw std::runtime_error("Draw missing constant buffer b" +
                               std::to_string(binding.game));
  for (const auto &binding : r.pipeline->samplers)
    if (!r.bound_textures[binding.texture])
      throw std::runtime_error("Draw missing texture t" +
                               std::to_string(binding.texture));
  if (r.zero_fields && !aw::graphics_quality_is_maximum() && r.target && r.target->stored_zero &&
      buffer == r.fullscreen && count == 6 && first == 0 &&
      !r.blends[r.pipeline->blend].arguments[0] &&
      r.blends[r.pipeline->blend].arguments[7] == 15) {
    auto *globals = r.bound_uniforms[0];
    auto *vertex_size = r.bound_uniforms[2];
    auto *uv_size = r.bound_uniforms[3];
    bool valid = globals && globals->bytes.size() >= 86 * 16 &&
                 vertex_size && vertex_size->bytes.size() >= 8 && uv_size &&
                 uv_size->bytes.size() >= 8;
    for (unsigned i = 0; valid && i < 2; ++i) {
      float field, vertex;
      std::memcpy(&field, globals->bytes.data() + 85 * 16 + i * 4, 4);
      std::memcpy(&vertex, vertex_size->bytes.data() + i * 4, 4);
      unsigned uv = aw::le(uv_size->bytes, i * 4, 4);
      valid = std::isfinite(field) && field > 0 && field <= 8192 &&
              std::isfinite(vertex) && vertex > 0 && vertex <= 8192 &&
              uv > 0 && uv <= 8192;
    }
    auto zero = [&](unsigned slot, bool rgba = false) {
      auto *t = r.bound_textures[slot];
      return t && t->stored_zero && (!rgba || t->format == 0 || t->format == 4);
    };
    bool result_zero = false;
    if (valid) {
      switch (r.pipeline->asset) {
      case 557: result_zero = zero(0) && zero(1, true); break;
      case 558: result_zero = zero(0, true); break;
      case 559:
        result_zero = r.target->format >= 1 && r.target->format <= 3 && zero(0);
        break;
      case 560:
        result_zero = zero(0, r.target->format == 0 || r.target->format == 4);
        break;
      case 563:
        result_zero = r.target->format >= 1 && r.target->format <= 3 &&
                      zero(1) && zero(2);
        break;
      case 565: result_zero = zero(0, true) && zero(1); break;
      }
    }
    if (result_zero) {
      if (r.profile) ++r.zero_skipped[r.pipeline->asset - 543];
      return;
    }
  }
  {
    if (r.defer_targets)
      glBindFramebuffer(GL_FRAMEBUFFER, r.target ? r.target->framebuffer : 0);
    for (const auto &binding : r.pipeline->samplers)
      materialize_clear(r, r.bound_textures[binding.texture]);
    materialize_clear(r, r.target);
  }
  Pipeline *bound_pipeline = r.pipeline;
  if (r.pipeline->finite_field && r.target && r.target->format == 0 && buffer == r.fullscreen && first == 0 && count == 6 && !r.primitive) {
    const auto *frame = r.bound_uniforms[0], *target = r.bound_uniforms[2], *atlas = r.bound_uniforms[3];
    if (frame && target && atlas && aw::finite_field_domain(
            std::as_bytes(std::span(frame->bytes)), std::as_bytes(std::span(target->bytes))) &&
        aw::finite_field_quad(std::as_bytes(std::span(target->bytes)),
            std::as_bytes(std::span(atlas->bytes)),
            {reinterpret_cast<const std::byte *>(0x14209b600ull), 192})) {
      if (r.intro_scene && !r.pipeline->intro_field)
        r.pipeline->intro_field = build_pipeline(r, r.pipeline->asset, r.pipeline->blend,
            r.pipeline->format, r.pipeline->primitive, true, FieldMode::intro);
      r.pipeline = r.intro_scene ? r.pipeline->intro_field.get() : r.pipeline->finite_field.get();
      glUseProgram(r.pipeline->program);
    }
  }
  apply_bindings(r);
  glBindVertexArray(r.vao);
  if (r.vertex_layout_buffer != buffer) {
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 32, nullptr);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32,
                          reinterpret_cast<void *>(16));
    r.vertex_layout_buffer = buffer;
  }
  glDrawArrays(r.primitive ? GL_LINES : GL_TRIANGLES, first, count);
  if (r.target)
    r.target->stored_zero = false;
  if (r.pipeline != bound_pipeline) {
    r.pipeline = bound_pipeline;
    glUseProgram(r.pipeline->program);
    if (!r.defer_bindings) apply_bindings(r);
  }
}
void capture_presented_frame(Renderer &r) {
  ++r.presented_frames;
  if (r.screenshot.empty() || r.presented_frames != r.screenshot_frame)
    return;
  int width, height;
  SDL_GL_GetDrawableSize(r.window, &width, &height);
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
    throw std::runtime_error("Invalid screenshot dimensions");
  materialize_all_clears(r);
  GLint previous_framebuffer, alignment;
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_framebuffer);
  glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  aw::Bytes pixels(size_t(width) * height * 4);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  GLenum error = glGetError();
  glPixelStorei(GL_PACK_ALIGNMENT, alignment);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, previous_framebuffer);
  if (error != GL_NO_ERROR)
    throw std::runtime_error("Backbuffer screenshot read failed, GLES error " +
                             std::to_string(error));
  std::ofstream output(r.screenshot, std::ios::binary);
  output.exceptions(std::ios::badbit | std::ios::failbit);
  output << "P6\n" << width << ' ' << height << "\n255\n";
  for (int y = height - 1; y >= 0; --y)
    for (int x = 0; x < width; ++x)
      output.write(reinterpret_cast<const char *>(pixels.data() +
                                                  (size_t(y) * width + x) * 4),
                   3);
  output.close();
  std::fprintf(stderr, "Captured native game frame %llu: %s (%dx%d)\n",
               static_cast<unsigned long long>(r.presented_frames),
               r.screenshot.c_str(), width, height);
}
void dimensions(Texture &t, unsigned w, unsigned h) {
  if (!w || !h || w > 8192 || h > 8192)
    throw std::runtime_error("Unsupported texture dimensions");
  uint16_t width = w, height = h;
  std::memcpy(t.descriptor.data(), &width, 2);
  std::memcpy(t.descriptor.data() + 2, &height, 2);
}
void allocate_texture(Texture &t, unsigned w, unsigned h, unsigned format,
                      const void *pixels) {
  static const std::array<GLint, 5> internal{GL_RGBA8, GL_R16F, GL_RG16F,
                                             GL_R32F, GL_RGBA16F};
  static const std::array<GLenum, 5> channels{GL_RGBA, GL_RED, GL_RG, GL_RED,
                                              GL_RGBA};
  if (format >= internal.size())
    throw std::runtime_error("Unsupported texture format");
  dimensions(t, w, h);
  t.physical_width = w;
  t.physical_height = h;
  if (t.handheld_light_target && renderer && renderer->handheld_room && format == 0) {
    t.physical_width = w / 4;
    t.physical_height = h / 4;
  }
  t.format = format;
  t.stored_zero = false;
  glGenTextures(1, &t.texture);
  // Resource operations bind on the current unit outside apply_bindings().
  if (renderer) renderer->texture_binding_valid.fill(false);
  glBindTexture(GL_TEXTURE_2D, t.texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, internal[format], t.physical_width, t.physical_height, 0, channels[format],
               format ? GL_FLOAT : GL_UNSIGNED_BYTE, pixels);
}
} // namespace
extern "C" int aw_renderer_init(const char *cache) {
  try {
    if (renderer)
      throw std::runtime_error("Renderer already initialized");
    renderer = std::make_unique<Renderer>();
    auto &r = *renderer;
    r.cache = cache;
    if (aw::handheld_profile() == aw::HandheldProfile::handheld) {
      std::fprintf(stderr, "Handheld profile: handheld-profile-v1 handheld-global-v1 (game-wide)\n");
    }
    if (const char *filename = std::getenv("AW_SCREENSHOT")) {
      r.screenshot = filename;
      if (const char *frame = std::getenv("AW_SCREENSHOT_FRAME")) {
        std::string number = frame;
        size_t end = 0;
        r.screenshot_frame = std::stoull(number, &end);
        if (end != number.size() || !r.screenshot_frame ||
            r.screenshot_frame > 1000000)
          throw std::runtime_error("Invalid AW_SCREENSHOT_FRAME");
      }
    }
    r.owner = std::this_thread::get_id();
    const auto index = r.cache / "shader-digests.txt";
    if (std::filesystem::exists(index)) {
      std::ifstream digests(index);
      for (auto& digest : r.shader_digests)
        if (!(digests >> digest) || digest.size() != 64)
          throw std::runtime_error("Invalid shader digest index");
    } else {
      for (size_t i = 0; i < r.shader_digests.size(); ++i)
        r.shader_digests[i] = aw::sha256(aw::read(r.cache / (std::to_string(i + 543) + ".bin")));
    }
    if (SDL_InitSubSystem(SDL_INIT_VIDEO))
      throw std::runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    r.window =
        SDL_CreateWindow("Animal Well native boot", SDL_WINDOWPOS_UNDEFINED,
                         SDL_WINDOWPOS_UNDEFINED, 640, 480,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!r.window)
      throw std::runtime_error(SDL_GetError());
    r.context = SDL_GL_CreateContext(r.window);
    if (!r.context)
      throw std::runtime_error(SDL_GetError());
    r.program_cache.init(r.cache, aw::handheld_profile() == aw::HandheldProfile::handheld);
    if (!r.direct_map)
      r.vertices.bytes.resize(shared_vertex_buffer_bytes);
    glGenBuffers(1, &r.vertices.gpu);
    glBindBuffer(GL_ARRAY_BUFFER, r.vertices.gpu);
    glBufferData(GL_ARRAY_BUFFER, shared_vertex_buffer_bytes, nullptr,
                 GL_DYNAMIC_DRAW);
    glGenVertexArrays(1, &r.vao);
    glBindVertexArray(r.vao);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glGenSamplers(2, r.samplers.data());
    for (unsigned i = 0; i < 2; ++i) {
      glSamplerParameteri(r.samplers[i], GL_TEXTURE_MIN_FILTER,
                          i ? GL_LINEAR : GL_NEAREST);
      glSamplerParameteri(r.samplers[i], GL_TEXTURE_MAG_FILTER,
                          i ? GL_LINEAR : GL_NEAREST);
      glSamplerParameteri(r.samplers[i], GL_TEXTURE_WRAP_S,
                          i ? GL_REPEAT : GL_CLAMP_TO_EDGE);
      glSamplerParameteri(r.samplers[i], GL_TEXTURE_WRAP_T,
                          i ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    }
    int width, height;
    SDL_GL_GetDrawableSize(r.window, &width, &height);
    r.viewport = {0, 0, float(width), float(height)};
    int swap_interval = 1;
    if (const char *value = std::getenv("AW_SWAP_INTERVAL")) {
      if (!std::strcmp(value, "0"))
        swap_interval = 0;
      else if (std::strcmp(value, "1"))
        throw std::runtime_error("AW_SWAP_INTERVAL must be 0 or 1");
    }
    SDL_GL_SetSwapInterval(swap_interval);
    if (aw::handheld_profile() == aw::HandheldProfile::handheld &&
        std::getenv("AW_COMPACT_SHADER_DIR"))
      std::fprintf(stderr, "Handheld materials: handheld-compact-v1 (handheld-materials-v2)\n");
    std::fprintf(stderr, "Native video: %s swap_interval=%d\n",
                 SDL_GetCurrentVideoDriver(), SDL_GL_GetSwapInterval());
    std::fprintf(stderr, "Native game renderer: %s\n",
                 glGetString(GL_RENDERER));
    return 1;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Renderer initialization failed: %s\n", e.what());
    aw_renderer_shutdown();
    return 0;
  }
}
extern "C" void aw_renderer_set_draw_frame(int enabled) {
  renderer->draw_frame = enabled != 0;
}
extern "C" int aw_renderer_draw_frame(void) {
  return renderer->draw_frame;
}
extern "C" void aw_renderer_dimensions(unsigned *width, unsigned *height) {
  if (!renderer || !width || !height) {
    std::fprintf(stderr,
                 "Renderer dimensions requested before initialization\n");
    std::exit(3);
  }
  int w, h;
  SDL_GL_GetDrawableSize(renderer->window, &w, &h);
  if (w <= 0 || h <= 0) {
    std::fprintf(stderr, "SDL returned an empty drawable\n");
    std::exit(3);
  }
  *width = unsigned(w);
  *height = unsigned(h);
}
extern "C" void aw_renderer_intro_scene(int active) {
  if (!renderer || std::this_thread::get_id() != renderer->owner)
    std::abort();
  renderer->intro_scene = active != 0 && aw::readable_profile_active();
}
extern "C" void aw_renderer_handheld_room(int active) {
  if (!renderer || std::this_thread::get_id() != renderer->owner)
    std::abort();
  auto& r = *renderer;
  const bool reduced = active != 0 &&
      aw::readable_profile_active();
  if (r.handheld_room == reduced) return;
  std::lock_guard lock(r.mutex);
  r.texture_binding_valid.fill(false);
  GLint binding;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
  for (auto& t : r.textures) {
    if (!t->handheld_light_target) continue;
    const unsigned divisor = reduced ? 4 : 1;
    const unsigned width = unsigned(aw::le(t->descriptor, 0, 2)) / divisor;
    const unsigned height = unsigned(aw::le(t->descriptor, 2, 2)) / divisor;
    glBindTexture(GL_TEXTURE_2D, t->texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    t->physical_width = width;
    t->physical_height = height;
    t->stored_zero = false;
    t->pending_clear = false;
    std::array<float, 4> color;
    std::memcpy(color.data(), t->descriptor.data() + 40, sizeof color);
    clear_target(r, t.get(), color.data());
  }
  glBindTexture(GL_TEXTURE_2D, binding);
  r.handheld_room = reduced;
  if (r.canonical_pipeline) {
    r.pipeline = select_pipeline(r,r.canonical_pipeline);
    glUseProgram(r.pipeline->program);
    apply_blend(r.blends[r.pipeline->blend]);
    if (!r.defer_bindings) apply_bindings(r);
  }
}
extern "C" void aw_renderer_compact_active(int active) {
  if (!renderer || std::this_thread::get_id() != renderer->owner) std::abort();
  auto& r = *renderer;
  const bool selected = active != 0;
  if (selected == r.compact_active) return;
  r.compact_active = selected;
  if (r.canonical_pipeline) {
    r.pipeline = select_pipeline(r,r.canonical_pipeline);
    glUseProgram(r.pipeline->program);
    apply_blend(r.blends[r.pipeline->blend]);
    if (!r.defer_bindings) apply_bindings(r);
  }
}
extern "C" void aw_renderer_shutdown() {
  if (!renderer)
    return;
  auto &r = *renderer;
  if (r.context) {
    if (r.profile) r.program_cache.report();
    for (const auto &p : r.pipelines)
      delete_pipeline(*p);
    for (auto &t : r.textures) {
      glDeleteTextures(1, &t->texture);
      if (t->framebuffer)
        glDeleteFramebuffers(1, &t->framebuffer);
    }
    for (auto &b : r.buffers)
      glDeleteBuffers(1, &b->gpu);
    if (r.ring_initialized) {
      for (GLsync fence : r.ring_fences) if (fence) glDeleteSync(fence);
      glDeleteBuffers(3, r.ring_buffers.data());
    } else glDeleteBuffers(1, &r.vertices.gpu);
    if (r.fullscreen)
      glDeleteBuffers(1, &r.fullscreen);
    glDeleteVertexArrays(1, &r.vao);
    glDeleteSamplers(2, r.samplers.data());
    SDL_GL_DeleteContext(r.context);
  }
  if (r.window)
    SDL_DestroyWindow(r.window);
  renderer.reset();
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
extern "C" int aw_render_call(CPU *c, size_t offset) {
  if (!renderer)
    return 0;
  try {
    auto &r = *renderer;
    std::lock_guard lock(r.mutex);
    struct CallbackProfile {
      Renderer &renderer;
      size_t offset;
      std::chrono::steady_clock::time_point start;
      CallbackProfile(Renderer &owner, size_t value)
          : renderer(owner), offset(value) {
        if (renderer.profile)
          start = std::chrono::steady_clock::now();
      }
      ~CallbackProfile() {
        if (!renderer.profile)
          return;
        auto &seconds = renderer.callback_seconds;
        if (offset < seconds.size())
          seconds[offset] += std::chrono::duration<double>(
              std::chrono::steady_clock::now() - start).count();
        if (offset == 0x238 && ++renderer.profile_frames % 60 == 0) {
          for (size_t i = 0; i < seconds.size(); ++i)
            if (seconds[i] > 0.06)
              std::fprintf(stderr,
                  "AW_RENDER_PROFILE frames=%u callback=+%#zx ms_per_frame=%.3f\n",
                  renderer.profile_frames, i,
                  seconds[i] * 1000 / renderer.profile_frames);
        }
      }
    } callback_profile(r, offset);
    if (offset != 0x158 && offset != 0x168 && offset != 0x160 &&
        offset != 0x170 && offset != 0x240 && offset != 0x248 &&
        offset != 0x250 && std::this_thread::get_id() != r.owner)
      throw std::runtime_error("GPU callback invoked outside renderer thread");
    switch (offset) {
    case 0x160:
    case 0x170:
    case 0x240:
    case 0x248:
    case 0x250:
      break;
    case 0x158: {
      Blend blend{{uint8_t(c->rcx), uint32_t(c->rdx), uint32_t(c->r8),
                   uint32_t(c->r9), rd32(c->rsp + 40), rd32(c->rsp + 48),
                   rd32(c->rsp + 56), rd8(c->rsp + 64)}};
      c->rax = r.blends.size();
      r.blends.push_back(blend);
      break;
    }
    case 0x168:
      c->rax = r.shaders.size();
      r.shaders.push_back({shader_asset(r, c->rcx, uint32_t(c->rdx))});
      break;
    case 0x190:
      if (uint32_t(c->rcx) >= r.shaders.size())
        throw std::runtime_error("Invalid replacement shader index");
      r.shaders[uint32_t(c->rcx)].asset =
          shader_asset(r, c->rdx, uint32_t(c->r8));
      break;
    case 0x180: {
      auto p = create_pipeline(r, c->rcx, c->rdx, c->r8, c->r9);
      c->rax = reinterpret_cast<uintptr_t>(p.get());
      r.pipelines.push_back(std::move(p));
      break;
    }
    case 0x198: {
      if (!c->rcx)
        throw std::runtime_error("Missing replacement pipeline handle");
      auto &old = handle(r.pipelines, rd64(c->rcx));
      auto replacement = create_pipeline(r, c->rdx, c->r8, c->r9,
                                         rd32(c->rsp + 40));
      // Retain the opaque handle so a currently bound pipeline cannot dangle.
      const bool was_bound = r.canonical_pipeline == &old;
      Pipeline previous = std::move(old);
      old = std::move(*replacement);
      delete_pipeline(previous);
      if (was_bound) {
        r.canonical_pipeline = &old;
        r.pipeline = select_pipeline(r,&old);
        glUseProgram(r.pipeline->program);
        apply_blend(r.blends[old.blend]);
        if (!r.defer_bindings) apply_bindings(r);
      }
      wr64(c->rcx, reinterpret_cast<uintptr_t>(&old));
      c->rax = reinterpret_cast<uintptr_t>(&old);
      break;
    }
    case 0x178:
      if (c->rcx > 1)
        throw std::runtime_error("Unsupported primitive topology");
      r.primitive = c->rcx;
      break;
    case 0x188:
      r.canonical_pipeline = &handle(r.pipelines, c->rcx);
      r.pipeline = select_pipeline(r,r.canonical_pipeline);
      glUseProgram(r.pipeline->program);
      apply_blend(r.blends[r.pipeline->blend]);
      if (!r.defer_bindings) apply_bindings(r);
      break;
    case 0x1c0:
    case 0x1c8:
      if (c->rcx >= r.bound_textures.size())
        throw std::runtime_error("Unsupported texture slot");
      r.bound_textures[c->rcx] = &handle(r.textures, c->rdx);
      if (!r.defer_bindings) apply_bindings(r);
      break;
    case 0x200:
      if (c->rcx >= r.bound_uniforms.size())
        throw std::runtime_error("Unsupported constant-buffer slot");
      r.bound_uniforms[c->rcx] = &handle(r.buffers, c->rdx);
      if (!r.defer_bindings) apply_bindings(r);
      break;
    case 0x1a0: {
      auto &t = handle(r.textures, c->rcx);
      if (!t.framebuffer)
        throw std::runtime_error("Texture is not a render target");
      std::array<float, 4> color;
      std::memcpy(color.data(), t.descriptor.data() + 40, 16);
      clear_target(r, &t, color.data());
      break;
    }
    case 0x1a8: {
      const float color[4] = {0, 0, 0, 0};
      clear_target(r, nullptr, color);
      break;
    }
    case 0x1b0:
      r.target = &handle(r.textures, c->rcx);
      if (!r.target->framebuffer)
        throw std::runtime_error("Texture is not a render target");
      if (r.defer_targets) break;
      glBindFramebuffer(GL_FRAMEBUFFER, r.target->framebuffer);
      apply_coordinates(r);
      break;
    case 0x1b8:
      r.target = nullptr;
      if (r.defer_targets) break;
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      apply_coordinates(r);
      break;
    case 0x218: {
      if (r.mapped)
        throw std::runtime_error("Shared vertex buffer already mapped");
      const auto map_begin = r.profile ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};
      rotate_vbo(r);
      r.mapped = true;
      if (r.direct_map) {
        glBindBuffer(GL_ARRAY_BUFFER, r.vertices.gpu);
        GLbitfield flags = GL_MAP_WRITE_BIT | (r.ring_vbo
              ? GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_FLUSH_EXPLICIT_BIT
              : GL_MAP_INVALIDATE_BUFFER_BIT);
        void *mapped = glMapBufferRange(GL_ARRAY_BUFFER, 0, shared_vertex_buffer_bytes, flags);
        if (!mapped) throw std::runtime_error("Direct VBO mapping failed");
        c->rax = reinterpret_cast<uintptr_t>(mapped);
      } else c->rax = reinterpret_cast<uintptr_t>(r.vertices.bytes.data());
      if (r.profile)
        r.map_wall_ms += std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - map_begin).count();
      break;
    }
    case 0x220: {
      if (!r.mapped)
        throw std::runtime_error("Shared vertex buffer is not mapped");
      r.mapped = false;
      // The pinned renderer calls this immediately after its vertex flatten
      // helper returns the populated vertex count in RAX.
      bool known_flatten_return = rd64(c->rsp) == 0x140104875ull;
      if (known_flatten_return && c->rax > shared_vertex_buffer_bytes / 32)
        throw std::runtime_error("Invalid populated vertex count at unmap");
      r.uploaded_vertex_bytes = known_flatten_return ? size_t(c->rax) * 32
                                                   : shared_vertex_buffer_bytes;
      if (r.profile) {
        const uint64_t vertices = r.uploaded_vertex_bytes / 32;
        ++r.upload_calls_window;
        r.vertex_count_window += vertices;
        r.max_vertex_count_window = std::max(r.max_vertex_count_window, vertices);
        r.upload_full_bytes_window += shared_vertex_buffer_bytes;
      }
      const auto upload_begin = r.profile ? std::chrono::steady_clock::now()
                                          : std::chrono::steady_clock::time_point{};
      if (r.direct_map) {
        glBindBuffer(GL_ARRAY_BUFFER, r.vertices.gpu);
        if (r.ring_vbo && r.uploaded_vertex_bytes)
          glFlushMappedBufferRange(GL_ARRAY_BUFFER, 0, r.uploaded_vertex_bytes);
        if (!glUnmapBuffer(GL_ARRAY_BUFFER))
          throw std::runtime_error("Direct VBO contents invalid after unmap");
      } else {
        size_t bytes = r.prefix_upload ? r.uploaded_vertex_bytes : shared_vertex_buffer_bytes;
        glBindBuffer(GL_ARRAY_BUFFER, r.vertices.gpu);
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, r.vertices.bytes.data());
        if (r.profile) r.upload_bytes_window += bytes;
      }
      if (r.profile)
        r.upload_wall_ms += std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - upload_begin).count();
      break;
    }
    case 0x208: {
      size_t first = uint32_t(c->rcx), count = uint32_t(c->rdx);
      if (first > shared_vertex_buffer_bytes / 32 ||
          count > shared_vertex_buffer_bytes / 32 - first)
        throw std::runtime_error("Vertex draw outside shared buffer");
      if (r.direct_map && r.mapped)
        throw std::runtime_error("Draw while direct VBO remains mapped");
      if ((r.prefix_upload || r.direct_map) && !r.mapped &&
          (first + count) * 32 > r.uploaded_vertex_bytes)
        throw std::runtime_error("Draw exceeds populated vertex prefix");
      if (r.mapped) {
        glBindBuffer(GL_ARRAY_BUFFER, r.vertices.gpu);
        glBufferSubData(GL_ARRAY_BUFFER, first * 32, count * 32,
                        r.vertices.bytes.data() + first * 32);
      }
      draw(r, r.vertices.gpu, first, count);
      break;
    }
    case 0x210:
      if (!r.fullscreen) {
        glGenBuffers(1, &r.fullscreen);
        glBindBuffer(GL_ARRAY_BUFFER, r.fullscreen);
        glBufferData(GL_ARRAY_BUFFER, 192,
                     reinterpret_cast<const void *>(0x14209b600ull),
                     GL_STATIC_DRAW);
      }
      draw(r, r.fullscreen, 0, 6);
      break;
    case 0x228: {
      float x = c->xmm[0].f[0], y = c->xmm[1].f[0], w = c->xmm[2].f[0],
            h = c->xmm[3].f[0];
      if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
          !std::isfinite(h) || w < 0 || h < 0 || w > 8192 || h > 8192)
        throw std::runtime_error("Invalid game viewport");
      r.viewport = {x, y, w, h};
      apply_coordinates(r);
      break;
    }
    case 0x230: {
      if (!c->rdx || !c->r8)
        throw std::runtime_error("Missing resize dimensions");
      unsigned width = rd32(c->rdx), height = rd32(c->r8);
      if (!width || !height || width > 8192 || height > 8192)
        throw std::runtime_error("Invalid window resize dimensions");
      r.pending_width = width;
      r.pending_height = height;
      break;
    }
    case 0x258: {
      if (!c->rcx)
        throw std::runtime_error("Missing adapter-information destination");
      auto *output = reinterpret_cast<uint8_t *>(c->rcx);
      std::memset(output, 0, 0x110);
      const char *name = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
      if (!name)
        throw std::runtime_error("Native renderer description unavailable");
      char *utf16 = SDL_iconv_string("UTF-16LE", "UTF-8", name,
                                     std::strlen(name) + 1);
      if (!utf16)
        throw std::runtime_error("Renderer description conversion failed");
      size_t bytes = 0;
      while (bytes < 254 && (utf16[bytes] || utf16[bytes + 1]))
        bytes += 2;
      if (bytes >= 2) {
        uint16_t last = uint8_t(utf16[bytes - 2]) |
                        (uint16_t(uint8_t(utf16[bytes - 1])) << 8);
        if (last >= 0xd800 && last <= 0xdbff)
          bytes -= 2;
      }
      std::memcpy(output, utf16, bytes);
      SDL_free(utf16);
      // GLES exposes no portable dedicated-memory capacities; zero is valid
      // for shared-memory GPUs and does not invent Windows adapter data.
      c->rax = 0;
      break;
    }
    case 0x238:
      if (r.profile && r.defer_clear && (r.presented_frames+1)%60==0) {
        std::fprintf(stderr,"AW_DEFER_CLEAR frame=%llu requested=%llu materialized=%llu coalesced=%llu bind_changes=%llu\n",
          (unsigned long long)(r.presented_frames+1),(unsigned long long)r.requested_clears,
          (unsigned long long)r.materialized_clears,(unsigned long long)r.replaced_clears,
          (unsigned long long)r.clear_bind_changes);
        r.requested_clears=r.materialized_clears=r.replaced_clears=r.clear_bind_changes=0;
      }
      if (r.profile && (r.ring_vbo || r.direct_map || r.prefix_upload) &&
          (r.presented_frames + 1) % 60 == 0) {
        std::fprintf(stderr,"AW_RING frame=%llu ring=%d direct=%d checks=%llu busy=%llu wait_ms=%.6f map_ms=%.6f upload_ms=%.6f\n",
          (unsigned long long)(r.presented_frames+1),r.ring_vbo,r.direct_map,
          (unsigned long long)r.ring_checks,(unsigned long long)r.ring_busy,
          r.ring_wait_ms/60,r.map_wall_ms/60,r.upload_wall_ms/60);
        r.ring_checks=r.ring_busy=0; r.ring_wait_ms=r.map_wall_ms=r.upload_wall_ms=0;
        std::fprintf(stderr,"AW_UPLOAD frame=%llu prefix=%d calls=%llu uploaded_bytes_per_frame=%.0f full_bytes_per_frame=%.0f vertices_per_frame=%.1f max_vertices=%llu\n",
          (unsigned long long)(r.presented_frames+1),r.prefix_upload,
          (unsigned long long)r.upload_calls_window,
          r.upload_bytes_window/60.0,r.upload_full_bytes_window/60.0,
          r.vertex_count_window/60.0,(unsigned long long)r.max_vertex_count_window);
        r.upload_bytes_window=r.upload_full_bytes_window=r.upload_calls_window=0;
        r.vertex_count_window=r.max_vertex_count_window=0;
      }
      if (r.profile && r.zero_fields && (r.presented_frames + 1) % 60 == 0)
        for (unsigned i = 0; i < r.zero_skipped.size(); ++i)
          if (r.zero_skipped[i])
            std::fprintf(stderr, "AW_ZERO_FIELDS shader=%u skipped=%u\n",
                         i + 543, r.zero_skipped[i]);
      capture_presented_frame(r);
      SDL_GL_SwapWindow(r.window);
      if (r.pending_width) {
        unsigned requested_width = r.pending_width, requested_height = r.pending_height;
        SDL_SetWindowSize(r.window, requested_width, requested_height);
        r.pending_width = r.pending_height = 0;
        int width, height;
        SDL_GL_GetDrawableSize(r.window, &width, &height);
        if (width <= 0 || height <= 0)
          throw std::runtime_error("Window resize produced an invalid drawable");
        if (unsigned(width) != requested_width || unsigned(height) != requested_height)
          std::fprintf(stderr, "Native fullscreen resize: requested %ux%u, actual drawable %dx%d\n",
                       requested_width, requested_height, width, height);
      }
      break;
    case 0x1d0: {
      auto t = std::make_unique<Texture>();
      if (aw::handheld_profile() == aw::HandheldProfile::handheld && c->rcx) {
        const char* name = reinterpret_cast<const char*>(c->rcx);
        t->handheld_light_target = !std::strcmp(name, "Seperated Lights") ||
            !std::strcmp(name, "Shadow Mask") ||
            !std::strcmp(name, "Foreground Lights");
      }
      allocate_texture(*t, unsigned(c->r8), unsigned(c->r9), unsigned(c->rdx),
                       nullptr);
      if (t->format != 0) t->handheld_light_target = false;
      GLint previous_framebuffer;
      glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
      glGenFramebuffers(1, &t->framebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, t->framebuffer);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, t->texture, 0);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error(
            "Render target format unsupported by GLES driver");
      auto *color = reinterpret_cast<const float *>(rd64(c->rsp + 40));
      if (!color)
        throw std::runtime_error("Missing render target clear color");
      std::memcpy(t->descriptor.data() + 40, color, 16);
      glBindFramebuffer(GL_FRAMEBUFFER, previous_framebuffer);
      clear_target(r, t.get(), color);
      c->rax = reinterpret_cast<uintptr_t>(t.get());
      r.textures.push_back(std::move(t));
      break;
    }
    case 0x1d8: {
      auto t = std::make_unique<Texture>();
      allocate_texture(*t, unsigned(uint16_t(c->rdx)),
                       unsigned(uint16_t(c->r8)), 0,
                       reinterpret_cast<const void *>(c->rcx));
      c->rax = reinterpret_cast<uintptr_t>(t.get());
      r.textures.push_back(std::move(t));
      break;
    }
    case 0x1e0: {
      auto &t = handle(r.textures, c->rcx);
      materialize_clear(r, &t);
      t.stored_zero = false;
      if (t.framebuffer || t.format != 0)
        throw std::runtime_error(
            "RGBA upload into a render target is unsupported");
      unsigned width = uint32_t(c->r8), height = uint32_t(c->r9);
      const void *pixels = reinterpret_cast<const void *>(c->rdx);
      r.texture_binding_valid.fill(false);
      if (width == aw::le(t.descriptor, 0, 2) &&
          height == aw::le(t.descriptor, 2, 2)) {
        glBindTexture(GL_TEXTURE_2D, t.texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA,
                        GL_UNSIGNED_BYTE, pixels);
      } else {
        glDeleteTextures(1, &t.texture);
        allocate_texture(t, width, height, 0, pixels);
      }
      c->rax = reinterpret_cast<uintptr_t>(&t);
      break;
    }
    case 0x1f8: {
      if (!uint32_t(c->rcx) || uint32_t(c->rcx) > 64 * 1024 * 1024)
        throw std::runtime_error("Invalid upload buffer size");
      auto b = std::make_unique<Buffer>();
      b->bytes.resize(uint32_t(c->rcx));
      glGenBuffers(1, &b->gpu);
      glBindBuffer(GL_COPY_WRITE_BUFFER, b->gpu);
      glBufferData(GL_COPY_WRITE_BUFFER, b->bytes.size(), nullptr,
                   GL_DYNAMIC_DRAW);
      c->rax = reinterpret_cast<uintptr_t>(b.get());
      r.buffers.push_back(std::move(b));
      break;
    }
    case 0x1f0: {
      auto &b = handle(r.buffers, c->rcx);
      if (uint32_t(c->r8) > b.bytes.size())
        throw std::runtime_error("Upload buffer overflow");
      const auto size = std::size_t(uint32_t(c->r8));
      const auto* data = reinterpret_cast<const void*>(c->rdx);
      if (r.handheld_room && size <= b.initialized_prefix &&
          !std::memcmp(b.bytes.data(), data, size))
        break;
      std::memcpy(b.bytes.data(), data, size);
      glBindBuffer(GL_COPY_WRITE_BUFFER, b.gpu);
      glBufferSubData(GL_COPY_WRITE_BUFFER, 0, size, b.bytes.data());
      b.initialized_prefix = std::max(b.initialized_prefix, size);
      break;
    }
    default:
      return 0;
    }
    if ((!r.frame_error_checks || offset == 0x238) &&
        std::this_thread::get_id() == r.owner && glGetError() != GL_NO_ERROR)
      throw std::runtime_error("GLES resource operation failed");
    return 1;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Native renderer callback +%#zx failed: %s\n", offset,
                 e.what());
    std::exit(3);
  }
}
