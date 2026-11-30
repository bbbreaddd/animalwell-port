#pragma once

namespace animalwell {
struct CollisionPoint {
  float x, y;
};

// Returns the contact normal, or zero when the circle misses. Contact updates
// center in place; rectangle dimensions and radius retain their signed values.
CollisionPoint displace_circle_from_rectangle(CollisionPoint rectangle_origin,
                                              CollisionPoint rectangle_size,
                                              CollisionPoint &center,
                                              float radius) noexcept;
} // namespace animalwell
