#pragma once
#include "assets.hpp"
namespace aw {
class GuestImage {
public:
  explicit GuestImage(std::span<const uint8_t> exe);
  ~GuestImage();
  GuestImage(const GuestImage &) = delete;
  GuestImage &operator=(const GuestImage &) = delete;

private:
  void *base_ = nullptr;
  size_t size_ = 0;
};
} // namespace aw
