#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace aw {
// With UV magnitudes at most two, these bounds keep all 20 SDF steps and normal samples
// finite. Lighting and normal normalization retain their original NaN rules.
inline bool finite_field_domain(std::span<const std::byte> frame,
                                std::span<const std::byte> target) noexcept {
  if (frame.size() < 45 * 16 || target.size() < 8)
    return false;
  for (unsigned i = 0; i < 2; ++i) {
    float value;
    std::memcpy(&value, target.data() + i * 4, 4);
    if (!(value > 0.0f && value <= 8192.0f))
      return false;
  }
  for (unsigned i = 24 * 4; i < 45 * 4; ++i) {
    float value;
    std::memcpy(&value, frame.data() + i * 4, 4);
    if (!(value >= -10000.0f && value <= 10000.0f))
      return false;
  }
  return true;
}
inline bool finite_field_quad(std::span<const std::byte> viewport,
                              std::span<const std::byte> atlas,
                              std::span<const std::byte> vertices) noexcept {
  if (viewport.size() < 8 || atlas.size() < 8 || vertices.size() != 192)
    return false;
  for (unsigned axis = 0; axis < 2; ++axis) {
    float extent;
    std::int32_t dimension;
    std::memcpy(&extent, viewport.data() + axis * 4, 4);
    std::memcpy(&dimension, atlas.data() + axis * 4, 4);
    if (!(extent >= 1.0f && extent <= 8192.0f) || dimension < 1 || dimension > 8192)
      return false;
    for (unsigned vertex = 0; vertex < 6; ++vertex) {
      float position, texel;
      std::memcpy(&position, vertices.data() + vertex * 32 + axis * 4, 4);
      std::memcpy(&texel, vertices.data() + vertex * 32 + 8 + axis * 4, 4);
      if (!(position >= -8192.0f && position <= 8192.0f &&
            texel >= 0.0f && texel <= static_cast<float>(dimension)))
        return false;
    }
  }
  return true;
}
} // namespace aw
