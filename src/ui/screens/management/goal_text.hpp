// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A scenario goal in words, as the objectives window shows it. The words come from the game's text table; this
// only puts them together. A goal reads as what is asked and its target ("Guests in park: 800"), then a line or
// more on what counts towards it (how many coasters, which species, what a VIP wants to see and what they put up
// with) and, for a scenario's own goals, when it is checked: at any time, held for some months, or from a date.
// A challenge's goals have no such line: the challenge's time limit says when.

#include "core/types.hpp"
#include "save/model/park.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/string_table.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::management
{
    /// What a goal's words name beyond the goal itself.
    struct GoalNames
    {
        /// The text key of a species' name, by its symbol; empty when unknown.
        std::function<std::string_view(std::string_view)> species { };
        /// The shown title of a theme, by the build catalogue's number for it; empty when unknown.
        std::function<std::u16string(i32)> theme { };
        /// How many animals of a species are in the park, by its symbol; none given leaves the count out.
        std::function<i64(std::string_view)> animals_in_park { };
        f32 zero_time = 0; ///< Where the park's calendar starts, for dates
    };

    /// A goal in words: what is asked with its target, then the lines under it.
    struct GoalText
    {
        std::u16string asked { };
        std::vector<std::u16string> details { };
    };

    [[nodiscard]] GoalText goal_text(const save::model::Condition* c, const StringTable* strings, const info::InfoUnits* units, const GoalNames* names);

    /// Figure `v` of a goal like `c`, in the units its target is kept in.
    [[nodiscard]] std::u16string goal_figure(const save::model::Condition* c, i64 v, const info::InfoUnits* units);

} // namespace rct3::ui::screens::management
