#pragma once
#include "../../include/x86_estimates.h"

namespace animalwell::detail {
inline float frame_reference_rcp(float value) noexcept {
    return aw_reference_rcp(value);
}
}
