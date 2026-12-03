#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>
namespace aw {
using Bytes = std::vector<uint8_t>;
inline constexpr char supported_sha[] =
    "783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346";
Bytes read(const std::filesystem::path &path);
void write(const std::filesystem::path &path, std::span<const uint8_t> bytes);
std::string sha256(std::span<const uint8_t> bytes);
uint64_t le(std::span<const uint8_t> bytes, size_t offset, unsigned width);
struct Asset {
  uint8_t flags;
  Bytes bytes;
};
std::optional<Bytes> decrypt(std::span<const uint8_t> data,
                             const std::array<uint8_t, 16> &key);
Bytes read_executable(const std::filesystem::path &exe);
std::vector<Asset> extract_assets(std::span<const uint8_t> exe, bool shaders_only = false);
void translate_shaders(std::span<const Asset> assets,
                       const std::filesystem::path &output, bool write_spirv = true);
} // namespace aw
