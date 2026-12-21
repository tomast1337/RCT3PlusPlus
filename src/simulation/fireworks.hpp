// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guests watching the park's displays: firework displays, laser shows and fountain shows (displays of water jets).
// Each shot a display fires may catch the eye of a guest walking the paths near it: now and then one stops, and their
// party with them, turns to it and watches. While they watch they count what goes up near them, fireworks, lasers or
// water jets, whichever display fires it. When their display ends they think of what they saw most of, and those in
// a good mood cheer; the show lifts no one's mood by itself, as in the game. A display cut short leaves its watchers
// standing a few seconds, then they walk on let down.
//
// A stage (a show ride) is watched while its performers do their show: guests passing close by stop, and walk on
// when the show ends, cheered and lifted less than its seated audience, by day or night alike. Its reach and lift
// were chosen by eye.
#pragma once

#include "math/glm.hpp"
#include "simulation/components.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <array>
#include <optional>
#include <vector>

namespace rct3::simulation
{

    /// What a display's shot puts up, as its watchers count it.
    enum class ShowSight : u8
    {
        Firework,
        Laser,
        WaterJet,
    };

    /// A shot a display fired this tick.
    struct ShowShot
    {
        glm::vec3 at { 0.0f }; ///< Its launcher
        ShowSight sight = ShowSight::Firework;
        u32 display = 0; ///< By its place in the park's list of displays
    };

    /// The park's displays this tick, in the registry's context while one plays and on the tick one ends.
    struct FireworkShow
    {
        std::vector<u32> playing { }; ///< The displays going on, by their place in the park's list
        std::vector<u32> ended { };   ///< Those that ran to their end this tick
        std::vector<ShowShot> shots { };
    };

    /// Guests no farther than this from a shot, in a straight line, so up as well as across, may stop for it, and
    /// watchers count it.
    inline constexpr units::Distance kShotReach { 70 };
    /// The chance a shot stops a guest within reach, shared out among their party: a party of four is as likely to
    /// stop for it as one guest alone.
    inline constexpr units::Share kShotCatch { 0.1f };
    /// How long a watcher stops at most; longer than any show, so their stop ends with the show, not with this.
    inline constexpr units::Seconds kWatchAtMost { 600 };
    /// Watchers happier than this cheer as their display ends.
    inline constexpr units::Share kCheerAbove { 0.65f };
    /// How long watchers of a display cut short stand on, the least and the most, before walking on let down.
    inline constexpr units::Seconds kLetDownLeast { 6 };
    inline constexpr units::Seconds kLetDownMost { 11 };

    /// A show ride, on the ride's entity: while it runs, its performers put on a show passers-by stop for.
    struct Stage
    {
        glm::vec3 centre { 0.0f }; ///< Where its performers are
    };

    /// Guests no farther than this from a stage, across the ground, stop to watch its show.
    inline constexpr units::Distance kStageReach { 30 };
    /// Happiness a stage's show gives each passer-by who watched it, as it ends: watched for free from outside.
    inline constexpr units::Share kStageLift { 0.05f };

    /// Marks a guest stopped to watch a display or a stage, so its end lets them go.
    struct FireworkWatcher
    {
        u32 display = 0;                 ///< The display watched, by its place in the park's list
        std::array<u16, 3> seen { };     ///< Shots counted, by ShowSight
        entt::entity stage = entt::null; ///< The show ride watched; none for a display
        std::optional<u32> let_down { }; ///< Ticks left standing after their display was cut short
    };

    /// Stops guests near this tick's shots, or near a stage while its show runs, to watch, facing it; counts the
    /// shots watchers see; and lets watchers go once the show they watched is over. Guests already stopped, busy at
    /// an attraction or held are left alone.
    void watch_fireworks(SimWorld* world);

} // namespace rct3::simulation
