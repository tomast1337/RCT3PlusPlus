// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tracked rides: the kinds of ride built from track sections, such as a coaster or a log flume.
#pragma once

#include "core/types.hpp"
#include "ovl/attraction.hpp"
#include "ovl/overlay.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// How a kind of tracked ride runs unless the player changes it. Speeds are metres a second.
    struct RideOperatingDefaults
    {
        u32 mode = 0;          ///< Operating mode, numbered as the save's ride operating mode
        u32 allowed_modes = 0; ///< Bit (1 << mode) for each mode the player may pick
        f32 station_speed = 0; ///< Trains are sent off a platform at, and brought in to stop at
        /// In the powered launch mode, Newtons each car is held back with as its train comes in to stop faster than the
        /// station's speed: at 0x60, 75000 on reverse coasters.
        f32 launch_station_force = 0;
        /// Over water pieces that push the cars on: the share of the speed a piece pushes up to that a car may go
        /// before the water holds it back, and the share of the push it is held back with. 1 and 1 in files without them.
        f32 water_pace = 1;
        f32 water_hold = 1;
        /// Of a ride whose water flows all along it, the same on every water piece: the speed it pushes each car on up
        /// to, 0 or less for none, the push in Newtons, and what it holds back a car going faster with on level water.
        f32 flow_speed = 0;
        f32 flow_force = 0;
        f32 flow_hold = 0;
        bool flow_alone = false; ///< The ride's flow stands in for its pieces' own pushes
        /// At 0x8C: the share of gravity's pull down a slope its cars feel; 1 on every coaster, less on rides whose cars
        /// mostly drive themselves.
        f32 gravity = 1;
        f32 launch_speed = 0;
        f32 lift_speed = 0;                 ///< Lift chain speed
        f32 brake_speed = 0;                ///< Speed brakes slow trains to
        f32 block_brake_speed = 0;          ///< Speed a train leaves a block brake at
        f32 brake_force = 0;                ///< Newtons each car over a brake is held back with
        f32 block_brake_force = 0;          ///< Newtons each car over a block brake is pushed with while slower than its speed
        std::optional<f32> fixed_speed;     ///< The one speed of rides that never vary it, such as transport rides
        f32 lift_min = 0, lift_max = 0;     ///< Range the player may set the lift speed in
        f32 launch_min = 0, launch_max = 0; ///< Range the player may set the launch speed in
        i32 cost = 0;                       ///< Base build cost, hundredths
        /// At 0xCC: hundredths added to a track piece's price for its height over the ground; 0 on rides whose
        /// track costs the same at any height. The files hold 0 to 700, most coasters 500.
        i32 height_cost = 0;
        /// Names of the "rit" trains the ride may run, the one it starts with first: a count at 0x08 and a
        /// pointer at 0x0C to as many string pointers.
        std::vector<std::string_view> trains;
        /// The station platform type, string at 0x38: an overlay of that name in a folder of tracks/Platforms.
        std::string_view platform;
        /// The "rit" train of the ride's lift car, which carries a train up a lift tower, string at 0x24; empty for
        /// a ride without one.
        std::string_view lift_car;
        f32 lift_car_up = 0;   ///< At 0x28: how fast the lift car climbs its tower
        f32 lift_car_down = 0; ///< At 0x2C: how fast it comes back down, below 0 as it goes down
        /// At 0xB4 and 0xB8: on a tower ridden up and down, how long its car waits at the top before it comes back
        /// down, and how far short of the top of its track the car's front stops there.
        units::Seconds top_wait { };
        units::Distance top_short { };
        /// At 0xBC: the cars run out along one rail of each piece and back along the other, so a track with an end at
        /// each station goes round, out and back, as a chairlift's cable does.
        bool out_and_back = false;
    };

    /// Which piece a piece pattern entry takes, and where. Kinds: 0 any piece of the group `name`
    /// (an empty name meaning pieces of no group), 1 the piece `name`, 2 any piece.
    struct PieceTest
    {
        u8 kind = 2;
        std::string_view name; ///< A group, or a "tks" item
        bool negate = false;   ///< Takes the pieces the kind and name do not
        bool forward = false;  ///< Only a piece laid as drawn
        bool backward = false; ///< Only a piece laid backwards
        bool first = false;    ///< Only the first piece of its track
        bool last = false;     ///< Only the last piece of its track
    };

    /// One piece of a piece pattern: which piece it takes and which it becomes. A `becomes` of kind 2
    /// leaves the piece as it is; one of kind 1 swaps it for that piece, laid as `backward` says.
    struct PatternEntry
    {
        PieceTest when;
        PieceTest becomes;
    };

    /// What building a ride's track must keep to. Version 4 and 5 files only; version 1 rides take these
    /// defaults.
    struct TrackRules
    {
        /// Bits: 0x10 and 0x4000 the ride is never tested (0x10 also rated without a measured lap), 0x200 its track may be in several pieces.
        u32 flags = 0;
        std::optional<u32> min_pieces;  ///< Fewest pieces it opens with
        bool circuit_only = false;      ///< Opens only as a closed circuit
        std::optional<u32> most_trains; ///< Most trains it may run at once; none when the file sets no limit
        /// How many entrances and exits it needs: 0 one per station, 1 any number, 2 exactly one, 3 at
        /// least one, 4 none.
        u32 entrances = 3;
        u32 exits = 3;
        /// Most height units a piece of its track may stand over the ground; none when the file sets no limit.
        std::optional<u32> most_height;
        /// The player sets how far the cars turn on each piece, as on the 4D coasters. Version 4 and 5 files only.
        bool car_rotation = false;
        /// The player sets which way the cars face on each piece, or lets them spin, as on the spinning coaster.
        /// Version 5 files only.
        u32 car_facing = 0;
        /// Runs of pieces swapped for others after every change to the track, so a station's ends or a
        /// waterfall's parts are the right pieces: each pattern takes consecutive pieces, one per entry.
        std::vector<std::vector<PatternEntry>> patterns;
    };

    struct TrackedRide
    {
        /// The fields shared by all attractions: at the start of version 1 items, further on in later ones,
        /// past the list of track sections.
        AttractionInfo info;
        /// "tks" items for the four special track sections of the ride, such as its lift hill and station.
        /// Empty slots are normal. Version 4 and 5 files only.
        std::array<std::string_view, 4> track_sections;
        /// "tks" items of every piece the ride may build, in the item's order. Its track overlay can hold
        /// more, kept for other rides of the same set.
        std::vector<std::string_view> pieces;
        /// "spl" items, version 4 and 5 files only. Version 4 files have three.
        std::array<std::string_view, 4> splines;
        /// Nothing when the item is too short to hold them.
        std::optional<RideOperatingDefaults> operating;
        /// Guests the ride makes room for in the park while it is open and working.
        std::optional<u32> guests;
        TrackRules rules;
    };

    struct TrackedRideItem
    {
        std::string_view name;           ///< Symbol name without the tag
        std::optional<TrackedRide> ride; ///< Nothing when the start of the record does not fit its block
    };

    /// The tag of a tracked ride's symbols and loader.
    inline constexpr std::string_view kTrackedRideTag = "trr";

    /// Tracked rides of one part of an overlay: pointer symbols tagged "trr". The start of each item, its
    /// operating defaults, the guests it makes room for and its track rules are read; the rest of its ride
    /// parameters are not interpreted yet. Views in the result
    /// point into the overlay's bytes.
    [[nodiscard]] std::vector<TrackedRideItem> read_tracked_rides(const Overlay* overlay, const Part* part);

} // namespace rct3::ovl
