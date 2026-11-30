#include "assets.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
namespace {
std::vector<aw::Bytes> decrypted_assets;
std::mutex asset_mutex;
} // namespace
extern "C" uintptr_t aw_boot_decrypt(unsigned id, const uint8_t *key) {
  try {
    std::lock_guard lock(asset_mutex);
    auto *record = reinterpret_cast<uint8_t *>(0x1420cf000ull + id * 48);
    if ((record[0] & 192) != 64)
      return reinterpret_cast<uintptr_t>(record);
    if (!key)
      throw std::runtime_error("Encrypted asset key is missing");
    std::array<uint8_t, 16> supplied;
    std::copy_n(key, 16, supplied.begin());
    std::span<const uint8_t> cipher{
        reinterpret_cast<const uint8_t *>(aw::le({record, 48}, 8, 8)),
        size_t(aw::le({record, 48}, 16, 4))};
    auto decoded = aw::decrypt(cipher, supplied);
    if (!decoded)
      return 0;
    decrypted_assets.push_back(std::move(*decoded));
    auto &bytes = decrypted_assets.back();
    uint64_t original = aw::le({record, 48}, 8, 8),
             pointer = reinterpret_cast<uintptr_t>(bytes.data());
    uint32_t length = bytes.size();
    std::memcpy(record + 32, &original, 8);
    std::memcpy(record + 8, &pointer, 8);
    std::memcpy(record + 16, &length, 4);
    record[0] = (record[0] & 63) | 128;
    return reinterpret_cast<uintptr_t>(record);
  } catch (const std::exception &e) {
    std::cerr << "Native asset decryption failed: " << e.what() << '\n';
    std::exit(3);
  }
}
