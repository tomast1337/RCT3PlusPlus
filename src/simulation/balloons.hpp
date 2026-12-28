// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Balloons: a guest who buys one at a stall holds it on a string. Now and then a guest lets theirs go: it floats
// up, drifting off to one side and swaying on its string, till it is too high to see. The player can click a
// loose balloon to pop it, and the guests near it turn to look.
//
// Every value here is data: assets/simulation/balloons.json, which a file of the same shape in the user's config
// folder replaces value by value.

#include "core/types.hpp"
#include "profiling/profiler.hpp"
#include "simulation/entt.hpp"
#include "units/units.hpp"

#include <expected>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace rct3::simulation
{

    struct SimWorld;

    /// The balloon a guest holds.
    struct Balloon
    {
        std::string symbol { }; ///< Of its item, as `Balloon:cid`
        u8 colour = 0;          ///< Its first colour, as the stall that sold it set it
    };

    /// A balloon let go of, floating up, beside its Pose.
    struct LooseBalloon
    {
        std::string symbol { };
        u8 colour = 0;
        glm::vec2 drift { 0.0f }; ///< Its way across, in metres a second
        units::Distance from { }; ///< The height it was let go at
        units::Seconds age { };
    };

    struct BalloonTuning
    {
        units::Frequency letting_go { }; ///< Of a guest walking with a balloon, letting it go
        units::Distance hand { };        ///< Above the ground, where a balloon is let go of
        units::Pace rise { };            ///< A loose balloon goes up at
        units::Pace drift { };           ///< And off to one side at most at
        units::Distance sway { };        ///< On its string, to either side
        units::Seconds sway_time { };    ///< For one sway there and back
        units::Distance gone { };        ///< Above where it was let go, a balloon is out of sight and gone
        units::Distance startled { };    ///< Guests this near a popped balloon turn to look
        units::Seconds look { };         ///< For as long as
    };

    /// `json`, a balloons file, over `base`: each value it gives replaces that of `base`. An error naming the value
    /// when one is not a number, or the file not an object.
    [[nodiscard]] std::expected<BalloonTuning, std::string> parse_balloon_tuning(std::string_view json, const BalloonTuning* base);

    /// The values built in (assets/simulation/balloons.json), read once.
    [[nodiscard]] const BalloonTuning& builtin_balloon_tuning();

    /// `guest` lets their balloon go at `hand` height above where they stand, and it floats off. Returns it; none
    /// when they hold none.
    std::optional<entt::entity> let_balloon_go(SimWorld* world, entt::entity guest);

    /// Pops `balloon`, a loose one: it is gone, and the guests near it turn to look. False, and nothing done, when
    /// it is not a loose balloon.
    bool pop_balloon(SimWorld* world, entt::entity balloon);

    /// One tick: guests walking with a balloon now and then let it go, and loose balloons rise and drift till
    /// they are gone. Times the phase on `phase`.
    void step_balloons(SimWorld* world, std::optional<profiling::Scope>* phase);

    /// Where `balloon` is drawn, `seconds` after the tick began, swaying on its string about its Pose.
    [[nodiscard]] glm::vec3 balloon_place(const SimWorld* world, entt::entity balloon, f32 seconds);

} // namespace rct3::simulation
