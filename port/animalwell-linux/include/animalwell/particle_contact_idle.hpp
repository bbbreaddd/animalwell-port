#pragma once
#include "animalwell/particle_contact.hpp"

namespace animalwell {
// Skip stationary +0 records at the pure room/tile-query boundary.
// Preserve both substeps and collision responses for all other records.
void update_particle_contacts_static(ParticleContactState&,
                                     const ParticleContactCallbacks&);
}
