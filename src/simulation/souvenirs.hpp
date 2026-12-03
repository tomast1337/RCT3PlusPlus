// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Souvenirs: hats, balloons, T-shirts and the like that guests buy at stalls to keep. No guest needs one. A guest
// with cash to spare now and then sets out for a souvenir stall when choosing where to go, and one along at such a
// stall with their party may buy one there too; either way the fewer they have already the likelier, and they buy
// only one they think worth its price.

#include "core/types.hpp"
#include "random/generator.hpp"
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
    /// Of a guest with none setting out for a souvenir stall, each time they choose where to go.
    inline constexpr units::Chance kSetOutForSouvenir { 0.02 }; ///< Chosen by eye, as often as for a park map
    /// Of a guest with none, along at a souvenir stall with their party, buying one there.
    inline constexpr units::Chance kSouvenirAlong { 0.3 }; ///< Chosen by eye

    /// Whether a guest with `cash`, who has bought `held` souvenirs, wants one now: at `chance` with none, half as
    /// likely with one, a third with two, and never short of the cash a guest keeps back.
    [[nodiscard]] bool wants_souvenir(random::RandomState& dice, units::Chance chance, units::Money cash, u8 held);

} // namespace rct3::simulation
