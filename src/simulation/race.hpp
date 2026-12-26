// SPDX-License-Identifier: GPL-3.0-or-later
//
// Races: go-karts and quad bikes in race mode. Every kart of the ride waits loaded in the station, two side by
// side, and all set off together. Each drives as its own driver does, set when the race starts: up to its own top
// speed, speeding up and braking as hard as its own, slowing for corners by its own share. The track is two lanes
// wide: a kart catching a slower one in its lane moves over to pass when the other lane is clear, takes the inside
// of a corner now and then, and changes lanes now and then for no reason. The first kart round the ride's laps wins
// and the race is over: the others come in at their next time round, each to the shorter row of the station's two,
// and once all are in their riders get off together.
//
// A kart is a train of its ride (Coaster), here moved by the race instead of by drive(). Distances are along the
// track, in metres.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "random/generator.hpp"
#include "simulation/coaster.hpp"
#include "simulation/entt.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace rct3::save::model
{
    struct Ride;
}

namespace rct3::simulation
{

    /// Which lane a kart drives in, or is moving to; numbered as a saved park numbers them.
    enum class Lane : u8
    {
        Left = 0,
        Right = 1,
        ToLeft = 2,
        ToRight = 3,
    };

    /// A kart's driver, fixed for a race, and where the kart is across the track.
    struct Racer
    {
        units::Pace top { };
        units::Acceleration speeding { };
        units::Acceleration braking { };
        units::Share lane_changes { };     ///< Chance a second of changing lanes for no reason
        units::Share apex { };             ///< Chance of taking a corner's inside lane
        units::Share corner_slowing { 1 }; ///< Of its top speed, the share it takes corners at
        f32 lane = 0;                      ///< Across the track: 0 the middle of the left lane, 1 of the right
        f32 was_lane = 0;                  ///< Where it was across as the last step began, for drawing between steps
        Lane move = Lane::Left;
        /// Along the track it has still to go before it comes into the station for the last time: to its laps' end,
        /// or once the race is over, to the station.
        units::Distance left { };
        /// In since the race ended: where along the track it parks in the station, in the lane it moves to.
        std::optional<f32> bay { };
        /// Coming in once the race is over, the row it parks in as the park it was loaded from had made up its mind:
        /// Left or Right. None till then, and in a race run here, where it picks the shorter row as it comes in.
        std::optional<Lane> row { };
        bool cornering = false; ///< On a corner, for which it has chosen its line
    };

    /// Where a race has got to.
    enum class RaceStage : u8
    {
        Grid,    ///< Its karts in the station, to set off together once loaded
        Running, ///< Under way, no kart yet round its laps
        Over,    ///< Won: its karts coming in, then standing in the station till they set off again
    };

    /// A race mode ride's race and its karts' drivers.
    struct Race
    {
        RaceStage stage = RaceStage::Grid;
        std::optional<usize> winner { }; ///< Of the ride's trains, the first round
        units::Seconds since_end { };
        u32 laps = 1;
        std::vector<Racer> racers { }; ///< By train
        /// By point of the track: how sharply it turns there, in radians a metre, to its right above 0 and its left
        /// below.
        std::vector<f32> bends { };
        f32 finish = 0; ///< Where the station starts: a kart is round as it comes into it
        units::Distance kart_width { 1.2f };
    };

    /// Between karts standing one behind another in a station, as saved parks have them parked.
    inline constexpr units::Distance kKartGap { 0.32f };
    /// From the middle of a kart track's left lane to the middle of its right, as saved parks have karts parked
    /// beside each other in a station.
    inline constexpr units::Distance kLaneWidth { 1.4f };

    /// The way to the right of `coaster`'s track `d` along it, level, a unit vector: where its right lane is.
    [[nodiscard]] glm::vec3 track_right(const Coaster* coaster, f32 d);

    /// A race for a ride of `karts` (all built alike, at least one), `laps` laps long, not under way: the track's
    /// bends, a driver for each kart in the lane it stands in, those beside each other in turn, and every kart out
    /// coming in at its next time past the finish.
    [[nodiscard]] Race race_of(std::span<const Coaster> karts, u32 laps);

    /// Stands `karts` in the station two by two, from its end back, doors shut and still, in `race`'s lanes.
    void grid_karts(Race* race, std::span<Coaster> karts);

    /// New drivers for `race`'s karts from `dice`, and the race under way: each has its laps to go from where it
    /// stands.
    void start_race(Race* race, std::span<const Coaster> karts, random::RandomState* dice);

    /// Moves kart `k` of `karts` on by `seconds` as its driver drives it, beside and behind the others; true when it
    /// comes into the station, round once more. Parked once home, it no longer runs.
    bool race_on(Race* race, std::span<Coaster> karts, usize k, f32 seconds, random::RandomState* dice);

    /// Where a race's karts and drivers come from.
    enum class RaceFrom : u8
    {
        Save, ///< As the park kept the race, where it kept one for every kart; else as Grid
        Grid, ///< Stood in the station, the race to start once they are loaded
    };

    /// Gives the trains of `ride`'s entity `e` a race while it runs in race mode, from `from`; takes it away in any
    /// other mode.
    void ready_race(entt::registry* r, entt::entity e, const save::model::Ride* ride, RaceFrom from);

    /// Whether every kart of `karts` stands parked in the station, its run over.
    [[nodiscard]] bool all_parked(std::span<const Coaster> karts);

} // namespace rct3::simulation
