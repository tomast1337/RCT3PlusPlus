// SPDX-License-Identifier: GPL-3.0-or-later
//
// How track meets the ground. Each solid square of a piece, with the riders' room past it (path/clearance.hpp),
// either stands wholly over its tile's ground, lies under at least kGroundCover of it all round, as in a
// tunnel, or passes into it. Where it passes into it,
// the tile's ground is cut down to the square's floor: sharply, the tile's own corners only, so the trench round
// the piece has walls; smoothly, also the corners of the tiles round it that meet the cut, so they slope down to
// it. Cutting leaves the ground as it is when the piece is taken away again.
//
// A piece in a tunnel hollows the ground round each of its squares, up to the square's top, as a tunnel path
// does (path/tunnels.hpp): it opens where the ground beside it lies lower, as at a cut or a cliff, and is
// lined. A ride, stall or ride door buried the same way hollows a cave round it alike. Nothing in a park's file
// marks such a piece, so saved parks' tunnels and caves are found the same way.
//
// A cut may not reach what the land tools may not move (ground/holds.hpp), land the park does not own
// outright, or a tile holding water or beside one that does: then the piece may not stand. A tile round it that
// may not move is left as it is.
#pragma once

#include "core/types.hpp"
#include "park/ground/holds.hpp"
#include "park/object/mesh.hpp"
#include "park/terrain_mesh.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <span>
#include <vector>

namespace rct3::park::track
{

    /// Ground over a solid square's top, in world units, that leaves it wholly under the ground, as a tunnel.
    inline constexpr f32 kGroundCover = 1; ///< Chosen by eye: a unit of ground holds over a coaster's cars

    /// Units of height over the ground, summed over a piece's solid squares, that cost its ride's whole height rate.
    inline constexpr f32 kHeightPerRate = 4;

    /// What track piece `piece` (its model loaded) costs to lay where it stands, priced `ground_cost` by its file,
    /// on a ride whose kind charges `height_rate` (TrackRules::height_rate) for height. Each solid square adds the
    /// height of its floor over its tile's ground, the mean of the tile's corners down to a whole unit; a square in
    /// the ground adds nothing. The sum costs the rate for every kHeightPerRate units, to the nearest hundredth. On
    /// the ground, on water (a piece that stands only on water) or on a ride whose rate is nothing, it costs its
    /// file's price.
    [[nodiscard]] units::Money raised_cost(units::Money ground_cost, units::Money height_rate, const save::model::PlacedObject* piece, const object::ObjectModels* models, const save::model::TerrainGrid* grid);

    /// Whether track piece `piece` (its model loaded) stands too high for a ride whose track may stand at most
    /// `most_height` units over the ground: some solid square's floor more than that over the highest corner of its
    /// tile's ground. A piece that stands only on water floats there, never too high.
    /// shortcut: over a lake the lake's floor counts, not its surface, upgrade if pieces over deep water are refused
    /// where they should not be.
    [[nodiscard]] bool over_height_limit(const save::model::PlacedObject* piece, u32 most_height, const object::ObjectModels* models, const save::model::TerrainGrid* grid);

    /// The cuts the solid squares of `items` (their models loaded) make in the ground, a tile at a time: the
    /// tiles they pass into, and when `smooth` the tiles round those sloped down to meet them.
    [[nodiscard]] ground::GroundCuts ground_cuts(std::span<const save::model::PlacedObject> items, const object::ObjectModels* models, const save::model::TerrainGrid* grid, bool smooth);

    /// Whether the ground `pieces` (their models loaded) pass into may not be cut (ground::cuts_refused), with
    /// `objects` and `paths` standing in the park and `bodies` its water.
    [[nodiscard]] bool cut_refused(std::span<const save::model::PlacedObject> pieces, std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid, std::span<const save::model::WaterBody> bodies);

    /// The hollows of the pieces of track, rides, stalls and ride doors among `objects` (their models loaded)
    /// that lie under the ground.
    [[nodiscard]] std::vector<GroundOpening> buried_hollows(std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid);

    /// Whether `objects` lie wholly under the ground: each tile they fill with its ground at least kGroundCover over
    /// their top there, so that each hollows a cave (buried_hollows).
    [[nodiscard]] bool lies_buried(std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid);

} // namespace rct3::park::track
