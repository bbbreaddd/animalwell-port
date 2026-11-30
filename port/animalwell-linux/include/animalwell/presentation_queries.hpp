#pragma once
#include <cstdint>

namespace animalwell {
struct PresentationSize {std::int32_t x,y;};
// Preserves the original scale truncation,32-bit wrapping products, binary32
// arithmetic, floor centering and INT_MIN result for invalid integer conversions.
void presentation_viewport(PresentationSize drawable,PresentationSize& position,PresentationSize& size);
}
