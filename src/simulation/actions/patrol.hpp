// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on staff patrol areas, from a worker's page: a step of a stroke with the patrol brush, and an area given
// to everyone in the same job. A worker goes by the id they are saved under (ids.hpp); one not walked has no area.
#pragma once

#include "math/glm.hpp"
#include "save/model/people.hpp"
#include "simulation/actions/world.hpp"

namespace rct3::simulation::actions
{

    /// Adds the square of tiles `across` wide round `tile` (col, row) to a worker's patrol area, or takes them away,
    /// and the same for everyone sharing their zone (staff::paint_patrol).
    struct PaintPatrol
    {
        save::model::PeopleObjectId worker = 0;
        glm::ivec2 tile { };
        i32 across = 1;
        bool add = true;
    };

    /// Gives a worker's patrol area to everyone else in their job: its tiles, not its zone. A worker with none gives
    /// them the whole park.
    struct CopyPatrol
    {
        save::model::PeopleObjectId worker = 0;
    };

    [[nodiscard]] Outcome check(const World& world, const PaintPatrol& action);
    void apply(World& world, const PaintPatrol& action);
    [[nodiscard]] Outcome check(const World& world, const CopyPatrol& action);
    void apply(World& world, const CopyPatrol& action);

} // namespace rct3::simulation::actions
