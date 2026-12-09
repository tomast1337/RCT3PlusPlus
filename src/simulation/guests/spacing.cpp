// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 9 of a tick of the guests: people near one another on the paths step apart.
#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/parties.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rct3::simulation::guests
{
    void keep_apart(SimWorld* world, std::optional<Workers&> workers, f32 dt)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        if (!paths.nodes().empty())
        {
            const f32 space = kTuning.walking.personal_space.value;
            auto& bodies = world->buffers.bodies;
            auto& steps = world->buffers.steps;
            // Cells of one column in a row of keys, so a cell and those above and below it are one run.
            const auto cell_key = [](i32 col, i32 row) { return i64 { col } * (i64 { 1 } << 32) + row; };
            bodies.clear();
            for (const auto [e, errand, stride, pose] : r.view<const Errand, const Stride, const Pose>().each())
            {
                const bool walking = errand.kind == ErrandKind::Wandering || errand.kind == ErrandKind::Heading || errand.kind == ErrandKind::Following || errand.kind == ErrandKind::Waiting;
                if (!walking || stride.from.value >= paths.nodes().size() || stride.to.value >= paths.nodes().size())
                    continue;
                const glm::ivec2 cell { glm::floor(glm::vec2(pose.position.x, pose.position.z) / space) };
                bodies.push_back({ .cell = cell_key(cell.x, cell.y), .at = pose.position, .who = e });
            }
            std::ranges::sort(bodies, [](const auto& a, const auto& b) { return std::tie(a.cell, a.who) < std::tie(b.cell, b.who); });
            steps.assign(bodies.size(), glm::vec2 { 0.0f });
            const f32 most = 2 * kTuning.walking.step_aside.value * dt; // Every second tick
            const i32 colour = static_cast<i32>(world->tick % 2);
            share(workers, bodies.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    const auto& me = bodies[i];
                    const glm::ivec2 cell { glm::floor(glm::vec2(me.at.x, me.at.z) / space) };
                    if (((cell.x + cell.y) & 1) != colour)
                        continue;
                    glm::vec2 away { 0.0f };
                    for (i32 dc = -1; dc <= 1; ++dc)
                    {
                        const i64 last = cell_key(cell.x + dc, cell.y + 1);
                        for (auto it = std::ranges::lower_bound(bodies, cell_key(cell.x + dc, cell.y - 1), { }, &StepBuffers::Body::cell); it != bodies.end() && it->cell <= last; ++it)
                        {
                            if (it->who == me.who || std::abs(it->at.y - me.at.y) > 1)
                                continue; // Themselves, or on a path above or below
                            const glm::vec2 off { me.at.x - it->at.x, me.at.z - it->at.z };
                            if (glm::dot(off, off) >= space * space)
                                continue;
                            const f32 apart = glm::length(off);
                            // Standing in one spot: apart by who they are, each one way.
                            const glm::vec2 way = apart > 0.001f ? off / apart : glm::vec2 { me.who < it->who ? 1.0f : -1.0f, 0.0f };
                            away += (space - apart) / space * (way + static_cast<f32>(kTuning.walking.keep_right.value) * glm::vec2 { -way.y, way.x });
                        }
                    }
                    const f32 length = glm::length(away) * most;
                    if (length <= 0)
                        continue;
                    const auto* member = r.try_get<Member>(me.who);
                    const bool ringed = r.get<Errand>(me.who).kind == ErrandKind::Waiting && r.get<Stride>(me.who).route.empty();
                    if ((member != nullptr && r.get<Party>(member->party).huddle > 0) || ringed || r.any_of<Linger, Gesture, Watching>(me.who))
                        continue; // Standing still, in the others' way
                    // Only aside, never back against where they face nor turning them: as much as their walk allows.
                    const Stride& stride = r.get<Stride>(me.who);
                    if (stride.from == stride.to)
                        continue;
                    const f32 facing = r.get<Pose>(me.who).heading.value;
                    const glm::vec2 side { math::cos(facing), -math::sin(facing) };
                    const f32 room = std::min(most, kTuning.walking.swerve * (r.all_of<Mood>(me.who) ? gait_pace(stride.speed, r.get<Mood>(me.who).energy, stride.gait) : stride.speed).value * dt);
                    steps[i] = side * std::clamp(glm::dot(away / glm::length(away), side) * std::min(length, most), -room, room);
                }
            });
            share(workers, bodies.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    if (steps[i] == glm::vec2 { 0.0f })
                        continue;
                    // The lanes move with them, so the step lasts, but never off the path.
                    auto& stride = r.get<Stride>(bodies[i].who);
                    stride.lane_from = glm::clamp(stride.lane_from + steps[i], -kLaneReach, kLaneReach);
                    stride.lane_to = glm::clamp(stride.lane_to + steps[i], -kLaneReach, kLaneReach);
                    place(&paths, &stride, &r.get<Pose>(bodies[i].who));
                }
            });
        }
    }

} // namespace rct3::simulation::guests
