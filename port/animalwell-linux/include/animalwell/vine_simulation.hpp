#pragma once
#include "animalwell/collision_displacement.hpp"
#include <cstddef>
#include <cstdint>
#include <span>

namespace animalwell {
using VinePoint = CollisionPoint;
struct VineNode {
  VinePoint position;
  VinePoint predicted;
  VinePoint rest;
  VinePoint velocity;
  std::uint8_t flags;
  std::int8_t segment_length;
  std::uint8_t reserved[2];
};
static_assert(sizeof(VineNode) == 36);
static_assert(offsetof(VineNode, segment_length) == 33);
struct VineData {
  VineNode **chains;
  std::int16_t chain_count;
  std::int16_t node_count;
  std::uint32_t reserved;
};
struct VineInstance {
  VineData *data;
  std::uint64_t reserved;
};
static_assert(sizeof(VineData) == 16 && sizeof(VineInstance) == 16);
struct VineRectangle {
  VinePoint origin;
  VinePoint size;
};
struct VineMotionCallbacks {
  void *user;
  VinePoint (*context_motion)(void *);
};
// Node zero is fixed. Counts and chain pointers must describe valid storage;
// the context callback may replace instance.data or mutate its chain table.
// The rectangle count must fit a nonnegative signed 32-bit count.
void update_vine(VineInstance &, std::span<const VineRectangle>,
                 const VineMotionCallbacks &);
void update_vine(VineInstance &, std::span<const VineRectangle>,
                 const VineMotionCallbacks &, unsigned constraint_iterations);

struct VineCollisionEntry {
  const VinePoint *position;
  std::uint64_t reserved;
  std::int32_t offset_x, offset_y;
  std::int32_t width, height;
  std::uint8_t flags;
  std::uint8_t padding[7];
};
static_assert(sizeof(VineCollisionEntry) == 40);
struct VineCollisionView {
  const VineCollisionEntry *entries;
  std::int32_t count;
};
struct VineListView {
  VineInstance *instances;
  std::int32_t count;
};
struct VineRoomCallbacks {
  VineMotionCallbacks motion;
  VineCollisionView (*collision_entries)(void *);
  VineListView (*current_vines)(void *);
};
// At most 64 active colliders, matching the original stack array capacity.
// Collect colliders once; reread the vine list after every instance update.
void update_room_vines(const VineRoomCallbacks &);
void update_room_vines(const VineRoomCallbacks &, unsigned constraint_iterations);
} // namespace animalwell
