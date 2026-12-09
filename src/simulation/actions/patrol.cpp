// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/patrol.hpp"

#include "simulation/actions/ids.hpp"
#include "simulation/staff/patrol.hpp"

#include <optional>
#include <vector>

namespace rct3::simulation::actions
{

    namespace
    {
        /// The walker of the worker saved under `id`; null for one not walked, or not in the park.
        entt::entity walker_of(const World* world, save::model::PeopleObjectId id)
        {
            const std::optional<save::model::Staff&> saved = staff_of(&world->people, id);
            const auto page = saved ? static_cast<usize>(&*saved - world->people.staff.data()) : world->staff_walkers.size();
            return page < world->staff_walkers.size() && world->sim.registry.valid(world->staff_walkers[page]) ? world->staff_walkers[page] : entt::null;
        }
    } // namespace

    Outcome check(const World* world, const PaintPatrol* action)
    {
        if (walker_of(world, action->worker) == entt::null || !world->grid.contains(action->tile.x, action->tile.y))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const PaintPatrol* action)
    {
        staff::paint_patrol(&world->sim.registry, walker_of(world, action->worker), action->tile, action->across, action->add);
    }

    Outcome check(const World* world, CopyPatrol action)
    {
        if (walker_of(world, action.worker) == entt::null)
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, CopyPatrol action)
    {
        const entt::entity staff = walker_of(world, action.worker);
        auto& r = world->sim.registry;
        // A copy: giving the others theirs may move the areas in memory.
        const auto* patrol = r.try_get<staff::Patrol>(staff);
        const std::optional<std::vector<glm::ivec2>> tiles = patrol != nullptr ? std::optional(patrol->tiles) : std::nullopt;
        const StaffRole role = r.get<Staff>(staff).role;
        for (const auto [e, other] : r.view<const Staff>().each())
        {
            if (e == staff || other.role != role)
                continue;
            if (tiles)
                r.emplace_or_replace<staff::Patrol>(e, staff::Patrol { *tiles }); // The tiles, not the zone
            else
                r.remove<staff::Patrol>(e);
        }
    }

} // namespace rct3::simulation::actions
