#pragma once
#include "animalwell/render_state.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace animalwell {
struct QueuedLight {
    std::int32_t x,y;
    std::uint32_t color;
    std::int32_t radius;
};
struct LightQueues {
    std::int32_t ordinary_count;
    std::array<QueuedLight,16> ordinary;
    std::int32_t priority_count;
    std::array<QueuedLight,16> priority;
};
static_assert(sizeof(QueuedLight)==16);
static_assert(offsetof(LightQueues,priority_count)==0x104);
static_assert(sizeof(LightQueues)==0x208);

// Original 0x14006bd70. Counts must be in [0,16]. Nonzero priority selects the
// second queue; full queues, zero alpha and opaque black are skipped. Position
// adds the truncated current translation with 32-bit wrapping. Invalid float
// translations convert to INT_MIN as in CVTTSS2SI, without modeling FP flags.
// Original global state and packed coordinate input are explicit typed inputs.
void queue_light(LightQueues&,std::int32_t x,std::int32_t y,std::uint32_t color,
                 std::int32_t radius,std::uint8_t priority,AwRenderOffset translation) noexcept;
}
