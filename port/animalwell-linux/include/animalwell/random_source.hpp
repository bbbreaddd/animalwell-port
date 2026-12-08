#pragma once
#include <cstdint>

namespace animalwell {
// Each call consumes one original CRT sample (0..32767).
struct RandomSource {
    void* user;
    std::int32_t (*next)(void*);
};
}
