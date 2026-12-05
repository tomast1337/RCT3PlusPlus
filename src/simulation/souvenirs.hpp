// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Souvenirs: hats, balloons, T-shirts and the like that guests buy at stalls to keep. No guest needs one. A guest
// with cash to spare now and then sets out for a souvenir stall when choosing where to go, and at the counter
// weighs each souvenir on sale against buying nothing. How keen they are on a souvenir falls for an adult, an
// unhappy guest, one who has been on few rides, and the more souvenirs they already have; they buy only one they
// think worth its price.

#include "core/types.hpp"
#include "units/units.hpp"

namespace rct3::simulation
{

    /// The souvenirs a guest has bought in the park.
    struct Souvenirs
    {
        u8 bought = 0;
    };

    /// Most a guest pays for a souvenir whose item does not say what it is worth.
    inline constexpr units::Money kSouvenirWorth { 600 }; ///< Chosen by eye: a little dearer than a meal
    /// Of the keenest guest setting out for a souvenir stall, each time they choose where to go.
    inline constexpr units::Chance kSetOutForSouvenir { 0.02 }; ///< Chosen by eye, as often as for a park map

    /// How keen a guest is on a souvenir, 1 at most: less for an `adult`, for one whose `happiness` is low, for one
    /// who has been on few `rides`, and the more souvenirs they `hold` already.
    [[nodiscard]] f32 souvenir_keenness(bool adult, units::Share happiness, usize rides, u8 held);

    /// Of a guest with `keenness` at a counter offering `wares` things, `souvenirs` of them souvenirs, buying one:
    /// their keenness for each souvenir weighed against a share for buying nothing, which grows with the choice.
    [[nodiscard]] units::Chance souvenir_chance(f32 keenness, usize souvenirs, usize wares);

} // namespace rct3::simulation
