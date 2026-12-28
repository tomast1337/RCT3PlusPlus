// SPDX-License-Identifier: GPL-3.0-or-later
//
// The numbers the park's wild birds live by (simulation/wild_birds.hpp): how often they come, how many, how fast
// they fly, how long they stay. All of it is data: assets/simulation/wild_life.json, each value with what it does
// and its unit, and a file of the same shape in the user's config folder replaces it. Values the file leaves out
// keep the ones below.
#pragma once

#include "core/types.hpp"
#include "units/units.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace rct3::simulation
{

    struct BirdRates
    {
        // Ducks
        i32 flock_least = 9;                      ///< Ducks in a flock, at least
        i32 flock_most = 17;                      ///< And at most
        units::Seconds flocks_every_least { 45 }; ///< Between one flock of ducks coming in and the next, at least
        units::Seconds flocks_every_most { 90 };  ///< And at most
        i32 flocks_at_once = 12;                  ///< Flocks of ducks at one time, past which no more come by themselves
        units::Distance come_from { 500 };        ///< Flocks come in from this far out on one side of the park's middle, and fly to as far out on the other
        units::Distance come_spread { 250 };      ///< And this far either way across their line
        u8 palette_least = 1;                     ///< The first of the duck picture's colourings a duck wears; up to the last
        units::Pace flight { 3.8f };              ///< Flying
        units::Pace catching_up { 5 };            ///< A duck fallen behind its place in the V flies at
        units::Pace paddle { 1.0f };              ///< A duck swimming
        units::Distance cruise_above { 10 };      ///< Flying over the ground, this far above it
        units::Pace climb { 4 };                  ///< Rising or sinking to the height it flies at
        units::Distance approach { 14 };          ///< This far from where it will land, a bird starts to come down
        units::Distance arrived { 3 };            ///< This near its goal out of the park, a bird is gone
        units::Seconds landing { 1.1f };          ///< Coming down, as long as the landing motion
        units::Seconds taking_off { 1.1f };       ///< Rising, as long as the take-off motion
        units::Distance side { 0.9f };            ///< Between neighbours in the V, sideways
        units::Distance behind { 0.6f };          ///< And behind
        units::Distance in_place { 1 };           ///< This near its place in the V a duck flies in step with its leader
        units::Distance huddle { 2.5f };          ///< How far ducks on the water keep from their leader
        units::Distance wander { 4 };             ///< Farthest a leader paddles at a time
        units::Distance paddled_there { 0.3f };   ///< This near the spot it paddles to, a duck picks the next
        units::Seconds stay_least { 60 };         ///< A flock on the water, at least
        units::Seconds stay_most { 120 };         ///< And at most
        units::Share hop { 0.0f };                ///< Of the flocks that take off from water, those that make for other water
        units::Distance hop_least { 20 };         ///< Other water at least this far from where they were
        i32 tries = 8;                            ///< Spots picked before a bird settles for staying where it is
        i32 water_tries = 400;                    ///< Points tried across the park when a flock looks for water to land on
        // Gulls
        units::Seconds gull_spacing { 180 };    ///< Scales the wait between gulls: this times (gull_wait_least + gull_wait / sqrt(litter + 1))
        f32 gull_wait_least = 0.1f;             ///< The share of gull_spacing a park full of litter still waits
        f32 gull_wait = 4.0f;                   ///< And the share that shrinks as litter grows
        i32 gulls_at_once = 40;                 ///< Gulls at one time, past which no more come by themselves
        f32 litter_sure = 25;                   ///< Pieces of litter that make a gull sure to come down at some
        i32 gull_visits = 10;                   ///< Pieces of litter a gull pecks at before it flies off for good
        units::Share gull_again { 0.6f };       ///< Of the time a gull that pecked at litter makes for another piece
        units::Distance gull_scare { 1.5f };    ///< A guest this near makes a gull on the ground fly off
        units::Seconds gull_stands_least { 6 }; ///< A gull at litter, at least
        units::Seconds gull_stands_most { 15 }; ///< And at most
        units::Distance gull_spread { 3 };      ///< How far apart gulls that come together start
        // Looks
        units::Seconds motion_spread { 0.29f }; ///< One bird's motion runs this far ahead of the one before, so a flock does not flap as one
        units::Seconds peck_seconds { 2 };      ///< A standing gull pecks for this long ...
        units::Seconds peck_cycle { 9 };        ///< ... out of every this long
    };

    /// The rates `json` holds over the defaults; an error when it is not a JSON object or a value is not a number.
    [[nodiscard]] std::expected<BirdRates, std::string> parse_bird_rates(std::string_view json);

    /// The rates built in (assets/simulation/wild_life.json), read once.
    [[nodiscard]] const BirdRates& builtin_bird_rates();

    /// Calls `visit(section, name, value)` for every value of `rates`, `value` an i32*, f32*, u8* or unit pointer.
    template<typename Rates, typename Visit> void each_bird_rate(Rates* rates, Visit visit)
    {
        visit("ducks", "flock_least", &rates->flock_least);
        visit("ducks", "flock_most", &rates->flock_most);
        visit("ducks", "flocks_every_least", &rates->flocks_every_least);
        visit("ducks", "flocks_every_most", &rates->flocks_every_most);
        visit("ducks", "flocks_at_once", &rates->flocks_at_once);
        visit("ducks", "come_from", &rates->come_from);
        visit("ducks", "come_spread", &rates->come_spread);
        visit("ducks", "palette_least", &rates->palette_least);
        visit("ducks", "flight", &rates->flight);
        visit("ducks", "catching_up", &rates->catching_up);
        visit("ducks", "paddle", &rates->paddle);
        visit("ducks", "cruise_above", &rates->cruise_above);
        visit("ducks", "climb", &rates->climb);
        visit("ducks", "approach", &rates->approach);
        visit("ducks", "arrived", &rates->arrived);
        visit("ducks", "landing", &rates->landing);
        visit("ducks", "taking_off", &rates->taking_off);
        visit("ducks", "side", &rates->side);
        visit("ducks", "behind", &rates->behind);
        visit("ducks", "in_place", &rates->in_place);
        visit("ducks", "huddle", &rates->huddle);
        visit("ducks", "wander", &rates->wander);
        visit("ducks", "paddled_there", &rates->paddled_there);
        visit("ducks", "stay_least", &rates->stay_least);
        visit("ducks", "stay_most", &rates->stay_most);
        visit("ducks", "hop", &rates->hop);
        visit("ducks", "hop_least", &rates->hop_least);
        visit("ducks", "tries", &rates->tries);
        visit("ducks", "water_tries", &rates->water_tries);
        visit("gulls", "spacing", &rates->gull_spacing);
        visit("gulls", "wait_least", &rates->gull_wait_least);
        visit("gulls", "wait", &rates->gull_wait);
        visit("gulls", "at_once", &rates->gulls_at_once);
        visit("gulls", "litter_sure", &rates->litter_sure);
        visit("gulls", "visits", &rates->gull_visits);
        visit("gulls", "again", &rates->gull_again);
        visit("gulls", "scare", &rates->gull_scare);
        visit("gulls", "stands_least", &rates->gull_stands_least);
        visit("gulls", "stands_most", &rates->gull_stands_most);
        visit("gulls", "spread", &rates->gull_spread);
        visit("looks", "motion_spread", &rates->motion_spread);
        visit("looks", "peck_seconds", &rates->peck_seconds);
        visit("looks", "peck_cycle", &rates->peck_cycle);
    }

} // namespace rct3::simulation
