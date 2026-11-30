#include "animalwell/collision_displacement.hpp"
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#if defined(__SSE__)
#include <xmmintrin.h>
#else
#include "shadow_rsqrt.hpp"
#endif

namespace animalwell {
namespace {
float magnitude(float value) noexcept {
  return std::bit_cast<float>(std::bit_cast<std::uint32_t>(value) &
                              0x7fffffffu);
}

float contact_length(CollisionPoint delta) noexcept {
  const float xx = delta.x * delta.x;
  const float yy = delta.y * delta.y;
  const float squared = yy + xx;
#if defined(__SSE__)
  const float estimate = _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(squared)));
#else
  const float estimate = detail::shadow_reference_rsqrt(squared);
#endif
  const float product = squared * estimate;
  const float half = -0.5f * product;
  const float second_product = product * estimate;
  const float refined = (second_product + -3.0f) * half;
  return magnitude(squared) < FLT_MIN ? 0.0f : refined;
}
} // namespace

CollisionPoint displace_circle_from_rectangle(CollisionPoint origin,
                                              CollisionPoint size,
                                              CollisionPoint &center,
                                              float radius) noexcept {
  const CollisionPoint far{size.x + origin.x, size.y + origin.y};
  CollisionPoint nearest, delta;
  if (far.x >= center.x && center.x >= origin.x && center.y >= origin.y &&
      far.y >= center.y) {
    nearest.x = magnitude(far.x - center.x) < magnitude(origin.x - center.x)
                    ? far.x
                    : origin.x;
    nearest.y = magnitude(far.y - center.y) < magnitude(origin.y - center.y)
                    ? far.y
                    : origin.y;
    // The original unsigned comparison also selects the x edge when unordered.
    if (!(magnitude(nearest.x - center.x) >= magnitude(nearest.y - center.y)))
      nearest.y = center.y;
    else
      nearest.x = center.x;
    delta = {nearest.x - center.x, nearest.y - center.y};
  } else {
    // SSE MIN/MAX select their second operand for unordered inputs and ties.
    nearest.x = far.x < center.x ? far.x : center.x;
    nearest.x = origin.x > nearest.x ? origin.x : nearest.x;
    nearest.y = far.y < center.y ? far.y : center.y;
    nearest.y = origin.y > nearest.y ? origin.y : nearest.y;
    delta = {center.x - nearest.x, center.y - nearest.y};
  }
  const float xx = delta.x * delta.x;
  const float yy = delta.y * delta.y;
  const float squared_radius = radius * radius;
  if (xx + yy > squared_radius)
    return {0.0f, 0.0f};

  const float length = contact_length(delta);
  // UCOMISS treats an unordered length like zero at the original JE branch.
  if (length > 0.0f || length < 0.0f) {
    const float scale = 1.0f / length;
    delta.x *= scale;
    delta.y *= scale;
  }
  const float push_x = delta.x * radius;
  const float push_y = delta.y * radius;
  center = {nearest.x + push_x, nearest.y + push_y};
  return delta;
}
} // namespace animalwell
