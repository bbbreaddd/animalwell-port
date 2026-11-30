#pragma once
#include <string>

namespace aw {
// Fold literal scalar components in SPIRV-Cross indexable temporary tables.
std::string fold_constant_tables(std::string source);
}
