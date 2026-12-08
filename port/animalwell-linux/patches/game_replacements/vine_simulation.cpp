#include "animalwell/vine_simulation.hpp"
#include "shadow_rsqrt.hpp"
#include <array>
#include <cmath>
#if (defined(__i386__) || defined(__x86_64__)) &&                              \
    !defined(AW_VINE_FORCE_REFERENCE_RSQRT)
#include <xmmintrin.h>
#endif

namespace animalwell {
namespace {
float reciprocal_sqrt_estimate(float value) {
#if (defined(__i386__) || defined(__x86_64__)) &&                              \
    !defined(AW_VINE_FORCE_REFERENCE_RSQRT)
  return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(value)));
#else
  return detail::shadow_reference_rsqrt(value);
#endif
}
VinePoint normalized_difference(VinePoint a, VinePoint b) {
  VinePoint delta{a.x - b.x, a.y - b.y};
  const float squared = delta.y * delta.y + delta.x * delta.x;
  const float estimate = reciprocal_sqrt_estimate(squared);
  const float product = squared * estimate;
  float length = ((product * estimate - 3.0f) * product) * -0.5f;
  if (std::fabs(squared) < 0x1p-126f)
    length = 0.0f;
  // UCOMISS treats an unordered comparison as equal in this branch.
  if (length != 0.0f && !std::isnan(length)) {
    const float inverse = 1.0f / length;
    delta.x *= inverse;
    delta.y *= inverse;
  }
  return delta;
}
VinePoint constrain(VinePoint point, VinePoint anchor, std::int8_t length) {
  const auto direction = normalized_difference(point, anchor);
  return {direction.x * static_cast<float>(length) + anchor.x,
          direction.y * static_cast<float>(length) + anchor.y};
}
} // namespace

void update_vine(VineInstance &instance,
                 std::span<const VineRectangle> rectangles,
                 const VineMotionCallbacks &callbacks, unsigned constraint_iterations) {
  auto *data = instance.data;
  if (!data || data->chain_count <= 0)
    return;
  for (std::int64_t chain_index = 0;; ++chain_index) {
    const std::int32_t count = data->node_count;
    auto **chains = data->chains;
    const auto context = callbacks.context_motion(callbacks.user);
    if (count > 1) {
      const VinePoint motion{context.x * -0.0125f, context.y * -0.0125f};
      for (std::int32_t j = count - 1; j > 0; --j) {
        auto &node = chains[chain_index][j];
        auto position = node.position;
        node.predicted = position;
        node.velocity.x *= 0.97f;
        node.velocity.y *= 0.97f;
        const float speed_squared = node.velocity.y * node.velocity.y +
                                    node.velocity.x * node.velocity.x;
        if (!(speed_squared >= 0.005f)) {
          const auto dx = position.x - node.rest.x;
          const auto dy = position.y - node.rest.y;
          if (!(dy * dy + dx * dx >= 0.05f)) {
            node.velocity = {0.0f, 0.0f};
            position = node.rest;
            node.position = position;
            node.predicted = position;
          }
        }
        node.velocity.y += 0.172f;
        node.predicted.x = (position.x + motion.x) + node.velocity.x;
        node.predicted.y = (node.predicted.y + motion.y) + node.velocity.y;
      }
      for (std::int32_t j = 1; j < count; ++j) {
        auto &node = chains[chain_index][j];
        for (unsigned iteration = 0; iteration < constraint_iterations; ++iteration) {
          for (const auto &rectangle : rectangles)
            displace_circle_from_rectangle(rectangle.origin, rectangle.size,
                                           node.predicted, 1.0f);
          if (j < count - 1) {
            const auto &next = chains[chain_index][j + 1];
            node.predicted =
                constrain(node.predicted, next.predicted, next.segment_length);
          }
          const auto &previous = chains[chain_index][j - 1];
          node.predicted = constrain(node.predicted, previous.predicted,
                                     node.segment_length);
        }
      }
      for (std::int32_t j = count - 1; j > 0; --j) {
        auto &node = chains[chain_index][j];
        node.velocity = {node.predicted.x - node.position.x,
                         node.predicted.y - node.position.y};
        node.position = node.predicted;
      }
    }
    data = instance.data;
    if (chain_index + 1 >= data->chain_count)
      break;
  }
}

void update_room_vines(const VineRoomCallbacks &callbacks, unsigned constraint_iterations) {
  std::array<VineRectangle, 64> rectangles;
  std::size_t active = 0;
  const auto collisions = callbacks.collision_entries(callbacks.motion.user);
  for (std::int32_t i = 0; i < collisions.count; ++i) {
    const auto &entry = collisions.entries[i];
    if (entry.position && (entry.flags & 1)) {
      rectangles[active++] = {
          {static_cast<float>(entry.offset_x) + entry.position->x,
           static_cast<float>(entry.offset_y) + entry.position->y},
          {static_cast<float>(entry.width), static_cast<float>(entry.height)}};
    }
  }
  auto vines = callbacks.current_vines(callbacks.motion.user);
  for (std::int64_t i = 0; i < vines.count; ++i) {
    update_vine(vines.instances[i], {rectangles.data(), active},
                callbacks.motion, constraint_iterations);
    vines = callbacks.current_vines(callbacks.motion.user);
  }
}
void update_vine(VineInstance &instance, std::span<const VineRectangle> rectangles,
                 const VineMotionCallbacks &callbacks) {
  update_vine(instance, rectangles, callbacks, 6);
}
void update_room_vines(const VineRoomCallbacks &callbacks) {
  update_room_vines(callbacks, 6);
}
} // namespace animalwell
