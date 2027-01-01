// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on how the park looks: the colours scenery and attractions are painted in, the items a ride's fence
// and doors are shown as, and the picture a billboard shows. All are free, as in the game. Each colour picked is
// final; the palette has no preview.
#pragma once

#include "save/model/rides.hpp"
#include "simulation/actions/world.hpp"

#include <string>

namespace rct3::simulation::actions
{

    /// Paints colour slot `slot` of the placed object saved under `object`.
    struct PaintObject
    {
        u64 object = 0;
        usize slot = 0;
        i32 colour = 0;
    };

    /// The part of an attraction a paint goes on.
    enum class AttractionPart : u8
    {
        Objects,      ///< Every placed object of the ride or stall: its building or track, entrance and exit
        Cars,         ///< A tracked ride's cars
        TunnelLights, ///< The lights in a tracked ride's tunnels, of one colour, `slot` 0
    };

    /// Paints colour slot `slot` of `part` of the ride or stall saved under `attraction`.
    struct PaintAttraction
    {
        save::model::ObjectId attraction = 0;
        usize slot = 0;
        i32 colour = 0;
        AttractionPart part = AttractionPart::Objects;
    };

    /// Gives a ride the fence item `symbol` (none when empty) in `colours`, which stand round it and rail its queues.
    struct SetRideFence
    {
        save::model::ObjectId ride = 0;
        std::string symbol { };
        std::string overlay { };
        save::model::RideColours colours { };
    };

    /// Shows a ride's entrances, or its exits, as the item `symbol`.
    struct SetRideDoors
    {
        save::model::ObjectId ride = 0;
        bool exits = false;
        std::string symbol { };
        std::string overlay { };
    };

    /// Shows the player's picture `picture` (as save::model::AdvertList::pictures names it) on the billboard saved
    /// under `object`.
    struct ShowAdvert
    {
        u64 object = 0;
        std::string picture { };
    };

    [[nodiscard]] Outcome check(const World* world, const PaintObject* action);
    void apply(World* world, const PaintObject* action);
    [[nodiscard]] Outcome check(const World* world, const PaintAttraction* action);
    void apply(World* world, const PaintAttraction* action);
    [[nodiscard]] Outcome check(const World* world, const SetRideFence* action);
    void apply(World* world, const SetRideFence* action);
    [[nodiscard]] Outcome check(const World* world, const SetRideDoors* action);
    void apply(World* world, const SetRideDoors* action);
    [[nodiscard]] Outcome check(const World* world, const ShowAdvert* action);
    void apply(World* world, const ShowAdvert* action);

} // namespace rct3::simulation::actions
