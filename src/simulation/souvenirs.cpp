// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/souvenirs.hpp"

#include <algorithm>
#include <array>

namespace rct3::simulation
{

    namespace
    {
        constexpr f32 kAdultKeenness = 0.8f;    ///< An adult's, against a child's or teen's
        constexpr units::Share kGlum { 0.6f };  ///< Happiness below which a guest cares less for a souvenir
        constexpr f32 kGlumKeenness = 0.7f;     ///< How much less
        constexpr usize kFewRides = 3;          ///< Rides below which a guest has not yet seen enough to want one
        constexpr f32 kFewRidesKeenness = 0.5f; ///< How much less
        /// With none, one, two, three and four or more souvenirs already.
        constexpr std::array<f32, 5> kHeldKeenness { 1.0f, 0.6f, 0.4f, 0.2f, 0.1f };
        /// The share for buying nothing at a counter: this much, and this much again for each thing on offer.
        constexpr f32 kNothingShare = 0.5f;
    } // namespace

    f32 souvenir_keenness(bool adult, units::Share happiness, usize rides, u8 held)
    {
        return (adult ? kAdultKeenness : 1.0f) * (happiness.value < kGlum.value ? kGlumKeenness : 1.0f) * (rides < kFewRides ? kFewRidesKeenness : 1.0f) * kHeldKeenness[std::min<usize>(held, kHeldKeenness.size() - 1)];
    }

    units::Chance souvenir_chance(f32 keenness, usize souvenirs, usize wares)
    {
        const f32 wanted = keenness * static_cast<f32>(souvenirs);
        return units::Chance { wanted / (wanted + kNothingShare * static_cast<f32>(wares + 1)) };
    }

} // namespace rct3::simulation
