// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/queue_lines.hpp"

#include "core/types.hpp"
#include "park/footpath_builder.hpp"
#include "park/ground/paths.hpp"
#include "park/path/decks.hpp"
#include "park/ride/placement.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>

namespace rct3::park
{

    std::optional<EntranceBeside> entrance_beside(const save::model::RideModel* rides, save::model::Tile tile, std::optional<i32> height)
    {
        for (usize r = 0; r < rides->rides.size(); ++r)
        {
            const std::vector<save::model::Station>& stations = rides->rides[r].stations;
            for (usize s = 0; s < stations.size(); ++s)
            {
                const auto& at = stations[s].entrance_spot;
                if (!at || (height && std::abs(at->height - *height) > kEntranceReach))
                    continue;
                const Side back = ride::door_back(&*at);
                if (back.beyond({ at->col, at->row }) == tile)
                    return EntranceBeside { save::model::RideIndex { r }, s, back.opposite() };
            }
        }
        return std::nullopt;
    }

    std::vector<usize> tiles_behind(std::span<const save::model::PathTile> paths, const save::model::TerrainGrid* grid, usize tile)
    {
        std::vector<usize> out;
        usize at = tile;
        while (true)
        {
            const save::model::PathTile& here = paths[at];
            const auto side = path::stored_heading(here.queue->end_direction);
            if (!side)
                return out; // It leads nowhere
            const auto edge = path::edge_height(&here, grid, *side);
            const save::model::Tile next = side->beyond({ here.col, here.row });
            const auto found = std::ranges::find_if(paths, [&](const save::model::PathTile& p) {
                if (!p.queue || p.col != next.col || p.row != next.row || path::stored_heading(p.queue->start_direction) != side->opposite())
                    return false;
                const auto other = path::edge_height(&p, grid, side->opposite());
                return edge && other && std::abs(*edge - *other) <= ground::kPathMeets;
            });
            if (found == paths.end())
                return out;
            const auto index = static_cast<usize>(found - paths.begin());
            if (index == tile || std::ranges::contains(out, index))
                return out; // A loop
            out.push_back(index);
            at = index;
        }
    }

    bool turn_to_path(std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, usize tile)
    {
        save::model::PathTile& here = (*paths)[tile];
        if (!here.queue)
            return false;
        // A tile beside, on `side`, whose edge meets this tile's there.
        const auto meets = [&](Side side, bool any_kind) {
            // A queue has edges only where its line passes: measure as if it came in on `side`.
            save::model::PathTile turned = here;
            turned.queue->start_direction = path::stored_direction(side);
            const auto edge = path::edge_height(&turned, grid, side);
            const save::model::Tile next = side.beyond({ here.col, here.row });
            return edge && std::ranges::any_of(*paths, [&](const save::model::PathTile& p) {
                       if (p.col != next.col || p.row != next.row || (!any_kind && p.queue))
                           return false;
                       const auto other = path::edge_height(&p, grid, side.opposite());
                       return other && std::abs(*edge - *other) <= ground::kPathMeets;
                   });
        };
        const auto start = path::stored_heading(here.queue->start_direction);
        const auto end = path::stored_heading(here.queue->end_direction);
        if (start && meets(*start, true))
            return false;
        for (const Side side : kSides)
        {
            if (side != start && side != end && meets(side, false))
            {
                here.queue->start_direction = path::stored_direction(side);
                return true;
            }
        }
        return false;
    }

    namespace
    {
        /// Makes `paths[tile]` lead out by `side`, turning round the tiles behind it when they led the other way,
        /// and puts it and them on `line`.
        void lead_out(std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, usize tile, Side side, u64 line)
        {
            save::model::PathQueueInfo& here = *(*paths)[tile].queue;
            const u8 toward = path::stored_direction(side);
            std::vector<usize> joined;
            if (here.end_direction != toward)
            {
                // The queue so far flowed away from this tile: turn it round to lead here.
                const std::vector<usize> behind = tiles_behind(*paths, grid, tile);
                for (const usize i : behind)
                    std::swap((*paths)[i].queue->start_direction, (*paths)[i].queue->end_direction);
                here.start_direction = here.end_direction;
                here.end_direction = toward;
                joined = behind;
            }
            // The tiles behind, now leading here, plus any that already did.
            for (const usize i : tiles_behind(*paths, grid, tile))
            {
                if (!std::ranges::contains(joined, i))
                    joined.push_back(i);
            }
            joined.push_back(tile);
            for (const usize i : joined)
                (*paths)[i].queue->queue_line_ref = line;
        }

        /// Counts `line`'s tiles into the stations it leads to, and rails them with their ride's fence and colours.
        void take_ride(save::model::RideModel* rides, std::vector<save::model::PathTile>* paths, u64 line)
        {
            const auto on_line = [&](const save::model::PathTile& p) { return p.queue && p.queue->queue_line_ref == line; };
            for (save::model::Ride& ride : rides->rides)
            {
                for (save::model::Station& station : ride.stations)
                {
                    if (station.queue_line != line)
                        continue;
                    station.queue_tiles = static_cast<i32>(std::ranges::count_if(*paths, on_line));
                    if (ride.fence_symbol.empty())
                        continue;
                    for (save::model::PathTile& p : *paths | std::views::filter(on_line))
                    {
                        p.queue->fence_symbol = ride.fence_symbol;
                        p.queue->fence_overlay = ride.fence_overlay;
                        p.queue->fence_colours = { ride.fence_colours[0], ride.fence_colours[1], ride.fence_colours[2] };
                    }
                }
            }
        }
    } // namespace

