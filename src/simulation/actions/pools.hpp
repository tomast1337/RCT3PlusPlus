// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on the swimming pools (park/pools/pools.hpp): laying squares as the pool tool's drag and its paths page
// do, taking them up, putting in extras and changing rooms, selling a whole complex, and a complex's settings as
// its changing room's window changes them. Squares cost what the pool type's price list says and are paid back by
// it; an extra costs what its item says. Squares laid dig the ground down to their floors, and those taken up put
// it back as it was. A changing room is named by its tile, which no other room has.
#pragma once

#include "park/pools/pools.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <optional>
#include <string>
#include <vector>

namespace rct3::simulation::actions
{

    /// Lays `squares` together, each over what was where it goes, all paid for at once. Refused unless every tile
    /// from `from` to `to`, the area the player marked, is land the park owns outright, or for a high diving board
    /// that faces no water beside it at its level or below.
    struct LayPool
    {
        enum class By : u8
        {
            Drag,  ///< The pool tool's drag, from `from` to `to`
            Trail, ///< The paths page's controls, the trail's next piece
        };
        std::vector<rct3::park::pools::PoolSquare> squares { };
        save::model::Tile from { };
        save::model::Tile to { };
        By by = By::Drag;
    };

    /// Takes up the squares from `from` to `to`, the extras on them and the changing rooms opening on them, paid
    /// back; with `level`, of squares stacked on a tile only the one nearest it. Refused where there are none.
    struct TakeUpPool
    {
        save::model::Tile from { };
        save::model::Tile to { };
        std::optional<i32> level { };
    };

    /// Puts the pool extra or changing room `symbol` of `overlay` on `at`, against its side `side`, where it fits:
    /// an extra paid for, a room for nothing on land the park owns outright.
    struct PutPoolExtra
    {
        std::string symbol { };
        std::string overlay { };
        save::model::Tile at { };
        rct3::park::Side side { };
    };

    /// Takes the changing room at `room` away, for nothing.
    struct RemovePoolRoom
    {
        save::model::Tile room { };
    };

    /// Sells the pool complex the changing room at `room` opens on: its squares, extras and rooms, paid back as
    /// taking them up is.
    struct SellPoolComplex
    {
        save::model::Tile room { };
    };

    enum class PoolEdit : u8
    {
        Ticket,     ///< The complex's ticket price to `value`, in hundredths
        Fluid,      ///< Its cleaning fluid to `value`, 0 to 2
        WaveHeight, ///< Its waves' height to `value`
        WaveLength, ///< Their length to `value`, the longest kMostWaveFrequency
        WaveOn,     ///< The wave machines running for `value` seconds
        WaveEvery,  ///< Every `value` minutes
        Name,       ///< The complex named `text`; a blank name keeps the old one
        Open,       ///< The complex opened, `value` one, or closed
        Mechanic,   ///< A mechanic called to the room itself
        Inspection, ///< The room inspected every kInspectionSeconds[`value`]
    };

    /// Changes the complex the changing room at `room` opens on, all its rooms alike, or for a mechanic and
    /// inspections that room alone.
    struct ChangePoolComplex
    {
        save::model::Tile room { };
        PoolEdit edit = PoolEdit::Ticket;
        i64 value = 0;
        std::string text { };
    };

    [[nodiscard]] Outcome check(const World& world, const LayPool& action);
    void apply(World& world, const LayPool& action);
    [[nodiscard]] Outcome check(const World& world, const TakeUpPool& action);
    void apply(World& world, const TakeUpPool& action);
    [[nodiscard]] Outcome check(const World& world, const PutPoolExtra& action);
    void apply(World& world, const PutPoolExtra& action);
    [[nodiscard]] Outcome check(const World& world, const RemovePoolRoom& action);
    void apply(World& world, const RemovePoolRoom& action);
    [[nodiscard]] Outcome check(const World& world, const SellPoolComplex& action);
    void apply(World& world, const SellPoolComplex& action);
    [[nodiscard]] Outcome check(const World& world, const ChangePoolComplex& action);
    void apply(World& world, const ChangePoolComplex& action);

} // namespace rct3::simulation::actions
