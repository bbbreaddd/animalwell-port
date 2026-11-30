#pragma once
#include "assets.hpp"
#include <string>

namespace aw {
// Internal emitter entry point for synthetic instruction tests.
// Instrumented functions use the harness's fuzz_flags global for flag input/output.
std::string translate_instructions(const Bytes& bytes, uint64_t address,
                                   bool instrument_flags = false);
}
