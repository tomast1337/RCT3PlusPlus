// SPDX-License-Identifier: GPL-3.0-or-later
//
// Setting up a photo spot or a loudspeaker from its window: free, as in the game.
#pragma once

#include "simulation/actions/world.hpp"
#include "simulation/item_setup.hpp"

namespace rct3::simulation::actions
{

    /// Gives the photo spot or loudspeaker standing as `object` the setup `setup`; an empty name keeps its own, and
    /// the volume is kept within its steps.
    struct SetUpItem
    {
        u64 object = 0;
        ItemSetup setup { };
    };

    [[nodiscard]] Outcome check(const World* world, const SetUpItem* action);
    void apply(World* world, const SetUpItem* action);

} // namespace rct3::simulation::actions
