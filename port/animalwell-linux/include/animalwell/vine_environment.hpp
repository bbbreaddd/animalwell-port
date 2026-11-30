#pragma once
#include <cstdint>

namespace animalwell {
struct VineContextPosition {
  std::int32_t x, y;
};
struct VineContextMotion {
  float x, y;
};
struct VineEnvironmentCallbacks {
  void *user;
  bool (*disabled)(void *);
  VineContextPosition (*viewport)(void *);
  VineContextPosition (*previous_position)(void *);
  VineContextPosition (*position)(void *);
};

// Callback order retains the original snapshot before the current-position
// query.
VineContextMotion
vine_context_motion(const VineEnvironmentCallbacks &callbacks);
} // namespace animalwell
