// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cars of a crashed train, thrown off the track. Each car flies on from where it left the track, falling and
// tumbling as it goes, in one of two ways. As a body (physics/), it hits the ground and what stands in the park,
// rolls, slides and comes to rest, and blows up once it has lain still a moment or tumbled a while. On the simple
// arc, it bounces off the ground the first time it lands and blows up the next, or as soon as it hits something
// standing in the park, or once it has been flying a while. Blown up, it burns where it lies for a while and is
// then gone.
//
// Kept free of the registry: the ground and what stands on it come in as functions, so it can be tested on
// made-up land. Positions are the park's world x, y (up) and z; units are metres and seconds.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "physics/body.hpp"
#include "physics/world.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>

namespace rct3::simulation
{

    enum class WreckState : u8
    {
        Flying,
        Burning, ///< Blown up, lying where it came down
        Gone,
    };

    /// What became of a wreck over a step, the last thing that did when several did.
    enum class WreckEvent : u8
    {
        None,
        Bounced,
        BlewUp,
        Vanished,
    };

    /// The numbers crashes go by. All of it is data: assets/simulation/coaster_crashes.json, where each has a note
    /// saying what it does and its unit; a player's own copy in their config folder can change any of them.
    struct CrashTuning
    {
        // The wreck.
        units::Seconds burns { };       ///< Blown up, it burns where it lies this long, then is gone
        units::TurnRate tumble { };     ///< On the simple arc, it tumbles at most this fast
        units::Seconds flight_most { }; ///< On the simple arc, it blows up in the air after flying this long
        units::Seconds step { };        ///< On the simple arc, the longest step a flight is worked out in
        f32 bounce_kept = 0;            ///< On the simple arc, of its speed down, the share a bounce sends it back up with
        f32 bounce_skid = 0;            ///< On the simple arc, of its speed across and its tumble, the share a bounce keeps
        i32 landings = 0;               ///< On the simple arc, it blows up the time it comes down this often
        // As a body.
        units::Pace thud { };            ///< It comes into the ground this fast or faster to be heard landing
        units::Seconds settles { };      ///< It blows up once it has lain still this long
        units::Seconds tumbles_most { }; ///< Or once it has tumbled this long, still or not
        f32 body_share = 0;              ///< Its body is this much of its car's shape's size
        units::Distance car_width { };   ///< A car whose shape is not known is taken this wide
        units::Distance car_height { };  ///< And this tall
        units::Mass car_weight { };
        f32 car_grip = 0; ///< Its rub on what it lands on, as a share of its weight
        units::PerSecond car_drag { };
        units::PerSecond water_drag { };
        units::Pace jitter { };            ///< Each car leaves at most this much off the others' way
        units::Distance turn_measured { }; ///< How far along the track a car's turning as it leaves is measured
        units::Distance clear { };         ///< It passes through what stands in the park till this far from the track
        units::Pace clear_slowest { };     ///< Added to its speed when the time to get that far is reckoned
        units::Pace knocks_over { };       ///< Tumbling slower than this, it throws no one it runs into
        units::Distance person_middle { }; ///< A person is struck within this far of their middle, this high up
        // People.
        units::Pace scatter { };         ///< Thrown riders fly at most this much faster or slower than their car, each way
        units::Distance seen { };        ///< Guests this near a crash think it a disaster
        units::Distance blast { };       ///< Guests on foot this near a wreck blowing up are knocked over
        units::Pace blown { };           ///< On the simple arc, a blast throws them outwards at most this fast
        units::Pace lofted { };          ///< And up at most this fast
        f32 blown_least = 0;             ///< And at least this share of those
        units::Impulse blast_push { };   ///< As a body, a blast gives a body at its middle this push
        units::Distance blast_below { }; ///< As a body, the blast's middle is this far under the wreck's
        units::Seconds knocked { };      ///< A person knocked over lies this long, then gets up
        units::Seconds falling { };      ///< The first of that they take falling down
        units::Seconds forgotten { };    ///< After a ride's last crash, the park forgets it
        f32 big_blast_reach = 0;         ///< With the big blasts cheat, the blast reaches this many times as far
        f32 big_blast_push = 0;          ///< And throws this many times as hard
    };

    /// Each of `tuning`'s numbers by its group and name in the data file.
    [[nodiscard]] std::array<std::tuple<std::string_view, std::string_view, std::variant<f32*, i32*>>, 36> crash_tuning_fields(CrashTuning* tuning);

    /// `base` with the numbers `json` sets; an error for a name it does not know or a value that is not a number.
    [[nodiscard]] std::expected<CrashTuning, std::string> parse_crash_tuning(std::string_view json, const CrashTuning* base);

    /// The numbers built in, from the data file shipped with the program; read once.
    [[nodiscard]] const CrashTuning& builtin_crash_tuning();

    struct Wreck
    {
        glm::vec3 at { };
        glm::vec3 from { }; ///< Where it left the track
        glm::vec3 velocity { };
        glm::vec3 spin { };              ///< Its tumble: the axis, as long as the radians a second
        glm::quat turned { 1, 0, 0, 0 }; ///< From how it sat on the track
        i32 landings = 0;                ///< Times it has come down on the ground
        units::Seconds flying { };       ///< Since it was thrown
        units::Seconds burnt { };        ///< Since it blew up
        WreckState state = WreckState::Flying;
        bool ghost = false; ///< Of a test train shown while the track is built: blowing up, it hurts no one
        /// Tumbling as a body, `at`, `velocity` and `turned` following it; none on the simple arc
        std::optional<physics::Body> body { };
        physics::Frame start { };            ///< Where its body was as it left the track
        std::optional<glm::vec3> splash { }; ///< Where its body came down in water, once it has
    };

    /// What a wreck flies through.
    struct WreckSurroundings
    {
        std::function<f32(glm::vec2)> ground { };  ///< The ground's height under a point x, z; flat at 0 when not given
        std::function<bool(glm::vec3)> struck { }; ///< Whether something standing in the park is at a point
        /// What a body meets: the ground's triangles and those of what stands in the park, and water; flat ground at
        /// 0 when no ground is given
        physics::Surroundings bodies { };
    };

    /// Moves `wreck` on by `seconds` through `around`.
    WreckEvent fly(Wreck* wreck, f32 seconds, const WreckSurroundings* around, const CrashTuning* tuning);

    /// Where a car that sat at `place` as it left the track is drawn as `wreck`: `share` of the way from where its
    /// body was before it was last moved on to where it is now. Nowhere once it is gone.
    [[nodiscard]] glm::mat4 wrecked(const Wreck* wreck, const glm::mat4* place, f32 share);

    /// How the ground given by `ground` (see WreckSurroundings) rises at `at`: its rise over run along x and z,
    /// pointing uphill; a cliff on one side of it is left out. Flat when no ground is given.
    [[nodiscard]] glm::vec2 slope(const std::function<f32(glm::vec2)>& ground, glm::vec2 at);

} // namespace rct3::simulation
