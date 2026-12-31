// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brings the people of an original save into the simulation, as entities with our own components. Only
// what the simulation models is carried over; the rest of the original's bookkeeping is left behind.
#pragma once

#include "core/types.hpp"
#include "save/model/people.hpp"
#include "simulation/sim_world.hpp"

#include <span>
#include <vector>

namespace rct3::simulation
{

    /// Adds an entity for each guest of `people` that is in the park; returns them by the guests' places in
    /// `people.guests`, null for those left out.
    std::vector<entt::entity> import_guests(SimWorld* world, const save::model::PeopleModel* people);

    /// Makes a Party of each group of `people` with two or more guests walking (see start_guests), `guests`
    /// being import_guests's answer. Those not in a queue or on a ride follow the group's leader. Returns
    /// how many parties were made.
    usize import_parties(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests);

    /// Gives each guest start_guests put in a queue the time the saved park says they have waited in it, and each
    /// one boarded (board_saved_riders) the station the save says they get off at, `guests` being import_guests's
    /// answer; a rider with no such station, and a queuer, the end of the next leg of their transport trip when it is
    /// on that ride. Returns how many queuers had waited a while.
    usize keep_saved_errands(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests);

    /// Gives each guest of `guests` (import_guests's answer) the recent thoughts the saved park lists for them, about
    /// the attractions and ride events they name, as long ago as they were had before `clock_now` (the park's calendar time), so
    /// they are not thought again at once and count as had. Returns how many thoughts were kept.
    usize keep_saved_thoughts(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, f32 clock_now);

} // namespace rct3::simulation
