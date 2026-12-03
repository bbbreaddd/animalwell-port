#pragma once

std::unique_ptr<Pipeline> create_compact_pipeline(Renderer& r, const Pipeline& base) {
  const char* directory = std::getenv("AW_COMPACT_SHADER_DIR");
  if (aw::handheld_profile() != aw::HandheldProfile::handheld ||
      !directory || !*directory ||
      (base.asset != 543 && base.asset != 544 && base.asset != 567 && base.asset != 576 && base.asset != 585))
    return {};

  // Water draws directly over the scene; its translucent material requires
  // the original source-alpha blend rather than an overwrite pipeline.
  if (base.asset == 585 && r.blends[base.blend].arguments !=
      std::array<std::uint32_t, 8>{1, 6, 1, 0, 4, 7, 1, 15})
    throw std::runtime_error("Unsupported handheld water blend");

  const auto path = std::filesystem::path(directory) /
                    (std::to_string(base.asset) + ".frag.glsl");
  std::ifstream input(path);
  if (!input)
    throw std::runtime_error("Missing handheld material: " + path.string());
  const std::string source((std::istreambuf_iterator<char>(input)), {});
  auto p = std::make_unique<Pipeline>();
  p->asset = base.asset;
  p->blend = base.blend;
  p->format = base.format;
  p->primitive = base.primitive;

  try {
    p->program = link_sources(r, path, source);
    p->clip_y = glGetUniformLocation(p->program, "aw_clip_y");
    p->fragment_y = glGetUniformLocation(p->program, "aw_fragment_y");
    p->fragment_scale = glGetUniformLocation(p->program, "aw_fragment_scale");
    p->active_lights = glGetUniformLocation(p->program, "aw_active_lights");
    if (p->clip_y < 0)
      throw std::runtime_error("Handheld material lacks native origin convention");
    p->uniforms = {{0, 0, 1408}, {2, 8, 16}, {3, 9, 16}};
    auto sampler = [&](unsigned slot, const char* name, unsigned filter = 0) {
      const GLint location = glGetUniformLocation(p->program, name);
      if (location >= 0)
        p->samplers.push_back({slot, filter, unsigned(p->samplers.size()), location});
    };
    if (p->asset == 543) {
      sampler(0, "background_tiles");
      sampler(1, "lighting_mask");
      p->uniforms.push_back({2, 1, 16});
      sampler(4, "visibility");
      sampler(7, "foreground_lights");
      sampler(9, "separated_lights");
    }
    if (p->asset == 544 || p->asset == 567) {
      sampler(0, "background_texture", p->asset == 544 ? 1 : 0);
      p->uniforms.push_back({2, 1, 16});
    }
    if (p->asset == 576) {
      sampler(0, "sprite_texture");
      sampler(1, "lighting_mask");
      sampler(4, "visibility");
      sampler(7, "foreground_lights");
    }
  } catch (...) {
    if (p->program) glDeleteProgram(p->program);
    throw;
  }
  return p;
}
