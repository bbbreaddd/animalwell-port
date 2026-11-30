#include "animalwell/particle_contact_idle.hpp"
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>

namespace animalwell {
static_assert(offsetof(ParticleContactRecord, velocity) == 8);
static_assert(offsetof(ParticleContactRecord, collisions) == 16);
namespace {
bool idle(const ParticleContactRecord& record) noexcept {
    std::array<std::uint32_t, 4> bits;
    std::memcpy(bits.data(), &record, sizeof(bits));
    return (bits[0] | bits[1] | bits[2] | bits[3]) == 0;
}
float directed(float value, bool negative) noexcept {
    auto bits = std::bit_cast<std::uint32_t>(value);
    bits = negative ? bits | 0x80000000u : bits & 0x7fffffffu;
    return std::bit_cast<float>(bits);
}
}
void update_particle_contacts_static(ParticleContactState& state,
                                     const ParticleContactCallbacks& cb) {
    ++state.ticks;
    for (auto& layer : state.layers) {
        for (auto& record : layer.records) {
            if (idle(record)) continue;
            for (unsigned step = 0; step < 2; ++step) {
                const float dx = record.velocity.x * 0.5f;
                const float dy = record.velocity.y * 0.5f;
                const auto previous = record.position;
                const ParticleContactPoint proposed{dx + previous.x, dy + previous.y};
                record.position = proposed;
                auto hit = record.position;
                const auto room = cb.room(cb.user);
                const auto side = cb.trace(cb.user, room, previous, proposed, hit, 15, 0);
                if (side == 0) continue;
                ++record.collisions;
                switch (side) {
                case 1:
                case 2:
                    record.velocity.x = directed(record.velocity.x, side == 1);
                    record.position.x = (hit.x + hit.x) - record.position.x;
                    break;
                case 4:
                case 8:
                    record.velocity.y = directed(record.velocity.y, side == 4);
                    record.position.y = (hit.y + hit.y) - record.position.y;
                    break;
                default:
                    break;
                }
            }
        }
    }
}
}
