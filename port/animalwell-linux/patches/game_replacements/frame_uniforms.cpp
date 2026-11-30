#include "animalwell/frame_uniforms.hpp"
#include <bit>
#include <climits>
#include <cstddef>
#include <cstring>

namespace animalwell {
namespace {
template <class T> T read(const void *base, std::size_t offset) {
  T value;
  std::memcpy(&value, static_cast<const std::byte *>(base) + offset,
              sizeof(value));
  return value;
}
template <class T> void write(void *base, std::size_t offset, T value) {
  std::memcpy(static_cast<std::byte *>(base) + offset, &value, sizeof(value));
}
constexpr float original_float(std::uint32_t bits) {
  return std::bit_cast<float>(bits);
}
float truncate_camera(float value) {
  const auto integer = value >= -2147483648.0f && value < 2147483648.0f
                           ? static_cast<std::int32_t>(value)
                           : INT_MIN;
  return static_cast<float>(integer);
}
void tint(void *scene, float red, float green, float blue) {
  write(scene, 0x248600, read<float>(scene, 0x248600) + red);
  write(scene, 0x248604, read<float>(scene, 0x248604) + green);
  write(scene, 0x248608, read<float>(scene, 0x248608) + blue);
}
const void *save_slot(void *scene) {
  return static_cast<const std::byte *>(scene) + 0x418 +
         static_cast<std::size_t>(read<std::uint8_t>(scene, 0x40c)) * 0x27010;
}
const void *position(void *scene) {
  return static_cast<const std::byte *>(scene) + 0x93670;
}
} // namespace

void update_frame_uniforms(const FrameUniformCallbacks &cb, void *scene,
                           const std::uint32_t *palette, std::uint32_t room) {
  constexpr float normalize = original_float(0x3b808081);
  const auto addition = read<std::uint32_t>(scene, 0x834e0);
  const auto ambient = palette[2];
  for (unsigned channel = 0; channel < 4; ++channel) {
    const float source = static_cast<float>((ambient >> (channel * 8)) & 255);
    const float extra =
        channel < 3 ? static_cast<float>((addition >> (channel * 8)) & 255)
                    : 0.0f;
    write(scene, 0x248600 + channel * 4, (source + extra) * normalize);
  }
  auto *current = cb.current_scene(cb.user);
  if (cb.save_predicate(cb.user, save_slot(current), position(current)))
    tint(scene, original_float(0x3c23d70a), original_float(0x3cf5c28f),
         original_float(0x3ca3d70a));
  if (cb.flag(cb.user))
    tint(scene, original_float(0x3cf5c28f), original_float(0x3ca3d70a),
         original_float(0x3c23d70a));
  constexpr unsigned palette_indices[]{0, 1, 3};
  for (unsigned color = 0; color < 3; ++color) {
    const auto packed = palette[palette_indices[color]];
    for (unsigned channel = 0; channel < 4; ++channel)
      write(scene, 0x248610 + color * 16 + channel * 4,
            static_cast<float>((packed >> (channel * 8)) & 255) * normalize);
  }
  std::memcpy(static_cast<std::byte *>(scene) + 0x248640, palette + 4, 16);
  write(scene, 0x24868c, palette[8]);
  write(scene, 0x2486d0, cb.scalar(cb.user, 0));
  write(scene, 0x2486d4, cb.scalar(cb.user, 1));
  write(scene, 0x2486e0, cb.scalar(cb.user, 2));
  write(scene, 0x2486e4, cb.scalar(cb.user, 3));
  current = cb.current_scene(cb.user);
  float water;
  if (read<std::uint8_t>(current, 0x936cd) == 15 &&
      (read<std::uint8_t>(current, 0x9bfc5) & 2))
    water = 180.0f;
  else
    water = static_cast<float>(cb.waterline(cb.user, room));
  write(scene, 0x2486a8, water);
  std::int32_t size[2];
  cb.drawable_size(cb.user, size);
  write(scene, 0x248660, static_cast<float>(size[0]));
  write(scene, 0x248664, static_cast<float>(size[1]));
  write(scene, 0x2486a0, std::uint64_t{0x3f8000003f266666});
  current = cb.current_scene(cb.user);
  write(scene, 0x248698, read<std::uint32_t>(current, 0x248698));
  write(scene, 0x248668, truncate_camera(read<float>(scene, 0xa8460)));
  write(scene, 0x24866c, truncate_camera(read<float>(scene, 0xa8464)));
  write(scene, 0x2486ac, read<std::uint32_t>(scene, 0xa8468));
  write(scene, 0x2486b0, read<std::uint64_t>(scene, 0xa8470));
  const float time = static_cast<float>(read<std::int32_t>(current, 0x9360c)) *
                     original_float(0x3c888889);
  write(scene, 0x248690, cb.time_transform(cb.user, time, 600000.0f));
  write(scene, 0x2486b8, 10.0f);
  write(scene, 0x248680, std::uint64_t{0x3ecccccd3f800000});
  write(scene, 0x248688, 0.5f);
  write(scene, 0x248670, std::uint64_t{0x4334000043a00000});
  write(scene, 0x248678, read<float>(scene, 0x93670) + 4.0f);
  write(scene, 0x24867c, 4.0f + read<float>(scene, 0x93674));
  const bool inside =
      cb.save_predicate(cb.user, save_slot(current), position(current)) != 0;
  const float target = inside ? 200.0f : 60.0f;
  const float old = read<float>(scene, 0x2486c0);
  const float delta = (target - old) * original_float(0x3d4ccccd);
  write(scene, 0x2486c0, delta + old);
}
} // namespace animalwell