    u64 join_entrance(save::model::RideModel* rides, std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, usize tile, EntranceBeside entrance, u64 new_line)
    {
        save::model::Station& station = rides->rides.at(entrance.ride.value).stations.at(entrance.station);
        if (station.queue_line == 0)
            station.queue_line = new_line;
        const u64 line = station.queue_line;
        lead_out(paths, grid, tile, entrance.side, line);
        take_ride(rides, paths, line);
        return line;
    }

    std::optional<u64> join_line(save::model::RideModel* rides, std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, usize tile)
    {
        const save::model::PathTile& here = (*paths)[tile];
        if (!here.queue)
            return std::nullopt;
        for (const Side side : kSides)
        {
            save::model::PathTile turned = here;
            turned.queue->end_direction = path::stored_direction(side);
            const auto edge = path::edge_height(&turned, grid, side);
            const save::model::Tile next = side.beyond({ here.col, here.row });
            const auto head = std::ranges::find_if(*paths, [&](const save::model::PathTile& p) {
                if (!p.queue || p.queue->queue_line_ref == 0 || p.queue->queue_line_ref == here.queue->queue_line_ref || p.col != next.col || p.row != next.row || path::stored_heading(p.queue->start_direction) != side.opposite())
                    return false;
                const auto other = path::edge_height(&p, grid, side.opposite());
                return edge && other && std::abs(*edge - *other) <= ground::kPathMeets;
            });
            if (head == paths->end())
                continue;
            const u64 line = head->queue->queue_line_ref;
            lead_out(paths, grid, tile, side, line);
            take_ride(rides, paths, line);
            return line;
        }
        return std::nullopt;
    }

    std::optional<u64> join_queue_behind(save::model::RideModel* rides, std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, save::model::RideIndex ride, usize station, u64 new_line)
    {
        const std::optional<save::model::PlacementSpot> at = rides->rides.at(ride.value).stations.at(station).entrance_spot;
        if (!at)
            return std::nullopt;
        const Side back = ride::door_back(&*at);
        const save::model::Tile behind = back.beyond({ at->col, at->row });
        const Side toward = back.opposite();
        const auto found = std::ranges::find_if(*paths, [&](const save::model::PathTile& p) {
            if (!p.queue || p.queue->queue_line_ref != 0 || p.col != behind.col || p.row != behind.row)
                return false;
            // A queue has edges only where its line passes: measure as if it came in from the entrance.
            save::model::PathTile turned = p;
            turned.queue->start_direction = path::stored_direction(toward);
            const auto edge = path::edge_height(&turned, grid, toward);
            return edge && std::abs(*edge - static_cast<f32>(at->height)) <= static_cast<f32>(kEntranceReach);
        });
        if (found == paths->end())
            return std::nullopt;
        auto head = static_cast<usize>(found - paths->begin());
        const u64 line = join_entrance(rides, paths, grid, head, EntranceBeside { ride, station, toward }, new_line);
        // The tiles laid on away from the entrance join one by one, as they would have been laid after it.
        for (usize steps = 0; steps < paths->size(); ++steps)
        {
            const auto side = path::stored_heading((*paths)[head].queue->start_direction);
            if (!side)
                break;
            const save::model::Tile next = side->beyond({ (*paths)[head].col, (*paths)[head].row });
            const auto on = std::ranges::find_if(*paths, [&](const save::model::PathTile& p) { return p.queue && p.queue->queue_line_ref == 0 && p.col == next.col && p.row == next.row; });
            if (on == paths->end() || !join_line(rides, paths, grid, static_cast<usize>(on - paths->begin())))
                break;
            head = static_cast<usize>(on - paths->begin());
        }
        return line;
    }

    LaidJoin join_laid(save::model::RideModel* rides, std::vector<save::model::PathTile>* paths, const save::model::TerrainGrid* grid, NextPiece piece, u64 new_line)
    {
        LaidJoin out;
        const save::model::PathTile laid = paths->back();
        const bool queue = laid.kind == save::model::PathKind::Queue;
        if (queue)
        {
            out.entrance = entrance_beside(rides, piece.spot, laid.elevation ? laid.elevation->quantised_height : piece.start);
            out.line = out.entrance ? join_entrance(rides, paths, grid, paths->size() - 1, *out.entrance, new_line) : join_line(rides, paths, grid, paths->size() - 1);
        }
        for (usize i = 0; i < paths->size(); ++i)
        {
            const bool candidate = queue ? i + 1 == paths->size() : (*paths)[i].queue && std::abs((*paths)[i].col - laid.col) + std::abs((*paths)[i].row - laid.row) == 1;
            if (candidate && turn_to_path(paths, grid, i))
                out.turned.push_back(i);
        }
        return out;
    }

} // namespace rct3::park
