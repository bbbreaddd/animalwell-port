#include "animalwell/map_pixels.hpp"
#include "animalwell/light_environment.hpp"
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>

namespace animalwell {
namespace {
template <class T> T read(const void *base, std::ptrdiff_t offset) {
  T value;
  std::memcpy(&value, static_cast<const std::byte *>(base) + offset,
              sizeof(value));
  return value;
}
template <class T>
void write(void *base, std::ptrdiff_t offset, const T &value) {
  std::memcpy(static_cast<std::byte *>(base) + offset, &value, sizeof(value));
}
bool saved_bit(const void *scene, std::uint8_t slot, std::ptrdiff_t map,
               std::int32_t linear) {
  const auto bits = read<std::uint8_t>(
      scene, map + std::ptrdiff_t(slot) * 0x27010 + linear / 8);
  return (bits & (1u << (std::uint32_t(linear) & 7))) != 0;
}
// Packed signed-byte room coordinates retain the original biased wrapping.
unsigned wrap(std::uint8_t value, unsigned divisor) noexcept {
    if(value < 128) return value % divisor;
    const unsigned magnitude = 256u-value;
    return static_cast<std::uint8_t>(value + (magnitude/divisor)*divisor + divisor);
}
std::int32_t index(const RoomMap& map, std::uint16_t packed) noexcept {
    const auto x=wrap(static_cast<std::uint8_t>(packed),20);
    const auto y=wrap(static_cast<std::uint8_t>(packed>>8),24);
    return read<std::int32_t>(&map, offsetof(RoomMap,room_index)+4*(y*20+x));
}
const RoomMap& current_map(const AwGeometryState& state) noexcept {
    const auto world=read<std::int32_t>(&state,0x89d064);
    return *reinterpret_cast<const RoomMap*>(reinterpret_cast<const unsigned char*>(&state)+0x2d0+std::ptrdiff_t(world)*sizeof(RoomMap));
}
std::uint8_t room_backdrop(const RoomMap& map,std::uint16_t packed) noexcept {
    const auto i=index(map,packed);return i==-1 ? 0 : map.rooms[i].backdrop;
}
std::uint8_t room_water_level(const RoomMap& map,std::uint16_t packed) noexcept {
    const auto i=index(map,packed);return i==-1 ? 180 : map.rooms[i].water_level;
}
std::uint8_t renderer_room_backdrop(const AwGeometryState& s,std::uint16_t p) noexcept {return room_backdrop(current_map(s),p);}
std::uint8_t renderer_room_water_level(const AwGeometryState& s,std::uint16_t p) noexcept {return room_water_level(current_map(s),p);}

using Color = std::array<std::uint32_t, 3>;
} // namespace
void update_room_map_pixels(void *scene, const AwGeometryState &geometry,
                            std::uint16_t packed_room) {
  write(scene, 0x3e5af4, std::uint8_t(read<std::uint8_t>(scene, 0x3e5af4) | 1));
  const RoomCoordinate room{std::uint8_t(packed_room),
                            std::uint8_t(packed_room >> 8)};
  const auto backdrop =
      std::bit_cast<std::int8_t>(renderer_room_backdrop(geometry, packed_room));
  const auto palette =
      read<std::uint32_t>(scene, 0x46b2a4 + std::ptrdiff_t(backdrop) * 4);
  const Color base{
      std::uint32_t(float(std::int32_t(palette & 255) - 70) * 0.5f + 70.0f),
      std::uint32_t(float(std::int32_t((palette >> 8) & 255) - 80) * 0.5f +
                    80.0f),
      std::uint32_t(float(std::int32_t((palette >> 16) & 255) - 220) * 0.5f +
                    220.0f)};
  const Color dark{
      std::uint32_t(std::bit_cast<float>(std::uint32_t{0x3dcccccd}) *
                    float(base[0] & 255)),
      std::uint32_t(std::bit_cast<float>(std::uint32_t{0x3e99999a}) *
                    float(base[1] & 255)),
      std::uint32_t(std::bit_cast<float>(std::uint32_t{0x3f4ccccd}) *
                    float(base[2] & 255))};
  Color pale;
  for (unsigned lane = 0; lane < 3; ++lane)
    pale[lane] =
        std::uint32_t(float(255u - (base[lane] & 255)) *
                          std::bit_cast<float>(std::uint32_t{0x3eb33333}) +
                      float(base[lane] & 255));
  const auto saved_world = read<std::uint8_t>(scene, 0x40c);
  const LightEnvironment environment{&geometry,
                                     static_cast<const std::byte *>(scene)};
  for (std::int32_t y = 0; y < 22; ++y) {
    for (std::int32_t x = 0; x < 40; ++x) {
      const auto tile = light_room_tile(geometry, room, x, y, 0).id;
      const auto left = light_room_tile(geometry, room, x - 1, y, 0).id;
      const auto edge = x == 0 || y == 0 ? 15u : 0u;
      const auto flags = light_tile_flags(environment, room, x, y, 0);
      const auto linear =
          (std::int32_t(std::bit_cast<std::int8_t>(room.y)) * 22 + y) * 800 +
          std::int32_t(std::bit_cast<std::int8_t>(room.x)) * 40 + x;
      Color color{edge, edge, edge};
      if ((std::uint32_t(light_active_world(geometry)) & 3) != 0 ||
          !saved_bit(scene, saved_world, 0x1a486, linear)) {
        if ((flags & 15) == 15) {
          color = tile == 0x87 ? pale : base;
        } else {
          color = {0x8f, 0x56, 0x3b};
          if (!(flags & 4) && tile != 0x17) {
            if (tile == 0x325)
              color = {255, 255, 255};
            else if ((tile & 0xfffe) == 0x1c)
              color = {0x46, 0x46, 0x46};
            else if ((tile & 0xfffe) == 0x82)
              color = {0xff, 0x83, 0xa7};
            else if ((tile & 0xfffe) == 0xae)
              color = {0x3e, 0x86, 0xff};
            else {
              color = pale;
              if (read<std::uint8_t>(scene, tile) != 0x75 &&
                  read<std::uint8_t>(scene, left) != 0x75) {
                color = {edge, edge, edge};
                const auto water =
                    renderer_room_water_level(geometry, packed_room);
                const auto snapped = std::int32_t(float(water) * 0.125f);
                if (float(snapped) * 8.0f <= float(y * 8))
                  color = dark;
              }
            }
          }
        }
      }
      std::uint32_t alpha =
          saved_bit(scene, saved_world, 0x804, linear) ? 15u : 0u;
      if (saved_bit(scene, saved_world, 0xd645, linear))
        alpha = (alpha - 16u) & 255;
      const auto pixel = (color[0] & 255) | ((color[1] & 255) << 8) |
                         ((color[2] & 255) << 16) | (alpha << 24);
      write(scene, 0x2490b8 + std::ptrdiff_t(linear) * 4, pixel);
    }
  }
}
} // namespace animalwell
