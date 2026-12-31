// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// How guests' happiness moves while they walk about, when a party goes home, and when they wish for more rides.
// Each need or feeling takes its own amount at every step of happiness, set by its level, and the amounts add up.
//
// Every value here is data: assets/simulation/guest_moods.json, which a file of the same shape in the user's config
// folder replaces value by value.

#include "core/types.hpp"
#include "units/units.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace rct3::simulation
{

    struct MoodTuning
    {
        units::Seconds step { };        ///< Between two happiness steps; each amount below is taken once a step
        units::Share settling { };      ///< Drift back towards neutral
        units::Share hunger_from { };   ///< Hunger from which `hunger` is lost
        units::Share hunger { };        ///< Lost while hungry
        units::Share starving_from { }; ///< Hunger from which `starving` is lost in place of `hunger`
        units::Share starving { };
        units::Share thirst_from { };
        units::Share thirst { };
        units::Share parched_from { };
        units::Share parched { };
        units::Share bladder_from { };
        units::Share bladder { };
        units::Share nausea_from { };
        units::Share nausea { };
        units::Share sunburn_from { };
        units::Share sunburn { };
        units::Seconds queue_after { }; ///< In a ride's line this long, `queue` is lost
        units::Share queue { };
        units::Seconds stay_from { };        ///< In the park this long, a party starts to drift home
        units::Frequency stay { };           ///< After that, of a party going home
        units::Share fed_up { };             ///< Happiness under which a guest has had enough
        units::Frequency fed_up_leave { };   ///< Of each such member taking their party home
        units::Share worn_out { };           ///< Energy under which a guest is worn out
        units::Frequency worn_out_leave { }; ///< Of each such member taking their party home
        units::Chance wish { };              ///< Of each member of a party walking on wishing for more rides, each pick
        units::Tiles wish_reach { };         ///< As the crow flies, a ride they would take this near keeps them from it
        usize wish_queue = 0;                ///< ... while fewer than this stand in its line
    };

    /// `json`, a guest moods file, over `base`: each value it gives replaces that of `base`. An error naming the value
    /// when one is not a number, or the file not an object.
    [[nodiscard]] std::expected<MoodTuning, std::string> parse_mood_tuning(std::string_view json, const MoodTuning* base);

    /// The values built in (assets/simulation/guest_moods.json), read once.
    [[nodiscard]] const MoodTuning& builtin_mood_tuning();

} // namespace rct3::simulation
