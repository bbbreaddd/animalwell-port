#include "assets.hpp"
#include "guest_image.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
extern "C" int aw_test_native_adapters(const unsigned char *, size_t,
                                       const unsigned char *, size_t);
extern "C" uintptr_t aw_boot_decrypt(unsigned, const uint8_t *);
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  try {
    auto exe = aw::read_executable(argv[1]);
    auto assets = aw::extract_assets(exe);
    aw::GuestImage image(exe);
    std::array<uint8_t, 16> wrong{};
    std::array<uint8_t, 16> primary{'G', 'o', 'o', 'd', 'L', 'U', 'c', 'K',
                                    'M', 'y', 'F', 'r', 'i', 'E', 'n', 'd'};
    auto *record = reinterpret_cast<const uint8_t *>(0x1420cf000ull + 300 * 48);
    auto before = aw::Bytes(record, record + 48);
    if (aw_boot_decrypt(300, wrong.data()) != 0 ||
        !std::equal(before.begin(), before.end(), record))
      throw std::runtime_error(
          "Wrong key changed encrypted asset availability");
    if (aw_boot_decrypt(300, primary.data()) !=
            reinterpret_cast<uintptr_t>(record) ||
        record[0] != 0x81)
      throw std::runtime_error("Correct key did not activate encrypted map");
    auto size = aw::le({record, 48}, 16, 4);
    auto *data = reinterpret_cast<const uint8_t *>(aw::le({record, 48}, 8, 8));
    if (size != assets[300].bytes.size() ||
        !std::equal(assets[300].bytes.begin(),
                    assets[300].bytes.end(), data))
      throw std::runtime_error("Runtime decryption differs from reference map");
    if (aw::le({record, 48}, 32, 8) != aw::le(before, 8, 8) ||
        aw_boot_decrypt(300, wrong.data()) !=
            reinterpret_cast<uintptr_t>(record))
      throw std::runtime_error("Already-decrypted asset behavior differs");
    const auto &png = assets[255].bytes;
    const auto &ogg = assets[101].bytes;
    int result =
        aw_test_native_adapters(png.data(), png.size(), ogg.data(), ogg.size());
    if (!result)
      std::cout
          << "PASS: keyed asset availability, native PNG/Vorbis ABI, output "
             "guards, thread creation/join and Win64 stack adjustment\n";
    return result;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
