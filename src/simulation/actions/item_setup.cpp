// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/item_setup.hpp"

#include <algorithm>

namespace rct3::simulation::actions
{

    Outcome check(const World* world, const SetUpItem* action)
    {
        if (set_up_item(&world->sim.registry, action->object) == entt::null)
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const SetUpItem* action)
    {
        ItemSetup& setup = world->sim.registry.get<ItemSetup>(set_up_item(&world->sim.registry, action->object));
        setup = ItemSetup { .name = action->setup.name.empty() ? setup.name : action->setup.name, .music = action->setup.music, .volume = std::clamp<u8>(action->setup.volume, 1, kLoudestSpeaker), .playing = action->setup.playing };
    }

} // namespace rct3::simulation::actions
