// SPDX-License-Identifier: GPL-3.0-or-later
//
// Joining queues to rides. A queue tile laid behind a ride's entrance, on the tile beyond it away from the ride,
// joins the line of that entrance's station, at the entrance's height: its end side turns to face the entrance and
// every tile of the queue behind it takes the station's line, which is made when the station has none yet. A queue laid towards the entrance flows the other way
// until it gets there, so the tiles behind are turned round to lead to it. A queue laid on from the open end of a
// line joins that line the same way. A line's railings are its ride's fence, in the ride's fence colours.
//
// Two queue tiles are linked when one's end side meets the other's start side at the same height. A queue's
// open start side turns to a path beside it, so the line bends to meet the path as it is laid.
#pragma once

#include "core/types.hpp"
#include "park/footpath_builder.hpp"
#include "park/turns.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace rct3::park
{

    /// The railing a queue of no ride yet has: the one most queues in the parks seen use, and its overlay.
    inline constexpr std::string_view kPlainQueueRailing = "Van_Scaffold2";
    inline constexpr std::string_view kPlainQueueRailingOverlay = "Style\\Vanilla\\style";

    /// A station entrance beside a tile.
    struct EntranceBeside
    {
        save::model::RideIndex ride { };
        usize station = 0; ///< Of the ride's stations
        Side side;         ///< Heading from the tile to the entrance
        friend bool operator==(const EntranceBeside&, const EntranceBeside&) = default;
    };

    /// How far apart in height a queue tile and an entrance may be and still join, in world units.
    inline constexpr i32 kEntranceReach = 1;

    /// The entrance whose back faces `tile` (the tile beyond it, away from its ride) and whose height is within
    /// kEntranceReach of `height`, if any; any height when `height` is empty.
    [[nodiscard]] std::optional<EntranceBeside> entrance_beside(const save::model::RideModel& rides, save::model::Tile tile, std::optional<i32> height);

    /// The queue tiles linked behind `paths[tile]` (following end sides), nearest first, not counting itself.
    [[nodiscard]] std::vector<usize> tiles_behind(std::span<const save::model::PathTile> paths, const save::model::TerrainGrid& grid, usize tile);

    /// Turns the start side of queue tile `paths[tile]` towards a path (not a queue) beside it, when nothing meets
    /// that side yet and the path's edge meets the tile's there; the side guests come in by then opens onto the
    /// path. Returns whether it turned.
    bool turn_to_path(std::vector<save::model::PathTile>& paths, const save::model::TerrainGrid& grid, usize tile);

    /// Joins queue tile `paths[tile]` to `entrance`, giving the station a line with id `new_line` when it has
    /// none, and rails the line with the ride's fence. Returns the line's id.
    u64 join_entrance(save::model::RideModel& rides, std::vector<save::model::PathTile>& paths, const save::model::TerrainGrid& grid, usize tile, const EntranceBeside& entrance, u64 new_line);

    /// Joins queue tile `paths[tile]` to the line whose open start side faces it from a tile beside, as it joins an
    /// entrance: it leads into that line's head, and the tiles behind it follow. Returns the line's id, nothing
    /// when no line's head is beside it.
    std::optional<u64> join_line(save::model::RideModel& rides, std::vector<save::model::PathTile>& paths, const save::model::TerrainGrid& grid, usize tile);

    /// Joins a queue already laid behind the entrance of station `station` of ride `ride`, as one laid there after
    /// would join: the queue tile behind it, meeting it within kEntranceReach and on no line yet, joins the
    /// station's line (made with id `new_line` when it has none), and the tiles laid on from it follow. Returns the
    /// line's id, nothing when no such queue is there.
    std::optional<u64> join_queue_behind(save::model::RideModel& rides, std::vector<save::model::PathTile>& paths, const save::model::TerrainGrid& grid, save::model::RideIndex ride, usize station, u64 new_line);

    /// What laying the last of the paths joined: the entrance and the line a queue joined, and the queue tiles whose
    /// open end turned to a path.
    struct LaidJoin
    {
        std::optional<EntranceBeside> entrance { };
        std::optional<u64> line { };
        std::vector<usize> turned { }; ///< Of the paths
    };

    /// Joins `paths.back()`, the piece `piece` just laid: a queue to the entrance it is behind, at its height,
    /// giving the station line `new_line` when it has none, or to the line whose head it meets. Then a queue's
    /// open end bends to a path beside it: the queue just laid, or those beside the path just laid.
    LaidJoin join_laid(save::model::RideModel& rides, std::vector<save::model::PathTile>& paths, const save::model::TerrainGrid& grid, const NextPiece& piece, u64 new_line);

} // namespace rct3::park
