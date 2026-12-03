// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/souvenirs.hpp"

#include "simulation/tuning.hpp"

namespace rct3::simulation
{

    bool wants_souvenir(random::RandomState& dice, units::Chance chance, units::Money cash, u8 held)
    {
        return cash.value >= kTuning.facilities.low_cash.value && random::chance(dice, chance.value / (1 + held));
    }

} // namespace rct3::simulation
