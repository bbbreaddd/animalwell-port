#include "animalwell/tile_rendering.hpp"
#include "animalwell/graphics_wrappers.hpp"
#include "animalwell/room_tiles.hpp"
#include "animalwell/light_queue.hpp"
#include "animalwell/shadow_geometry.hpp"
#include "animalwell/render_state.h"
#include "animalwell/sprite_render.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <limits>
namespace animalwell {
namespace {
void draw_encoded_atlas_tile(AwGeometryState *state,
                             const AwSpriteAtlasEntry *atlas, std::int32_t x,
                             std::int32_t y, std::uint32_t encoded,
                             std::int32_t frame) {
  aw_atlas_draw_tile(state, atlas, std::uint16_t(encoded), x, y, frame,
                     std::uint8_t((encoded >> 24) & 1),
                     std::uint8_t((encoded >> 25) & 1),
                     std::uint8_t((encoded >> 26) & 3));
}

const Tile& room_tile_unchecked(const Room& room, std::int32_t x, std::int32_t y,
                                std::int32_t layer) noexcept {
    return room.tiles[layer][y][x];
}

const Tile& room_tile_clamped(const Room& room, std::int32_t x, std::int32_t y,
                              std::int32_t layer) noexcept {
    return room_tile_unchecked(room,std::clamp(x,0,39),std::clamp(y,0,21),layer);
}

std::uint8_t tile_flag_edges(const AwSpriteAtlasEntry* atlas, const Room& room,
    std::int32_t x, std::int32_t y, std::int32_t layer, std::uint16_t flags) noexcept {
    std::uint8_t edges=0;
    if (x==0 || (atlas[room_tile_unchecked(room,x-1,y,layer).id].flags&flags)) edges|=1;
    if (x==39 || (atlas[room_tile_unchecked(room,x+1,y,layer).id].flags&flags)) edges|=2;
    if (y==0 || (atlas[room_tile_unchecked(room,x,y-1,layer).id].flags&flags)) edges|=4;
    if (y==21 || (atlas[room_tile_unchecked(room,x,y+1,layer).id].flags&flags)) edges|=8;
    return edges;
}

std::uint8_t tile_matching_edges(const Room& room, std::int32_t x, std::int32_t y,
                                 std::int32_t layer) noexcept {
    const auto id=room_tile_clamped(room,x,y,layer).id;
    std::uint8_t edges=0;
    if (x==0 || room_tile_unchecked(room,x-1,y,layer).id==id) edges|=1;
    if (x==39 || room_tile_unchecked(room,x+1,y,layer).id==id) edges|=2;
    if (y==0 || room_tile_unchecked(room,x,y-1,layer).id==id) edges|=4;
    if (y==21 || room_tile_unchecked(room,x,y+1,layer).id==id) edges|=8;
    return edges;
}

RoomMap& selected_world(AwGeometryState* state) {
    auto* bytes = reinterpret_cast<unsigned char*>(state);
    std::int32_t index;
    std::memcpy(&index, bytes + 0x89d064, sizeof(index));
    return *reinterpret_cast<RoomMap*>(bytes + 0x2d0 + std::ptrdiff_t(index) * sizeof(RoomMap));
}
Room* room_at(RoomMap& map, RoomCoordinate coordinate) noexcept {
    if (coordinate.x >= room_columns || coordinate.y >= room_rows) return &missing_room();
    const auto index = map.room_index[coordinate.y][coordinate.x];
    return index < 0 ? &missing_room() : &map.rooms[index];
}
std::uint8_t graphics_flag_edges(AwGeometryState* state, RoomCoordinate room,
    std::int32_t x, std::int32_t y, std::int32_t layer) {
    const AwSpriteAtlasEntry* atlas;
    std::memcpy(&atlas, reinterpret_cast<unsigned char*>(state) + 0x89d068, sizeof(atlas));
    return tile_flag_edges(atlas, *room_at(selected_world(state), room), x, y, layer, 0x14f);
}
std::uint8_t graphics_matching_edges(AwGeometryState* state, RoomCoordinate room,
    std::int32_t x, std::int32_t y, std::int32_t layer) {
    return tile_matching_edges(*room_at(selected_world(state), room), x, y, layer);
}

template <class T> T read(const void *p, std::ptrdiff_t o) {
  T v;
  std::memcpy(&v, static_cast<const std::byte *>(p) + o, sizeof v);
  return v;
}
bool equipment_unlocked(const void* save,unsigned index) {return ((read<std::uint16_t>(save,0x1dc)>>(index&31))&1)!=0;}
std::uint32_t hud_flag_count(std::uint16_t flags) {return std::popcount(flags);}
std::int32_t add(std::int32_t a, std::int32_t b) {
  return std::bit_cast<std::int32_t>(std::uint32_t(a) + std::uint32_t(b));
}
std::int16_t short_value(std::int32_t v) {
  return std::bit_cast<std::int16_t>(std::uint16_t(v));
}
std::int32_t truncate(float v) {
  return v >= -2147483648.0f && v < 2147483648.0f
             ? std::int32_t(v)
             : std::numeric_limits<std::int32_t>::min();
}
} // namespace
void draw_tile_detail(const TileDetailServices &c, std::int32_t x,
                      std::int32_t y, std::uint16_t room, std::int32_t tx,
                      std::int32_t ty, std::int32_t layer,
                      std::uint32_t encoded, const void *gameplay,
                      const void *save, bool normal_maps) {
  auto geometry = [&]() { return c.current_geometry(c.user); };
  auto scene = [&]() { return c.current_scene(c.user); };
  auto atlas = [&](AwGeometryState *g) {
    return read<const AwSpriteAtlasEntry *>(g, 0x89d068);
  };
  const auto id = std::uint16_t(encoded);
  const auto flags = std::uint8_t(encoded >> 24);
  const std::uint8_t fx = flags & 1, fy = (flags >> 1) & 1,
                     rotation = (flags >> 2) & 3;
  const auto *entry = aw_atlas_entry(atlas(geometry()), id);
  auto push_bin = [&](std::int32_t bin) {
    aw_render_bin_push(geometry(), bin);
  };
  auto set_bin = [&](std::int32_t bin) { aw_render_bin_set(geometry(), bin); };
  auto pop_bin = [&]() { aw_render_bin_pop(geometry()); };
  auto push_attribute = [&](std::uint32_t a) {
    aw_render_attribute_push(geometry(), std::bit_cast<std::int32_t>(a));
  };
  auto pop_attribute = [&]() { aw_render_attribute_pop(geometry()); };
  auto tile = [&](std::uint16_t tile_id, std::int32_t frame, std::uint8_t a,
                  std::uint8_t b, std::uint8_t r) {
    auto *g = geometry();
    aw_atlas_draw_tile(g, atlas(g), tile_id, x, y, frame, a, b, r);
  };
  auto quad = [&](std::int32_t w, std::int32_t h, std::int32_t u,
                  std::int32_t v, std::int32_t du, std::int32_t dv) {
    graphics_integer_quad(geometry(), x, y, w, h, u, v, du, dv, rotation);
  };
  auto light = [&](std::uint32_t color, std::int32_t radius) {
    auto *root = scene();
    auto &q = *reinterpret_cast<LightQueues *>(static_cast<std::byte *>(root) +
                                               0x3e58c8);
    if (q.priority_count <= 15)
      queue_light(q, add(x, 4), add(y, 4), color, radius, 1,
                  aw_render_offset_get(geometry()));
  };
  if (id == 0x1cf) {
    push_bin(2);
    tile(id, 0, fx, fy, rotation);
    auto copy = read<AwSpriteAtlasEntry>(entry, 0);
    copy.y = short_value(std::int32_t(copy.y) + 32);
    if (normal_maps) {set_bin(4);
    aw_atlas_draw_rect(geometry(), x, y,
                       reinterpret_cast<const AwAtlasRect *>(&copy));}
    if (c.interaction_prompt_6d1d0(c.user) &&
        read<std::uint16_t>(save, 0x1ea) == 9 && equipment_unlocked(save, 9) &&
        !(read<std::uint8_t>(scene(), 0xa84b4) & 1)) {
      set_bin(7);
      push_attribute(0xff0000ffu);
      emit_rectangle(*geometry(), {add(x, 3), add(y, 3)}, {2, 2});
      aw_render_attribute_set(geometry(), -1);
      emit_rectangle(*geometry(), {add(x, 5), add(y, 2)}, {1, 1});
      pop_attribute();
    }
    pop_bin();
    return;
  }
  if (std::uint16_t(id - 6) < 4) {
    auto *g = geometry();
    draw_encoded_atlas_tile(g, atlas(g), x, y, encoded, 0);
    const auto tone =
        (read<std::uint32_t>(gameplay, 0xe0ec) >> (id - 6)) & 1 ? 255u : 100u;
    push_attribute(0xff000000u + tone * 0x10000 + (tone << 8 | tone));
    push_bin(27);
    g = geometry();
    draw_encoded_atlas_tile(g, atlas(g), x, y, encoded, 1);
    pop_bin();
    pop_attribute();
    return;
  }
  const auto key = std::uint32_t(std::uint16_t((room << 8) | (room >> 8))) |
                   (std::uint32_t(tx) << 24) |
                   ((std::uint32_t(ty) & 255) << 16) |
                   (std::uint32_t(layer) << 30);
  if (id == 0x7d) {
    const auto *root = scene();
    const auto slot = read<std::uint8_t>(root, 0x40c);
    const auto count = hud_flag_count(
        read<std::uint16_t>(root, 0x5f8 + std::ptrdiff_t(slot) * 0x27010));
    const auto threshold = (encoded >> 16) & 255;
    if (count <= threshold) {
      tile(id, 0, fx, fy, rotation);
      return;
    }
    const auto sample = std::uint32_t(c.random.next(c.random.user));
    const auto frame = 1 + (sample * 0xb6db6db7u + 0x12492492u < 0x24924925u);
    tile(id, frame, fx, fy, rotation);
    light(0xffafafafu, 1);
    return;
  }
  if (id == 0x82 || id == 0x83 || id == 0xae || id == 0xaf) {
    push_bin(17);
    const auto *root = scene();
    std::uint16_t chosen = id;
    for (unsigned i = 0; i < 128; ++i)
      if (read<std::uint32_t>(root, 0xaa898 + i * 4) == key) {
        const auto slot = read<std::uint8_t>(root, 0x40c);
        const auto word = read<std::uint64_t>(
            root, (i < 64 ? 0x588 : 0x590) + std::ptrdiff_t(slot) * 0x27010);
        if ((word >> (i & 63)) & 1)
          chosen = 0x84;
        break;
      }
    tile(chosen, 0, 0, 0, 0);
    pop_bin();
    return;
  }
  if (id == 0xd || id == 0x17) {
    push_bin(14);
    tile(id, 0, fx, fy, rotation);
    pop_bin();
    return;
  }
  if (id == 0x1e) {
    push_bin(14);
    tile(id, 0, read<std::uint8_t>(save, 0x1ed) & 1, 0, 0);
    pop_bin();
    return;
  }
  if (id == 0x17f) {
    push_bin(14);
    const auto *root = scene();
    std::uint16_t chosen = id;
    const auto count = read<std::uint32_t>(root, 0xaaa98);
    if (std::bit_cast<std::int32_t>(count) > 0)
      for (std::uint32_t i = 0; i < count; ++i)
        if (read<std::uint32_t>(root, 0xaaa9c + std::ptrdiff_t(i) * 4) == key) {
          if (i < 64) {
            const auto slot = read<std::uint8_t>(root, 0x40c);
            if ((read<std::uint64_t>(root,
                                     0x598 + std::ptrdiff_t(slot) * 0x27010) >>
                 i) &
                1)
              chosen = 0x84;
          }
          break;
        }
    tile(chosen, 0, 0, 0, 0);
    pop_bin();
    return;
  }
  if (id == 0x16) {
    const auto count = read<std::uint16_t>(save, 0x1aa);
    for (std::uint32_t i = 0; i < count; ++i)
      if (read<std::uint32_t>(save, 0x88 + i * 4) == key) {
        tile(0x19, 0, fx, fy, rotation);
        return;
      }
  }
  const auto entry_flags = read<std::uint16_t>(entry, 8);
  if ((entry_flags & 0x80) || (entry_flags & 0x200)) {
    const auto coordinate =
        RoomCoordinate{std::uint8_t(room), std::uint8_t(room >> 8)};
    const auto edges =
        entry_flags & 0x80
            ? graphics_flag_edges(geometry(), coordinate, tx, ty, layer)
            : graphics_matching_edges(geometry(), coordinate, tx, ty, layer);
    aw_atlas_draw_masked_tile(
        geometry(), x, y, reinterpret_cast<const AwAtlasRect *>(entry), edges);
    if (normal_maps && layer == 1 && (read<std::uint16_t>(entry, 8) & 0x1000)) {
      push_bin(4);
      auto copy = read<AwSpriteAtlasEntry>(entry, 0);
      copy.y = short_value(std::int32_t(copy.y) + 32);
      aw_atlas_draw_masked_tile(geometry(), x, y,
                                reinterpret_cast<const AwAtlasRect *>(&copy),
                                edges);
      pop_bin();
    }
    return;
  }
  if (id >= 0x18a && id <= 0x18c) {
    const auto phase =
        float(ty) +
        float(tx) * std::bit_cast<float>(std::uint32_t{0x3f000000}) +
        float(read<std::int64_t>(scene(), 0x46b5a0)) *
            std::bit_cast<float>(std::uint32_t{0x3c4ccccd});
    const auto pulse = c.sine(c.user, phase);
    const auto tone =
        std::uint32_t(
            truncate(pulse * std::bit_cast<float>(std::uint32_t{0x42ff0000}) +
                     std::bit_cast<float>(std::uint32_t{0x42ff0000}))) &
        255;
    push_attribute(0xff000000u + (tone << 8 | tone) + tone * 0x10000);
    push_bin(layer == 1 ? 7 : 27);
    tile(id, 0, fx, fy, rotation);
    pop_bin();
    pop_attribute();
    return;
  }
  if (id == 0x59 || id == 0xa0 || id == 0x115 || id == 0x162 || id == 0x15a) {
    const auto *root = scene();
    const bool special = read<std::uint8_t>(root, 0x936cd) == 15 &&
                         (read<std::uint8_t>(root, 0x9bfc5) & 2) &&
                         read<std::uint32_t>(root, 0x93720) >= 0x42;
    const auto elapsed =
        std::bit_cast<std::int32_t>(read<std::uint32_t>(root, 0x9360c) -
                                    read<std::uint32_t>(root, 0x936fc));
    if (special || elapsed <= 15) {
      push_bin(2);
      auto *g = geometry();
      const auto *e = aw_atlas_entry(atlas(g), id);
      const std::int32_t w = read<std::int16_t>(e, 4),
                         h = read<std::int16_t>(e, 6);
      const auto v =
          short_value(std::int32_t(read<std::int16_t>(e, 2)) + h * 2);
      const auto uvx = std::int32_t(read<std::int16_t>(e, 0)) + (fx ? w : 0),
                 uvy = std::int32_t(v) + (fy ? h : 0), du = fx ? -w : w,
                 dv = fy ? -h : h;
      quad(w, h, uvx, uvy, du, dv);
      set_bin(16);
      push_attribute(0xc8ff0000u);
      quad(w, h, uvx, uvy, du, dv);
      pop_attribute();
      set_bin(17);
      quad(w, h, uvx,
           std::int32_t(short_value(std::int32_t(v) + h)) + (fy ? h : 0), du,
           dv);
      pop_bin();
      return;
    }
  }
  auto *g = geometry();
  const auto slot = g->unknown[0x89d070 + id];
  const auto *sprite = slot == 255 ? nullptr :
      reinterpret_cast<const AwSprite *>(g->unknown + 0x89e1c8 + std::size_t(slot) * 48);
  const auto current_flags = read<std::uint16_t>(entry, 8);
  if (sprite) {
    if (current_flags & 0x2000)
      push_bin(51);
    else
      aw_render_bin_push_copy(geometry());
    const auto tick = read<std::int32_t>(scene(), 0x9360c) / 5;
    g = geometry();
    aw_sprite_draw_all(g, atlas(g), sprite, tick, -1, float(x), float(y), -1,
                       fx, fy, rotation);
    pop_bin();
    return;
  }
  if (current_flags & (0x400 | 0x2000)) {
    push_bin(current_flags & 0x400 ? (layer == 1 ? 7 : 27) : 51);
    tile(id, 0, fx, fy, rotation);
    pop_bin();
    return;
  }
  tile(id, 0, fx, fy, rotation);
  if (!normal_maps || layer != 1 || !(read<std::uint16_t>(entry, 8) & 0x1000))
    return;
  push_bin(4);
  const std::int32_t w = read<std::int16_t>(entry, 4),
                     h = read<std::int16_t>(entry, 6);
  const auto base_v =
      short_value(std::int32_t(read<std::int16_t>(entry, 2)) + h);
  const auto base_u = read<std::int16_t>(entry, 0);
  const auto u = std::int32_t(base_u) + (fx ? w : 0),
             v = std::int32_t(base_v) + (fy ? h : 0), du = fx ? -w : w,
             dv = fy ? -h : h;
  quad(w, h, u, v, du, dv);
  if (fx) {
    set_bin(5);
    quad(w, h, std::int32_t(base_u) + w, v, -w, dv);
  }
  if (fy) {
    set_bin(6);
    quad(w, h, u, std::int32_t(base_v) + h, du, dv);
  }
  pop_bin();
}
void draw_tile_detail(const TileDetailServices& services,std::int32_t x,
                      std::int32_t y,std::uint16_t room,std::int32_t tx,
                      std::int32_t ty,std::int32_t layer,std::uint32_t encoded,
                      const void* gameplay,const void* save) {
    draw_tile_detail(services,x,y,room,tx,ty,layer,encoded,gameplay,save,true);
}
namespace {
std::uint16_t atlas_flags(const AwGeometryState& geometry, std::uint16_t id) {
    const AwSpriteAtlasEntry* atlas;
    std::memcpy(&atlas, reinterpret_cast<const std::byte*>(&geometry)+0x89d068,
        sizeof atlas);
    std::uint16_t flags;
    std::memcpy(&flags, reinterpret_cast<const std::byte*>(atlas+id)+8,
        sizeof flags);
    return flags;
}
}
void draw_tile_layer(const TileLayerCallbacks& cb, RoomCoordinate room,
    std::int32_t layer, void* context, void* save, std::uint16_t excluded_flags) {
    for (std::int32_t y=0; y<22; ++y) {
        for (std::int32_t x=0; x<40; ++x) {
            const auto tile=std::bit_cast<std::uint32_t>(
                light_room_tile(*cb.geometry(cb.user),room,x,y,layer));
            const LightEnvironment environment{cb.geometry(cb.user),cb.scene(cb.user)};
            if ((light_tile_flags(environment,room,x,y,layer)&excluded_flags)==0)
                cb.draw_tile(cb.user,x*8,y*8,room,x,y,layer,tile,context,save);
        }
    }
    const auto room_y=int(std::bit_cast<std::int8_t>(room.y));
    const auto y=room_y-3;
    const auto quotient_input=y<0 ? room_y+12 : y;
    const auto seam=std::uint16_t((room_y-(quotient_input&0xf0)-3)*256
        +int(room.x)+0x400);
    const auto seam_room=std::bit_cast<RoomCoordinate>(seam);
    for (std::int32_t x=0; x<40; ++x) {
        const auto tile=std::bit_cast<std::uint32_t>(
            light_room_tile(*cb.geometry(cb.user),seam_room,x,0,layer));
        if ((atlas_flags(*cb.geometry(cb.user),std::uint16_t(tile))&excluded_flags)==0)
            cb.draw_tile(cb.user,x*8,176,seam_room,x,0,layer,tile,context,save);
    }
}
} // namespace animalwell
