#include "animalwell/vine_environment.hpp"
#include <bit>

namespace animalwell {
namespace {
std::int32_t difference(std::int32_t current, std::int32_t previous) {
  return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(current) -
                                     static_cast<std::uint32_t>(previous));
}
} // namespace

VineContextMotion
vine_context_motion(const VineEnvironmentCallbacks &callbacks) {
  if (callbacks.disabled(callbacks.user))
    return {0.0f, 0.0f};
  const auto viewport = callbacks.viewport(callbacks.user);
  const auto scale = static_cast<float>(viewport.x / 320);
  const auto previous = callbacks.previous_position(callbacks.user);
  const auto current = callbacks.position(callbacks.user);
  const auto inverse_scale = 1.0f / scale;
  return {static_cast<float>(difference(current.x, previous.x)) * inverse_scale,
          inverse_scale *
              static_cast<float>(difference(current.y, previous.y))};
}
} // namespace animalwell
