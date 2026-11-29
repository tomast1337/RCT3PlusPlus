// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the park's scenery: setting items down (one clicked, a run dragged, or a saved structure), moving one,
// pulling items down, and taking back what was just placed. Each new object is given an id past every one the
// park has. What guests use on the paths (bins, benches, signs, sights), flower beds and the walls paths do not
// join across come and go with the objects.
//
// shortcut: the asker names the price and the ghost alone checks that an item has room where it goes; look both up
// here once the build lists and the paths are in the action world, as a host refereeing a shared park needs.
#pragma once

#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"
#include "units/units.hpp"

#include <string_view>
#include <vector>

namespace rct3::simulation::actions
{

    /// What the player is told when the park's entrance is among what they delete: it stays.
    inline constexpr std::string_view kParkEntranceStays = "YouMayNotSellParkEntrance";

    /// Sets `objects` down as one item each, of one kind, for `each` apiece: one clicked or a run dragged.
    struct PlaceScenery
    {
        std::vector<save::model::PlacedObject> objects { };
        units::Money each { };
    };

    /// Builds a saved structure's `pieces` for `cost` together.
    struct PlaceStructure
    {
        std::vector<save::model::PlacedObject> pieces { };
        units::Money cost { };
    };

    /// Sets the scenery saved under `object` down again as `to`, for nothing, keeping what a bin holds and a sign says.
    struct MoveScenery
    {
        u64 object = 0;
        save::model::PlacedObject to { };
    };

    /// Pulls down the scenery saved under `objects`, paying what their items say that costs; those gone already are
    /// passed over.
    struct RemoveScenery
    {
        std::vector<u64> objects { };
    };

    /// Takes back scenery just placed, `each` given back for every one of `objects` still standing.
    struct TakeBackScenery
    {
        std::vector<u64> objects { };
        units::Money each { };
    };

    [[nodiscard]] Outcome check(const World& world, const PlaceScenery& action);
    void apply(World& world, const PlaceScenery& action);
    [[nodiscard]] Outcome check(const World& world, const PlaceStructure& action);
    void apply(World& world, const PlaceStructure& action);
    [[nodiscard]] Outcome check(const World& world, const MoveScenery& action);
    void apply(World& world, const MoveScenery& action);
    [[nodiscard]] Outcome check(const World& world, const RemoveScenery& action);
    void apply(World& world, const RemoveScenery& action);
    [[nodiscard]] Outcome check(const World& world, const TakeBackScenery& action);
    void apply(World& world, const TakeBackScenery& action);

} // namespace rct3::simulation::actions
