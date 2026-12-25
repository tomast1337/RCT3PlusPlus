// SPDX-License-Identifier: GPL-3.0-or-later
//
// What keeps the ground still under the land tools, and what moves with it.
//
// The ground under a flat ride, a stall or anything else whose item says it holds the ground never moves.
// A raised path lets the ground sink under it, but not rise into its deck; a path laid on the ground follows it
// while its tile stays near flat. The ground over a path tunnel or a buried track piece may not come down into
// its room, where it would no longer open round it (path/tunnels.hpp, track/ground.hpp). Items that keep a height of their own (set
// to a fixed height, or raised off the ground) let the ground move until it would rise through the base of
// one of their solid squares. Everything else standing on the ground (trees, rocks, fences, walls, lamps)
// follows it: once the ground under it moved, it is seated again on the ground's new height.
//
// No tool takes a corner past the lowest or the highest ground; a park may hold ground past them, which can
// then only come back.
//
// The tools ask tile by tile, with the tile's corners before and after: a tile refused keeps its corners and
// the rest of the stroke still moves.
#pragma once

#include "core/types.hpp"
#include "park/object/mesh.hpp"
#include "park/path/clearance.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rct3::park::ground
{

    inline constexpr f32 kDeckRoom = 0.25f;    ///< Chosen by eye: kept between the ground and a raised path's underside
    inline constexpr f32 kPavedTilt = 1.5f;    ///< Chosen by eye: how far from flat a tile with a path on the ground may go
    inline constexpr f32 kShapeCost = 25;      ///< Price, in hundredths, of a height unit one corner of one tile moves
    inline constexpr f32 kLowestGround = -75;  ///< No tool digs a corner below this height
    inline constexpr f32 kHighestGround = 150; ///< No tool raises a corner above this height

    /// What the land tools must leave be on each tile, by tile (row << 16 | column), gathered as a stroke starts.
    struct GroundHolds
    {
        std::unordered_set<u32> held;                    ///< Tiles under items that hold the ground
        path::SolidTiles raised;                         ///< Solid squares of items that keep a height of their own
        std::unordered_map<u32, f32> decks;              ///< The lowest underside of the raised paths over a tile
        std::unordered_set<u32> paved;                   ///< Tiles with a path on the ground
        std::unordered_map<u32, std::vector<f32>> roofs; ///< How high the ground over each tunnel or buried piece must stay
        std::vector<usize> followers;                    ///< Items that stand on the ground and follow it, of the objects
    };

    [[nodiscard]] GroundHolds ground_holds(std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid);

    /// Whether the ground of `tile` may not go from corners `was` to `now`.
    [[nodiscard]] bool refuses(const GroundHolds* holds, save::model::Tile tile, std::array<f32, 4> was, std::array<f32, 4> now);

    /// Stops the corners of `grid` at the lowest and highest ground: a corner `was` has past a limit may come back
    /// but not go further. Returns the sum of how far it moved corners back.
    f32 limit_ground(save::model::TerrainGrid* grid, const save::model::TerrainGrid* was);

    /// A tile's ground after a cut or levelling.
    struct GroundCut
    {
        save::model::Tile tile { };
        std::array<f32, 4> corners { };
    };

    /// The tiles a cut or levelling changes: those under what it is for, and those round them it blends in.
    struct GroundCuts
    {
        std::vector<GroundCut> footprint;
        std::vector<GroundCut> rim;
    };

    /// Whether any of `cuts` may not be made: for `holds`, off land the park owns outright, or on a tile holding
    /// water of `bodies` or beside one.
    [[nodiscard]] bool cuts_refused(std::span<const GroundCut> cuts, const save::model::TerrainGrid* grid, const GroundHolds* holds, std::span<const save::model::WaterBody> bodies);

    /// Leaves out of `cuts` those that may not be made (cuts_refused): every one when one of the footprint's may
    /// not, else those of the rim that may not. Whether the footprint's may all be made.
    bool allow_cuts(GroundCuts* cuts, const save::model::TerrainGrid* grid, const GroundHolds* holds, std::span<const save::model::WaterBody> bodies);

    /// What moving the ground to `cuts` costs.
    [[nodiscard]] units::Money cuts_cost(const GroundCuts* cuts, const save::model::TerrainGrid* grid);

    /// Moves the ground to `cuts`.
    void make_cuts(save::model::TerrainGrid* grid, const GroundCuts* cuts);

    /// Seats the followers with a tile from `first` to `last` under them on the ground again; whether there were any.
    bool seat_followers(std::span<save::model::PlacedObject> objects, const GroundHolds* holds, const object::ObjectModels* models, const save::model::TerrainGrid* grid, save::model::Tile first, save::model::Tile last);

} // namespace rct3::park::ground
