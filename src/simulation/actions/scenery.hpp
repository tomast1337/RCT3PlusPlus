// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the park's scenery: setting items down (one clicked, a run dragged, or a saved structure), moving one,
// pulling items down, and taking back what was just placed. Each new object is given an id past every one the
// park has. What guests use on the paths (bins, benches, signs, sights), flower beds and the walls paths do not
// join across come and go with the objects. Each item costs what its model says, and must have room where it goes:
// the land scenery may stand on, clear of other solid items and of paths, or for a path item a path with that side
// of it free.
#pragma once

#include "park/ride/placement.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace rct3::simulation::actions
{

    /// What the player is told when the park's entrance is among what they delete: it stays.
    inline constexpr std::string_view kParkEntranceStays = "YouMayNotSellParkEntrance";

    /// Sets `objects` down, one clicked or a run dragged, in turn as so many clicks would: each that has room is
    /// paid for on its own, and the run stops where the money does. Refused when none has room or the park cannot
    /// pay for the first. With `flatten` on, the ground under each standing on it is first levelled to its height, as
    /// under a ride (park/ride/placement.hpp), and paid for with it; where that ground may not move it stays as it is.
    struct PlaceScenery
    {
        std::vector<save::model::PlacedObject> objects { };
        rct3::park::ride::Flatten flatten = rct3::park::ride::Flatten::Off;
        std::string picture { }; ///< The player's picture the billboards among `objects` show; empty for none
    };

    /// Builds a saved structure's `pieces` together, paid for all at once, on land the park owns.
    struct PlaceStructure
    {
        std::vector<save::model::PlacedObject> pieces { };
    };

    /// Sets the scenery saved under each of `objects` down again as the `to` of the same place, together and for
    /// nothing, keeping what a bin holds and a sign says. Picked up together, they leave their own room free for
    /// each other.
    struct MoveScenery
    {
        std::vector<u64> objects { };
        std::vector<save::model::PlacedObject> to { };
    };

    /// Pulls down the scenery saved under `objects`, paying what their items say that costs; those gone already are
    /// passed over.
    struct RemoveScenery
    {
        std::vector<u64> objects { };
    };

    /// Takes back scenery just placed, what each cost given back for every one of `objects` still standing.
    struct TakeBackScenery
    {
        std::vector<u64> objects { };
    };

    [[nodiscard]] Outcome check(const World* world, const PlaceScenery* action);
    void apply(World* world, const PlaceScenery* action);
    [[nodiscard]] Outcome check(const World* world, const PlaceStructure* action);
    void apply(World* world, const PlaceStructure* action);
    [[nodiscard]] Outcome check(const World* world, const MoveScenery* action);
    void apply(World* world, const MoveScenery* action);
    [[nodiscard]] Outcome check(const World* world, const RemoveScenery* action);
    void apply(World* world, const RemoveScenery* action);
    [[nodiscard]] Outcome check(const World* world, const TakeBackScenery* action);
    void apply(World* world, const TakeBackScenery* action);

} // namespace rct3::simulation::actions
