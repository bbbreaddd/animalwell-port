#include "assets.hpp"
#include <iostream>
#include <stdexcept>
int main() {
  try {
    if (aw::sha256({}) !=
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
      throw std::runtime_error("SHA empty");
    std::string abc = "abc";
    if (aw::sha256(
            {reinterpret_cast<const uint8_t *>(abc.data()), abc.size()}) !=
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
      throw std::runtime_error("SHA abc");
    bool failed = false;
    try {
      aw::le({}, 0, 4);
    } catch (const std::exception &) {
      failed = true;
    }
    if (!failed)
      throw std::runtime_error("Truncation accepted");

    // One PE section containing the asset table and a shared minimal map payload.
    constexpr uint64_t base = 0x140000000, table = 0x20cf000;
    constexpr size_t raw = 0x200, payload = raw + 676 * 48;
    aw::Bytes exe(payload + 16);
    auto put = [&](size_t offset, uint64_t value, unsigned width) {
      for (unsigned i = 0; i < width; ++i)
        exe.at(offset + i) = uint8_t(value >> (8 * i));
    };
    put(0x3c, 0x80, 4);
    put(0x80 + 6, 1, 2);
    put(0x80 + 20, 0xf0, 2);
    put(0x80 + 48, base, 8);
    constexpr size_t section = 0x80 + 24 + 0xf0;
    put(section + 12, table, 4);
    put(section + 16, exe.size() - raw, 4);
    put(section + 20, raw, 4);
    put(payload, 0xf00dcafe, 4);
    for (size_t id = 0; id < 676; ++id) {
      put(raw + id * 48, (id >= 543 && id <= 587) || id == 628 ? 7 : 0, 1);
      put(raw + id * 48 + 8, base + table + payload - raw, 8);
      put(raw + id * 48 + 16, 16, 4);
    }
    const auto all = aw::extract_assets(exe);
    const auto shaders = aw::extract_assets(exe, true);
    if (all.size() != 676 || shaders.size() != all.size())
      throw std::runtime_error("Asset IDs changed");
    size_t shader_count = 0;
    for (size_t id = 0; id < all.size(); ++id) {
      if (shaders[id].flags != all[id].flags ||
          (all[id].flags == 7 ? shaders[id].bytes != all[id].bytes
                              : !shaders[id].bytes.empty()))
        throw std::runtime_error("Shader selection changed asset contents");
      shader_count += all[id].flags == 7;
    }
    if (shader_count != 46)
      throw std::runtime_error("Shader selection count");
    put(raw, 64, 1);
    aw::extract_assets(exe, true);
    failed = false;
    try {
      aw::extract_assets(exe);
    } catch (const std::exception &) {
      failed = true;
    }
    if (!failed)
      throw std::runtime_error("Full extraction skipped encrypted asset validation");
    std::cout << "core checks passed\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
