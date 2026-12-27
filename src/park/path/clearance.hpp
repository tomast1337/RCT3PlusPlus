// SPDX-License-Identifier: GPL-3.0-or-later
//
// What stands in a path's way besides other paths. A scenery item says, per square of its footprint, whether
// the square is solid and which levels over the item's base it fills, from its lowest to under its highest; level
// n fills the world unit from n to n + 1 over the base. Track pieces and other supported items also say which
// thirds of the square they fill, across and along. A path piece may not pass through a solid square's levels, and keeps kPathHeadroom clear
// over its top for guests to walk.
//
// Track keeps kRiderRoom more clear past its levels for the riders: over them, or under them for track whose
// cars hang below it. Paths, scenery and the ground keep out of that room; other track does not, so pieces
// stack and cross as closely as their levels allow.
//
// Some items never block: fences, which stand along a tile's edges; path pieces, which paths check among themselves; the support columns, which are
// built again round the paths; the park entrance, which paths run through; and what belongs on or along a path
// (benches, bins, signs, lamps and the like, litter, where guests walk in), by their category or by being
// positioned on a path.
//
// An animal enclosure keeps paths off its tiles: none may run on its ground, and a raised one passes over it only
// high enough to clear its fences and its animals (add_enclosures).
#pragma once

#include "core/types.hpp"
#include "park/footpath_builder.hpp"
#include "park/object/mesh.hpp"
#include "park/turns.hpp"
#include "save/model/world.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace rct3::park::path
{

    /// The room of a tile an item takes, as bits: one per quarter, as save::model::PlacedObject::quadrant counts them,
    /// then one per edge, as the item's quarter turns count them. Items whose rooms share no bit stand side by
    /// side on one tile, as small props in different quarters do, or a wall along an edge over a floor.
    inline constexpr u8 kWholeTile = 0x0F;
    [[nodiscard]] constexpr u8 quarter_room(i32 quadrant) noexcept
    {
        return static_cast<u8>(1U << (quadrant & 3));
    }
    /// The two quarters on the side an item's +X faces after `turn` (see turned_x).
    [[nodiscard]] constexpr u8 half_room(ModelTurn turn) noexcept
    {
        constexpr std::array<u8, 4> kHalves { 0b0101, 0b1100, 0b1010, 0b0011 }; // -X, +Z, +X, -Z
        return kHalves[static_cast<usize>(turn.value & 3)];
    }
    [[nodiscard]] constexpr u8 edge_room(ModelTurn turn) noexcept
    {
        return static_cast<u8>(0x10U << (turn.value & 3));
    }

    /// Room kept clear past a track piece's levels for its riders, in world units: a quarter of a plain piece's
    /// three levels, so paths and scenery keep off the cars and a tunnel's roof clears them.
    inline constexpr f32 kRiderRoom = 0.75f;

    /// Every third of a tile, as bits 3 * row + column in the park's own directions.
    inline constexpr u16 kAllThirds = 0x1FF;

    /// Levels filled on one tile, in world units, the room of the tile they fill and, for items whose squares
    /// say so, which thirds of it.
    struct SolidSpan
    {
        f32 low = 0;
        f32 high = 0;
        u8 room = kWholeTile;
        u16 thirds = kAllThirds;
        f32 below = 0; ///< Room kept clear under `low`, for riders (kRiderRoom)
        f32 above = 0; ///< Over `high`
    };

    /// What fills each tile, by tile (row << 16 | column).
    struct SolidTiles
    {
        using Tiles = std::unordered_map<u32, std::vector<SolidSpan>>;
        Tiles tiles;

        /// The tiles row by row, then by column: the same order on every platform, unlike the map's own, for sums
        /// and first answers that must not change between platforms.
        [[nodiscard]] std::vector<const Tiles::value_type*> in_order() const;
    };

    /// Whether an item of `category` may stand in a path's way.
    [[nodiscard]] bool blocks_paths(u32 category) noexcept;

    /// The solid squares of `objects` that are shown and block paths, by the tile under each.
    [[nodiscard]] SolidTiles solid_tiles(std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid);

    /// Adds to `solids` the deck of each of `paths`, as thin as a sheet at its tile's lowest edge, for what passes
    /// under paths rather than along them, as boats do.
    void add_path_decks(SolidTiles* solids, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid);

    /// Room an enclosure keeps over the highest corner of each of its tiles, in world units: high enough for the
    /// tallest fence and animal, so a raised path over an enclosure passes well clear of them.
    inline constexpr f32 kEnclosureHeadroom = 8;

    /// Adds to `solids` the tiles of the enclosures of `enclosures`, each filled from its lowest corner to
    /// kEnclosureHeadroom over its highest, so paths keep off them.
    void add_enclosures(SolidTiles* solids, const save::model::EnclosureMap* enclosures, const save::model::TerrainGrid* grid);

    /// Whether something in `solids` fills `spot` between `low` and `high` and the headroom over it. What
    /// stands only along the tile's edges never does.
    [[nodiscard]] bool blocked(const SolidTiles* solids, save::model::Tile spot, f32 low, f32 high);

    enum class Clash : u8
    {
        None,
        Solid, ///< A solid item takes some of the same room
        Path,  ///< A path runs through it
    };

    /// What `mine`, the solid squares of an item about to stand, would clash with: the room `solids` take
    /// already, or a path of `paths`. Two items share a tile when they take different quarters or edges of it,
    /// or stand at other heights.
    [[nodiscard]] Clash clash(const SolidTiles* mine, const SolidTiles* solids, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid);

    /// Which of a group of items may not stand, and why.
    struct Refused
    {
        usize item = 0;
        bool unowned = false; ///< Off land the park owns, rather than in something's way
    };

    /// Of `items` (their models loaded) about to stand together, as a saved design's pieces and doors do, the first
    /// that may not: one in the room `solids` take or a path's way, or on a tile the park does not own. Land bought
    /// only to build over will do for what stands wholly above its ground. Nothing when every one may, so the group
    /// is placed whole or not at all.
    [[nodiscard]] std::optional<Refused> first_refused(std::span<const save::model::PlacedObject> items, const object::ObjectModels* models, const SolidTiles* solids, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid);

} // namespace rct3::park::path
