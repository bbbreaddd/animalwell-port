#pragma once
#include <array>
#include <cstdint>

namespace animalwell {
struct ParticleContactPoint {
  float x, y;
};
struct ParticleContactRecord {
  ParticleContactPoint position;
  ParticleContactPoint velocity;
  std::uint32_t collisions;
};
struct ParticleContactLayer {
  std::uint32_t unknown;
  std::array<ParticleContactRecord, 500> records;
};
struct ParticleContactState {
  std::uint32_t ticks, unknown;
  std::array<ParticleContactLayer, 3> layers;
};
struct ParticleContactCallbacks {
  void *user;
  std::uint32_t (*room)(void *);
  std::uint8_t (*trace)(void *, std::uint32_t room, ParticleContactPoint from,
                        ParticleContactPoint to, ParticleContactPoint &hit,
                        std::uint32_t mask, std::uint64_t extra);
};

// Performs two half-velocity substeps for every record. Callbacks may mutate
// state; collision responses reread the current velocity, position and count.
void update_particle_contacts(ParticleContactState &,
                              const ParticleContactCallbacks &);
} // namespace animalwell
