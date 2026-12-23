// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the player sets on a photo spot or a loudspeaker from its window: its name, and a speaker's music, how loud
// it plays and whether it plays at all. Each one carries its setup from when it comes into the park, its name the
// kind's own and the lowest number no other of its kind has, as a new ride's is.
#pragma once

#include "core/types.hpp"
#include "save/model/world.hpp"
#include "simulation/components.hpp"
#include "simulation/sim_world.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace rct3::simulation
{

    /// A speaker's volume goes in three steps, quietest 1, as its window's bar does in the game.
    inline constexpr u8 kLoudestSpeaker = 3;

    /// On a photo spot or a loudspeaker: what its window sets.
    struct ItemSetup
    {
        std::string name { };        ///< As the park keeps it: "%ME%" and a number shows the kind's name and that number
        std::string music { };       ///< A speaker's tune, a file of the game's music folder; empty for none
        u8 volume = kLoudestSpeaker; ///< A speaker's, from 1
        bool playing = true;         ///< A speaker's switch
    };

    /// Whether path items of `kind` have a setup.
    [[nodiscard]] constexpr bool set_up(PathItemKind kind) noexcept
    {
        return kind == PathItemKind::PhotoSpot || kind == PathItemKind::Speaker;
    }

    /// The photo spot or speaker standing as the placed object `object`; entt::null for none.
    [[nodiscard]] entt::entity set_up_item(const entt::registry* registry, u64 object);

    /// The name a new path item of `kind` takes: "%ME%" and the lowest number no other of its kind has.
    [[nodiscard]] std::string numbered_item_name(const entt::registry* registry, PathItemKind kind);

    /// Gives each photo spot and speaker of `world` the setup `setups` keeps for its object, its own name kept where
    /// that has none. Returns how many came over. Call after import_sights.
    usize import_item_setups(SimWorld* world, std::span<const save::model::ItemSetupState> setups);

} // namespace rct3::simulation
