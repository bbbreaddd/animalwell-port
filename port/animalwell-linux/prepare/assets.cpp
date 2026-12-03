#include "assets.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>
namespace aw {
Bytes read(const std::filesystem::path &p) {
  std::ifstream f(p, std::ios::binary | std::ios::ate);
  if (!f)
    throw std::runtime_error("Cannot open " + p.string());
  auto n = f.tellg();
  if (n < 0 || n > 128 * 1024 * 1024)
    throw std::runtime_error("Invalid file size: " + p.string());
  Bytes b(static_cast<size_t>(n));
  f.seekg(0);
  if (!f.read(reinterpret_cast<char *>(b.data()), b.size()))
    throw std::runtime_error("Cannot read " + p.string());
  return b;
}
void write(const std::filesystem::path &p, std::span<const uint8_t> b) {
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f.write(reinterpret_cast<const char *>(b.data()), b.size());
  f.close();
}
uint64_t le(std::span<const uint8_t> b, size_t p, unsigned n) {
  if (n > 8 || p > b.size() || n > b.size() - p)
    throw std::runtime_error("Truncated binary record");
  uint64_t v = 0;
  for (unsigned i = 0; i < n; ++i)
    v |= uint64_t(b[p + i]) << (8 * i);
  return v;
}
static uint8_t mul(uint8_t a, uint8_t b) {
  uint8_t v = 0;
  for (int i = 0; i < 8; ++i) {
    if (b & 1)
      v ^= a;
    a = uint8_t((a << 1) ^ ((a & 128) ? 0x1b : 0));
    b >>= 1;
  }
  return v;
}
struct Tables {
  std::array<uint8_t, 256> s{}, inv{};
  Tables() {
    for (int i = 0; i < 256; ++i) {
      uint8_t x = 0;
      if (i) {
        x = 1;
        for (int j = 0; j < 254; ++j)
          x = mul(x, uint8_t(i));
      }
      auto rot = [](uint8_t v, int n) {
        return uint8_t((v << n) | (v >> (8 - n)));
      };
      s[i] = x ^ rot(x, 1) ^ rot(x, 2) ^ rot(x, 3) ^ rot(x, 4) ^ 0x63;
      inv[s[i]] = uint8_t(i);
    }
  }
};
std::optional<Bytes> decrypt(std::span<const uint8_t> data,
                             const std::array<uint8_t, 16> &key) {
  static const Tables t;
  if (data.size() < 32 || data.size() % 16)
    throw std::runtime_error("Invalid encrypted asset size");
  std::array<uint8_t, 176> normal{}, rk{};
  std::copy(key.begin(), key.end(), normal.begin());
  uint8_t rc = 1;
  for (int p = 16; p < 176; p += 4) {
    std::array<uint8_t, 4> a;
    std::copy_n(normal.begin() + p - 4, 4, a.begin());
    if (p % 16 == 0) {
      a = {uint8_t(t.s[a[1]] ^ rc), t.s[a[2]], t.s[a[3]], t.s[a[0]]};
      rc = mul(rc, 2);
    }
    for (int j = 0; j < 4; ++j)
      normal[p + j] = normal[p + j - 16] ^ a[j];
  }
  // The shipped format transposes each AES round key.
  for (int r = 0; r < 11; ++r)
    for (int i = 0; i < 16; ++i)
      rk[r * 16 + i] = normal[r * 16 + (i % 4) * 4 + i / 4];
  auto block = [&](size_t p) {
    std::array<uint8_t, 16> a;
    for (int i = 0; i < 16; ++i)
      a[i] = data[p + i] ^ rk[160 + i];
    for (int r = 9; r >= 0; --r) {
      auto old = a;
      for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
          a[col * 4 + row] = t.inv[old[((col - row + 4) % 4) * 4 + row]];
      for (int i = 0; i < 16; ++i)
        a[i] ^= rk[r * 16 + i];
      if (r)
        for (int col = 0; col < 4; ++col) {
          auto *b = a.data() + col * 4;
          std::array<uint8_t, 4> v{b[0], b[1], b[2], b[3]};
          for (int row = 0; row < 4; ++row)
            b[row] = mul(v[row], 14) ^ mul(v[(row + 1) % 4], 11) ^
                     mul(v[(row + 2) % 4], 13) ^ mul(v[(row + 3) % 4], 9);
        }
    }
    for (int i = 0; i < 16; ++i)
      a[i] ^= data[p - 16 + i];
    return a;
  };
  auto check = block(16);
  if (!std::equal(check.begin(), check.end(), rk.begin()))
    return std::nullopt;
  Bytes out(data.size() - 32);
  for (size_t p = 32; p < data.size(); p += 16) {
    auto a = block(p);
    std::copy(a.begin(), a.end(), out.begin() + p - 32);
  }
  return out;
}
static Bytes decode(std::span<const uint8_t> data) {
  static constexpr std::array<std::array<uint8_t, 16>, 3> keys{
      {{'G', 'o', 'o', 'd', 'L', 'U', 'c', 'K', 'M', 'y', 'F', 'r', 'i', 'E',
        'n', 'd'},
       {0xc9, 0x9b, 0x64, 0x96, 0x5c, 0xce, 0x04, 0xf0, 0xf5, 0xcb, 0x54, 0xca,
        0xc9, 0xab, 0x62, 0xc6},
       {0x11, 0x14, 0x18, 0x14, 0x88, 0x82, 0x42, 0x82, 0x28, 0x24, 0x88, 0x82,
        0x11, 0x18, 0x44, 0x11}}};
  for (const auto &key : keys)
    if (auto result = decrypt(data, key))
      return std::move(*result);
  throw std::runtime_error("No asset decryption key matched");
}
Bytes read_executable(const std::filesystem::path &path) {
  auto exe = read(path);
  if (sha256(exe) != supported_sha)
    throw std::runtime_error("Unsupported Animal Well.exe SHA-256; original "
                             "supported PC executable required");
  auto pe = le(exe, 0x3c, 4);
  if (le(exe, pe, 4) != 0x4550 || le(exe, pe + 4, 2) != 0x8664 ||
      le(exe, pe + 24, 2) != 0x20b)
    throw std::runtime_error("Invalid AMD64 PE image");
  return exe;
}
std::vector<Asset> extract_assets(std::span<const uint8_t> b, bool shaders_only) {
  auto pe = le(b, 0x3c, 4);
  auto count = le(b, pe + 6, 2), table = pe + 24 + le(b, pe + 20, 2),
       base = le(b, pe + 48, 8);
  auto range = [&](uint64_t va, size_t n) {
    if (va < base)
      throw std::runtime_error("Invalid asset VA");
    auto rva = va - base;
    for (size_t i = 0; i < count; ++i) {
      size_t s = table + 40 * i;
      auto start = le(b, s + 12, 4), size = le(b, s + 16, 4),
           raw = le(b, s + 20, 4);
      if (rva >= start && rva - start <= size && n <= size - (rva - start)) {
        auto off = raw + rva - start;
        if (off > b.size() || n > b.size() - off)
          break;
        return b.subspan(off, n);
      }
    }
    throw std::runtime_error("Asset outside PE raw sections");
  };
  auto records = range(0x1420cf000, 676 * 48);
  std::vector<Asset> assets;
  assets.reserve(676);
  for (size_t id = 0; id < 676; ++id) {
    auto record = records.subspan(id * 48, 48);
    if (shaders_only && record[0] != 7) {
      // Keep shader IDs stable without copying or decrypting unrelated assets.
      assets.push_back({record[0], {}});
      continue;
    }
    auto data = range(le(record, 8, 8), le(record, 16, 4));
    assets.push_back({record[0], (record[0] & 192) == 64
                                    ? decode(data)
                                    : Bytes(data.begin(), data.end())});
  }
  if (!shaders_only) {
    for (int id : {300, 157, 193, 52, 222}) {
      const auto &m = assets[id].bytes;
      if (le(m, 0, 4) != 0xf00dcafe || 16 + le(m, 4, 2) * 7048 > m.size())
        throw std::runtime_error("Invalid map payload");
    }
  }
  return assets;
}
} // namespace aw
