// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/animal_walk.hpp"

#include "core/types.hpp"
#include "park/boundary_fence.hpp"
#include "park/water/fill.hpp"

#include <algorithm>
#include <limits>

namespace rct3::park
{

    void animal_walkable(std::vector<bool>* walkable, const save::model::EnclosureMap* map, const save::model::TerrainGrid* grid, const path::SolidTiles* solids, const path::SolidTiles* safari_track, std::span<const save::model::PathTile> paths, std::span<const save::model::WaterBody> water)
    {
        walkable->assign(map->tiles.size(), false);
        for (i32 row = 0; row < map->rows; ++row)
        {
            for (i32 col = 0; col < map->cols; ++col)
            {
                if (!map->at(col, row) || !grid->contains(col, row))
                    continue;
                const save::model::TerrainCell& cell = grid->at(col, row);
                const f32 low = cell.min_height();
                const f32 high = cell.max_height();
                if (!owned_outright(&cell) || high - low > kSteepestWalk.value || water::holds_water(water, { col, row }))
                    continue;
                // What fills some of the room from the ground to the headroom; of the safari track, only what is raised.
                const auto in_the_way = [&](const path::SolidTiles& tiles, f32 lowest_bottom) {
                    const auto found = tiles.tiles.find(static_cast<u32>(row) << 16 | static_cast<u32>(col));
                    return found != tiles.tiles.end() && std::ranges::any_of(found->second, [&](const path::SolidSpan& s) { return (s.room & path::kWholeTile) != 0 && s.low < high + kAnimalHeadroom.value && s.high > low && s.low > lowest_bottom; });
                };
                if (in_the_way(*solids, -std::numeric_limits<f32>::infinity()) || in_the_way(*safari_track, low + kLowTrack.value))
                    continue;
                if (std::ranges::any_of(paths, [&](const save::model::PathTile& p) { return p.col == col && p.row == row && p.kind == save::model::PathKind::Queue; }))
                    continue;
                (*walkable)[static_cast<usize>(row * map->cols + col)] = true;
            }
        }
    }

} // namespace rct3::park
