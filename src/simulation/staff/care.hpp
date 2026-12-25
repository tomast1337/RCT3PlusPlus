// SPDX-License-Identifier: GPL-3.0-or-later
//
// How content and how lazy staff are, and what the player does about it: training, wages and warnings. Our
// own model; its values are in tuning.hpp. Each staff member is content as their training and pay make them,
// less so when they have far more work than they can do or almost none. An unhappy one grows lazy, more slowly
// the better trained: a lazy one takes longer over each job and stops to rest now and then. A warning shakes
// laziness off, but upsets someone who was working well. Every so often they think about it all: idle or
// worked off their feet, paid too little for it, tired, keen, glad or miserable; one miserable for long
// thinks of quitting, once, and if it goes on longer still, quits.
// A park inspector stays as content and as keen as they came, thinks only their reports and never quits.
#pragma once

#include "core/types.hpp"
#include "save/model/people.hpp"
#include "simulation/components.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>

namespace rct3::simulation::staff
{

    inline constexpr i32 kMostTraining = 3;
    inline constexpr i32 kMostWageLevel = 2;
    inline constexpr i32 kMostWarnings = 4; ///< After which a worker cannot be warned again

    /// The job a saved staff member of `kind` does in the simulation.
    [[nodiscard]] StaffRole staff_role(save::model::StaffKind kind);

    /// Whether staff doing `role` walk the paths: not vendors at their post, keepers in their enclosure, or
    /// lifeguards in their chair.
    [[nodiscard]] bool walks_paths(StaffRole role);

    /// Hundredths a month for `role` at `level`, 0 to 2.
    [[nodiscard]] i64 wage_at(StaffRole role, i32 level);

    /// Sets the wage level, clamped to 0 to 2, and the wage with it.
    void set_wage_level(Staff* staff, i32 level);

    /// What their next level of training costs; nothing once fully trained.
    [[nodiscard]] units::Money training_cost(const Staff* staff);

    /// The training a new hire comes with: in a park without money, such as a sandbox, all of it; where money
    /// counts, none, and the park buys each level.
    [[nodiscard]] i32 hired_training(bool park_has_money);

    /// Trains them one level up; false when they already are fully trained.
    bool train(Staff* staff);

    /// A warning: laziness gone if they had grown lazy, else unhappier.
    void warn(Staff* staff);

    /// `seconds` more of their mood: `working` whether they were at a job then, or for an entertainer, whether there
    /// were guests near to entertain; with none, an entertainer only grows glummer, the less so the better trained.
    void care_for(Staff* staff, bool working, f32 seconds);

    /// How many times as long a job takes them.
    [[nodiscard]] f32 work_slowdown(const Staff* staff);

    /// The chance, a second, that they stop to rest while they have nothing to do.
    [[nodiscard]] f32 rest_chance(const Staff* staff);

    /// Takes up the work the saved worker `saved` had done.
    void take_saved_work(Staff* staff, const save::model::Staff* saved);

    /// What they think now, at most one thought about their work and one about how they feel; counts the
    /// thoughts in a row they have been miserable.
    struct StaffThoughts
    {
        std::array<ThoughtKind, 2> kinds { };
        usize count = 0;
        [[nodiscard]] const ThoughtKind* begin() const
        {
            return kinds.data();
        }
        [[nodiscard]] const ThoughtKind* end() const
        {
            return kinds.data() + count;
        }
    };
    [[nodiscard]] StaffThoughts staff_thoughts(Staff* staff);

    /// Whether their last thought was the one that made them quit: true once, however long they stay miserable.
    [[nodiscard]] bool quits(const Staff* staff);

    inline constexpr f32 kRestSeconds = 20;   ///< A rest a lazy staff member takes
    inline constexpr f32 kWatchSeconds = 6;   ///< Chosen by eye: how long a guard stops on their rounds to keep watch
    inline constexpr f32 kWatchChance = 0.1f; ///< Chosen by eye: how often a guard stops so, at each path node

} // namespace rct3::simulation::staff
