#include "guest_image.hpp"
#include <cstring>
#include <stdexcept>
#include <sys/mman.h>
namespace aw {
GuestImage::GuestImage(std::span<const uint8_t> b) {
  size_t pe = le(b, 0x3c, 4);
  size_ = le(b, pe + 80, 4);
  base_ =
      mmap(reinterpret_cast<void *>(0x140000000), size_, PROT_READ | PROT_WRITE,
           MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
  if(base_!=MAP_FAILED&&base_!=reinterpret_cast<void*>(0x140000000)){
    munmap(base_,size_);base_=nullptr;
    throw std::runtime_error("Guest image address is occupied");
  }
  if (base_ == MAP_FAILED) {
    base_ = nullptr;
    throw std::runtime_error("Cannot reserve fixed guest image address");
  }
  try {
    size_t headers = le(b, pe + 84, 4);
    if (headers > b.size() || headers > size_)
      throw std::runtime_error("Invalid PE headers");
    std::memcpy(base_, b.data(), headers);
    size_t table = pe + 24 + le(b, pe + 20, 2);
    for (size_t i = 0; i < le(b, pe + 6, 2); ++i) {
      size_t s = table + 40 * i, rva = le(b, s + 12, 4), n = le(b, s + 16, 4),
             raw = le(b, s + 20, 4);
      if (rva > size_ || n > size_ - rva || raw > b.size() ||
          n > b.size() - raw)
        throw std::runtime_error("Invalid PE section");
      std::memcpy(static_cast<uint8_t *>(base_) + rva, b.data() + raw, n);
    }
  } catch (...) {
    munmap(base_, size_);
    base_ = nullptr;
    throw;
  }
}
GuestImage::~GuestImage() {
  if (base_)
    munmap(base_, size_);
}
} // namespace aw
