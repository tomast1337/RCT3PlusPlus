// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/staff/work.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/tuning.hpp"

#include <doctest/doctest.h>
#include <utility>

using namespace rct3::simulation;

TEST_CASE("a vendor at their post is at work while a guest is in reach, wherever the two stand")
{
    const f32 reach = kTuning.shows.reach.value;
    // Pairs either side of where guests are sorted apart, and well inside one such stretch.
    for (const f32 at : { 2 * reach - 0.1f, -0.1f, reach, 7 * reach })
        for (const auto [off, near] : { std::pair { reach - 0.2f, true }, std::pair { -(reach - 0.2f), true }, std::pair { reach + 0.2f, false }, std::pair { 2 * reach + 1, false } })
        {
            CAPTURE(at);
            CAPTURE(off);
            SimWorld world;
            auto& r = world.registry;
            const entt::entity vendor = r.create();
            r.emplace<Staff>(vendor, StaffRole::Vendor);
            r.emplace<Pose>(vendor, glm::vec3 { at, 0, at });
            const entt::entity guest = r.create();
            r.emplace<Visitor>(guest);
            r.emplace<Pose>(guest, glm::vec3 { at + off, 0, at });
            staff::step_work(&world);
            CHECK((r.get<Staff>(vendor).load.value > 0) == near);
        }
}
