#pragma once
#include "../../include/x86_estimates.h"

namespace animalwell::detail {
inline float shadow_reference_rsqrt(float value) noexcept {
    return aw_reference_rsqrt(value);
}
}
