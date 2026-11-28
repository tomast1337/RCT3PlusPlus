// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tiles of the enclosures animals may walk on. A tile is out of bounds when the park does not own it outright,
// water stands over it, its corners lie too far apart in height, a queue runs over it, or something solid stands on it
// from the ground to well over an animal's head. A safari ride's track laid low on the ground is driven over and
// walked over alike, so only raised safari track keeps animals off; any other ride's track does. Tiles outside every
// enclosure are never walkable.
#pragma once

#include "core/types.hpp"
#include "park/path/clearance.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <span>
#include <vector>

namespace rct3::park
{

    inline constexpr units::Distance kSteepestWalk { 1.5f };   ///< Most a walkable tile's corners lie apart in height
    inline constexpr units::Distance kAnimalHeadroom { 6.5f }; ///< Kept clear over a walkable tile's highest corner
    inline constexpr units::Distance kLowTrack { 1.2f };       ///< Safari track at most this high over the ground is walked over

    /// Fills `walkable` (by tile of `map`, row by row) with whether animals may walk on each tile, over `grid`, with
    /// `solids` standing about, `safari_track` the solid squares of the safari rides' track, `paths` and the lakes `water`.
    void animal_walkable(std::vector<bool>& walkable, const save::model::EnclosureMap& map, const save::model::TerrainGrid& grid, const path::SolidTiles& solids, const path::SolidTiles& safari_track, std::span<const save::model::PathTile> paths, std::span<const save::model::WaterBody> water);

} // namespace rct3::park
