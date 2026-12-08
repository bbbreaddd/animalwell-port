#pragma once
#include "animalwell/light_environment.hpp"
#include "animalwell/random_source.hpp"
#include <cstdint>
namespace animalwell {
struct TileDetailServices {
  void *user;
  void *(*current_scene)(void *);
  AwGeometryState *(*current_geometry)(void *);
  RandomSource random;
  std::uint8_t (*interaction_prompt_6d1d0)(void *);
  float (*sine)(void *, float);
};
// Full48090 per-tile submission. Packed room is x in low8,y in high8; tile
// metadata retains all32bits. Gameplay covers e0ec; save covers1ed and its
// listed positions. Scene/save/geometry and atlas/sprite backing remain live.
// Pure root getters; random,input,and scalar sine may mutate roots/backing.
// Autotile paths require in-room tile coordinates and layer0/1; other source
// atlas/sprite/geometry/queue domains apply, with space for nested stack
// pushes.
void draw_tile_detail(const TileDetailServices &, std::int32_t pixel_x,
                      std::int32_t pixel_y, std::uint16_t room,
                      std::int32_t tile_x, std::int32_t tile_y,
                      std::int32_t layer, std::uint32_t encoded,
                      const void *gameplay, const void *save);
// Compact rendering can omit unused normal-map geometry in bins4/5/6.
void draw_tile_detail(const TileDetailServices &, std::int32_t pixel_x,
                      std::int32_t pixel_y, std::uint16_t room,
                      std::int32_t tile_x, std::int32_t tile_y,
                      std::int32_t layer, std::uint32_t encoded,
                      const void *gameplay, const void *save, bool normal_maps);
struct TileLayerCallbacks {
    void* user;
    // Pure root loads. Draw may replace either root before the next tile.
    const AwGeometryState* (*geometry)(void*);
    const std::byte* (*scene)(void*);
    void (*draw_tile)(void*, std::int32_t screen_x, std::int32_t screen_y,
        RoomCoordinate room, std::int32_t tile_x, std::int32_t tile_y,
        std::int32_t layer, std::uint32_t tile, void* context, void* save);
};
// Original 0x140047ef0. Visits 40x22 cells and a forty-cell vertical seam.
// Layer is 0 or 1. Root/map/atlas/save backing satisfies LightEnvironment's
// lookup contract; draw callbacks may mutate it and replace live roots.
void draw_tile_layer(const TileLayerCallbacks&, RoomCoordinate,
    std::int32_t layer, void* context, void* save, std::uint16_t excluded_flags);
} // namespace animalwell
