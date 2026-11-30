// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions that build attractions and pull them down: a ride placed whole, a stall or a facility set down from the
// build lists, a ride's entrance or exit placed, and an attraction demolished. Each new attraction, and the object
// it stands as, is given an id past every one the park has as the action applies. An item costs what the build
// lists price it at, with the ground levelled under it when it stands on it, and must have room as the placing
// tool shows: on land the park owns, clear of solid items and paths, on water or off it as its kind asks. A ride
// placed whole takes its theme's fence and, for a show ride, its first tricks; it and a stall or facility are
// built closed. Demolishing gives back what the attraction is worth (park/demolish_refund.hpp).
#pragma once

#include "park/ride/placement.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <string>

namespace rct3::simulation::actions
{

    /// Sets down the build lists' ride placed whole, stall or facility `item` of `overlay`, turned `turn` on the
    /// tiles from `col`, `row` its footprint covers, its base at `height`: on the ground levelled for it as
    /// `flatten` says when that is the ground's height there, else over the ground as it is or buried in it.
    struct PlaceAttraction
    {
        std::string item { };
        std::string overlay { };
        i32 col = 0;
        i32 row = 0;
        rct3::park::ModelTurn turn { };
        i32 height = 0;
        rct3::park::ride::Flatten flatten = rct3::park::ride::Flatten::Off;
    };

    /// Places the entrance, or the `exit`, of the ride saved under `ride` at `door`, for nothing: a flat ride's
    /// round its ground, a tracked ride's beside its station `station`. It is the item `symbol` of `overlay`, as a
    /// saved design keeps it, or with none its ride's kind's. One it had there (or, on a ride with one door of that
    /// kind, anywhere) moves.
    struct PlaceRideDoor
    {
        save::model::ObjectId ride = 0;
        rct3::park::ride::DoorSpot door { };
        bool exit = false;
        usize station = 0;
        std::string symbol { };
        std::string overlay { };
    };

    /// Pulls down the ride, or the `stall`, saved under `attraction`: it goes from the park with its doors, track
    /// and platforms, and what it is worth comes back. It stays among the park's rides or stalls, marked.
    struct DemolishAttraction
    {
        save::model::ObjectId attraction = 0;
        bool stall = false;
    };

    [[nodiscard]] Outcome check(const World& world, const PlaceAttraction& action);
    void apply(World& world, const PlaceAttraction& action);
    [[nodiscard]] Outcome check(const World& world, const PlaceRideDoor& action);
    void apply(World& world, const PlaceRideDoor& action);
    [[nodiscard]] Outcome check(const World& world, const DemolishAttraction& action);
    void apply(World& world, const DemolishAttraction& action);

    /// The build lists' item a ride or stall saved as `base` was built from; none when the lists are not read or
    /// hold no such item.
    [[nodiscard]] std::optional<const rct3::park::BuildItem&> built_from(const World& world, const save::model::AttractionCommon& base);

} // namespace rct3::simulation::actions
