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
    std::cout << "core checks passed\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
