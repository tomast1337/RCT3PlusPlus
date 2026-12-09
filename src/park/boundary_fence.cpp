// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/boundary_fence.hpp"

#include "core/types.hpp"
#include "park/ground/queues.hpp"
#include "park/queue_fences.hpp"

#include <cstdint>
#include <unordered_set>

namespace rct3::park
{

    bool owned_outright(const save::model::TerrainCell* cell) noexcept
    {
        return cell->has(save::model::TileFlag::Owned) && !cell->has(save::model::TileFlag::RightsOnly);
    }

    glm::vec2 panel_lean(const save::model::TerrainGrid* grid, const save::model::PlacedObject* panel)
    {
        for (const Side side : ground::kSidesFromRowBefore)
            if (edge_turns(side) == ModelTurn::from(panel->rotation))
                return edge_lean(grid, { panel->col, panel->row }, side);
        return { };
    }

    BoundaryFence boundary_fence(std::string_view symbol, std::string_view overlay, const save::model::TerrainGrid* grid, std::span<const save::model::PathTile> paths, u64 last_id)
    {
        BoundaryFence out;
        if (symbol.empty())
            return out;
        const auto key = [&](i32 col, i32 row) { return static_cast<i64>(row) * grid->width + col; };
        std::unordered_set<i64> path_tiles;
        for (const save::model::PathTile& p : paths)
            path_tiles.insert(key(p.col, p.row));
        const auto owned = [&](i32 col, i32 row) { return grid->contains(col, row) && owned_outright(&grid->at(col, row)); };
        const auto has_path = [&](i32 col, i32 row) { return grid->contains(col, row) && path_tiles.contains(key(col, row)); };
        for (i32 row = 0; row < grid->height; ++row)
        {
            for (i32 col = 0; col < grid->width; ++col)
            {
                if (!owned(col, row))
                    continue;
                for (const Side side : ground::kSidesFromRowBefore)
                {
                    const auto [dc, dr] = side.step();
                    if (owned(col + dc, row + dr) || (has_path(col, row) && has_path(col + dc, row + dr)))
                        continue;
                    save::model::PlacedObject& o = out.pieces.emplace_back();
                    o.id = ++last_id;
                    o.owner_ref = o.id;
                    o.fixture = true;
                    o.symbol = std::string(symbol);
                    o.overlay = std::string(overlay);
                    o.col = col;
                    o.row = row;
                    o.rotation = edge_turns(side).value;
                    if (const glm::vec2 lean = panel_lean(grid, &o); lean != glm::vec2(0.0f))
                        out.leans.emplace(o.id, lean);
                }
            }
        }
        return out;
    }

} // namespace rct3::park
