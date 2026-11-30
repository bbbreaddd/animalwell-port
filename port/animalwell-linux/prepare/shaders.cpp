#include "assets.hpp"
#include "shader_cleanup.hpp"
#include <cctype>
#include <cstring>
#include <memory>
#include <spirv-tools/optimizer.hpp>
#include <spirv_cross_c.h>
#include <sstream>
#include <stdexcept>
#include <vkd3d_shader.h>
namespace aw {
namespace {
unsigned shader_register(const char *name, const char *prefix) {
  std::string text = name ? name : "";
  std::string start = prefix;
  if (!text.starts_with(start) || text.size() == start.size() ||
      !std::isdigit(static_cast<unsigned char>(text[start.size()])))
    throw std::runtime_error("Unrecognized shader register name: " + text);
  size_t end = start.size();
  while (end < text.size() &&
         std::isdigit(static_cast<unsigned char>(text[end])))
    ++end;
  if (end != text.size() && text.substr(end) != "_0")
    throw std::runtime_error("Nonzero shader register space unsupported: " +
                             text);
  return std::stoul(text.substr(start.size(), end - start.size()));
}
} // namespace

void translate_shaders(std::span<const Asset> assets,
                       const std::filesystem::path &output, bool write_spirv) {
  size_t total = 0;
  for (size_t id = 0; id < assets.size(); ++id) {
    const auto &a = assets[id];
    if (a.flags != 7)
      continue;
    const auto name = std::to_string(id);
    vkd3d_shader_compile_info info{};
    info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    info.source = {a.bytes.data(), a.bytes.size()};
    info.source_type = VKD3D_SHADER_SOURCE_DXBC_TPF;
    info.target_type = VKD3D_SHADER_TARGET_SPIRV_BINARY;
    info.log_level = VKD3D_SHADER_LOG_WARNING;
    info.source_name = name.c_str();
    vkd3d_shader_code spirv{};
    char *messages = nullptr;
    auto result = vkd3d_shader_compile(&info, &spirv, &messages);
    std::string log = messages ? messages : "";
    vkd3d_shader_free_messages(messages);
    if (result < 0)
      throw std::runtime_error("DXBC shader " + name + ": " + log);
    std::unique_ptr<vkd3d_shader_code, decltype(&vkd3d_shader_free_shader_code)>
        code(&spirv, vkd3d_shader_free_shader_code);
    spvc_context context = nullptr;
    if (spvc_context_create(&context) != SPVC_SUCCESS)
      throw std::runtime_error("SPIRV-Cross allocation failed");
    std::unique_ptr<spvc_context_s, decltype(&spvc_context_destroy)> owner(
        context, spvc_context_destroy);
    auto check = [&](spvc_result r) {
      if (r != SPVC_SUCCESS)
        throw std::runtime_error("SPIRV-Cross shader " + name + ": " +
                                 spvc_context_get_last_error_string(context));
    };
    spvc_parsed_ir ir;
    spvc_compiler compiler;
    spvc_compiler_options options;
    spvtools::Optimizer optimizer(SPV_ENV_VULKAN_1_0);
    optimizer.RegisterPerformancePasses();
    std::vector<uint32_t> optimized;
    if (!optimizer.Run(static_cast<const uint32_t *>(spirv.code),
                       spirv.size / 4, &optimized))
      throw std::runtime_error("SPIR-V optimization failed for shader " + name);
    check(spvc_context_parse_spirv(context, optimized.data(), optimized.size(),
                                   &ir));
    check(spvc_context_create_compiler(context, SPVC_BACKEND_GLSL, ir,
                                       SPVC_CAPTURE_MODE_TAKE_OWNERSHIP,
                                       &compiler));
    spvc_resources resources;
    check(spvc_compiler_create_shader_resources(compiler, &resources));
    const spvc_reflected_resource *blocks;
    size_t block_count;
    check(spvc_resources_get_resource_list_for_type(
        resources, SPVC_RESOURCE_TYPE_UNIFORM_BUFFER, &blocks, &block_count));
    std::ostringstream bindings;
    bindings << "aw-bindings-v1\n";
    const bool is_vertex = id == 628;
    for (size_t i = 0; i < block_count; ++i) {
      unsigned reg =
          shader_register(spvc_compiler_get_name(compiler, blocks[i].id), "cb");
      size_t size = 0;
      check(spvc_compiler_get_declared_struct_size(
          compiler,
          spvc_compiler_get_type_handle(compiler, blocks[i].base_type_id),
          &size));
      unsigned binding = unsigned(i) + (is_vertex ? 8 : 0);
      if (reg > 3)
        throw std::runtime_error("Unsupported constant buffer register");
      bindings << "ubo " << reg << ' ' << binding << ' ' << size << '\n';
      auto unique =
          std::string(is_vertex ? "aw_vs_" : "aw_ps_") + std::to_string(i);
      spvc_compiler_set_name(compiler, blocks[i].base_type_id, unique.c_str());
      spvc_compiler_set_decoration(compiler, blocks[i].id, SpvDecorationBinding,
                                   unsigned(i) + (is_vertex ? 8 : 0));
    }
    const spvc_reflected_resource *varyings;
    size_t varying_count;
    check(spvc_resources_get_resource_list_for_type(
        resources,
        is_vertex ? SPVC_RESOURCE_TYPE_STAGE_OUTPUT
                  : SPVC_RESOURCE_TYPE_STAGE_INPUT,
        &varyings, &varying_count));
    for (size_t i = 0; i < varying_count; ++i) {
      auto location = spvc_compiler_get_decoration(compiler, varyings[i].id,
                                                   SpvDecorationLocation);
      auto name = "aw_varying_" + std::to_string(location);
      spvc_compiler_set_name(compiler, varyings[i].id, name.c_str());
    }
    check(spvc_compiler_create_compiler_options(compiler, &options));
    check(spvc_compiler_options_set_uint(
        options, SPVC_COMPILER_OPTION_GLSL_VERSION, 310));
    check(spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_GLSL_ES,
                                         SPVC_TRUE));
    check(spvc_compiler_options_set_bool(
        options, SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP,
        SPVC_TRUE));
    check(spvc_compiler_install_compiler_options(compiler, options));
    // GLES has no upper-left fragment-coordinate mode; adapt the shader
    // boundary.
    if (is_vertex) {
      check(spvc_compiler_add_header_line(compiler,
                                          "uniform highp float aw_clip_y;"));
      check(spvc_compiler_add_header_line(compiler, "void aw_vertex_main();"));
      check(spvc_compiler_add_header_line(
          compiler,
          "void main() { aw_vertex_main(); gl_Position.y *= aw_clip_y; }"));
      check(spvc_compiler_add_header_line(compiler,
                                          "#define main aw_vertex_main"));
    } else {
      check(spvc_compiler_add_header_line(compiler,
                                          "uniform highp vec2 aw_fragment_y;"));
      check(spvc_compiler_add_header_line(
          compiler, "highp vec4 aw_native_fragcoord() { return "
                    "vec4(gl_FragCoord.x, aw_fragment_y.x + aw_fragment_y.y * "
                    "gl_FragCoord.y, gl_FragCoord.zw); }"));
      check(spvc_compiler_add_header_line(
          compiler, "#define gl_FragCoord aw_native_fragcoord()"));
    }

    spvc_variable_id dummy;
    check(spvc_compiler_build_dummy_sampler_for_combined_images(compiler,
                                                                &dummy));
    check(spvc_compiler_build_combined_image_samplers(compiler));
    const spvc_combined_image_sampler *combined;
    size_t combined_count;
    check(spvc_compiler_get_combined_image_samplers(compiler, &combined,
                                                    &combined_count));
    for (size_t i = 0; i < combined_count; ++i) {
      unsigned texture = shader_register(
          spvc_compiler_get_name(compiler, combined[i].image_id), "t");
      unsigned sampler =
          combined[i].sampler_id == dummy
              ? 0
              : shader_register(
                    spvc_compiler_get_name(compiler, combined[i].sampler_id),
                    "s");
      if (texture > 9 || sampler > 1)
        throw std::runtime_error("Unsupported texture/sampler register");
      auto uniform =
          "aw_t" + std::to_string(texture) + "_s" + std::to_string(sampler);
      spvc_compiler_set_name(compiler, combined[i].combined_id,
                             uniform.c_str());
      bindings << "sampler " << texture << ' ' << sampler << ' ' << uniform
               << '\n';
    }
    const char *glsl = nullptr;
    check(spvc_compiler_compile(compiler, &glsl));
    auto cleaned = fold_constant_tables(glsl);
    write(output / (name + ".glsl"),
          {reinterpret_cast<const uint8_t *>(cleaned.data()), cleaned.size()});
    if (write_spirv)
      write(output / (name + ".spv"),
            {static_cast<const uint8_t *>(spirv.code), spirv.size});
    auto metadata = bindings.str();
    write(
        output / (name + ".bindings"),
        {reinterpret_cast<const uint8_t *>(metadata.data()), metadata.size()});
    ++total;
  }
  if (total != 46)
    throw std::runtime_error("Expected 46 DXBC shaders");
}
} // namespace aw
