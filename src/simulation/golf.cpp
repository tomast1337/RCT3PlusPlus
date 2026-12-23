// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/golf.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/components.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <ranges>

namespace rct3::simulation
{

    u32 golf_room(std::span<const rct3::park::track::PieceHole> holes)
    {
        return static_cast<u32>(holes.size()) * kTuning.golf.party;
    }

    void step_golf(SimWorld* world, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        constexpr f32 dt = kTickSeconds;
        const auto& tuning = kTuning.golf;

        phase->emplace("Golf");
        const std::vector<entt::entity> players = sorted(r.view<Golfer>());
        // On hole `hole` of `ride` and not yet off it, as one of `party` or not.
        const auto on_hole = [&](entt::entity ride, usize hole, entt::entity party, bool same_party, std::span<const GolfPhase> phases) {
            return std::ranges::any_of(players, [&](entt::entity other) {
                const auto* golfer = r.try_get<Golfer>(other);
                return golfer != nullptr && golfer->hole == hole && (golfer->party == party) == same_party && r.get<Errand>(other).target == ride && std::ranges::contains(phases, golfer->phase);
            });
        };
        constexpr std::array kOnHole { GolfPhase::WalkingOn, GolfPhase::Turn, GolfPhase::ToBall, GolfPhase::Swinging, GolfPhase::Rolling, GolfPhase::WalkingOff };
        constexpr std::array kPlaying { GolfPhase::ToBall, GolfPhase::Swinging, GolfPhase::Rolling };
        for (const entt::entity g : players)
        {
            auto& golfer = r.get<Golfer>(g);
            const entt::entity ride = r.get<Errand>(g).target;
            const auto* course = r.valid(ride) ? r.try_get<GolfCourse>(ride) : nullptr;
            const auto* through = r.valid(ride) ? r.try_get<WalkThrough>(ride) : nullptr;
            // Off a course pulled down or changed under them, they are done with it.
            if (course == nullptr || through == nullptr || through->track.empty() || golfer.hole >= course->holes.size())
            {
                r.remove<Golfer>(g);
                continue;
            }
            if (r.all_of<RideWalk>(g))
                continue;
            const rct3::park::track::PieceHole& hole = course->holes[golfer.hole];
            const auto walk = [&](std::vector<glm::vec3> points) { r.emplace<RideWalk>(g, RideWalk { .points = std::move(points) }); };
            // Along the course's track from the point nearest where they stand on to the point nearest `to`, round past
            // its end on a circuit, then to `to`.
            const auto along_to = [&](glm::vec3 to) {
                const std::vector<glm::vec3>& track = through->track;
                const auto nearest = [&](glm::vec3 p) { return static_cast<usize>(std::ranges::min_element(track, { }, [&](const glm::vec3& q) { return glm::distance(q, p); }) - track.begin()); };
                std::vector<glm::vec3> way;
                const usize last = nearest(to);
                for (usize k = nearest(r.get<Pose>(g).position); k != last; k = (k + 1) % track.size())
                {
                    if (!through->circuit && k + 1 == track.size())
                        break;
                    way.push_back(track[k]);
                }
                way.push_back(to);
                return way;
            };
            switch (golfer.phase)
            {
                case GolfPhase::Paying:
                case GolfPhase::WalkingOff:
                {
                    // On to the next hole, or out at the exit once off the last.
                    if (golfer.phase == GolfPhase::WalkingOff)
                        ++golfer.hole;
                    if (golfer.hole < course->holes.size())
                    {
                        golfer.phase = GolfPhase::ToHole;
                        walk(along_to(course->holes[golfer.hole].walk_on.front()));
                    }
                    else if (const std::optional<NodeId> exit = exit_of(&r, ride))
                    {
                        golfer.phase = GolfPhase::Leaving;
                        walk(along_to(paths.centre(*exit)));
                    }
                    else
                        r.remove<Golfer>(g);
                    break;
                }
                case GolfPhase::ToHole:
                case GolfPhase::Waiting:
                    // Onto the hole once no other party is on it.
                    golfer.phase = GolfPhase::Waiting;
                    if (!on_hole(ride, golfer.hole, golfer.party, false, kOnHole))
                    {
                        golfer.phase = GolfPhase::WalkingOn;
                        walk(hole.walk_on);
                    }
                    break;
                case GolfPhase::WalkingOn:
                case GolfPhase::Turn:
                    // Their turn once none of their party is playing the hole: they make one of its plays, their ball down on
                    // the tee where they stand.
                    golfer.phase = GolfPhase::Turn;
                    if (!hole.plays.empty() && !on_hole(ride, golfer.hole, golfer.party, true, kPlaying))
                    {
                        golfer.play = static_cast<usize>(random::below(&r.get<Dice>(g).state, hole.plays.size()));
                        golfer.stroke = 0;
                        golfer.ball = hole.plays[golfer.play].balls.front().front();
                        golfer.phase = GolfPhase::Swinging;
                        golfer.in_phase.value = 0;
                    }
                    else if (hole.plays.empty())
                    {
                        golfer.phase = GolfPhase::WalkingOff;
                        walk(hole.walk_off);
                    }
                    break;
                case GolfPhase::ToBall:
                    // Up to where it stopped: the next stroke, or, the ball in the cup, off the hole.
                    if (++golfer.stroke < hole.plays[golfer.play].balls.size())
                    {
                        golfer.phase = GolfPhase::Swinging;
                        golfer.in_phase.value = 0;
                    }
                    else
                    {
                        golfer.ball.reset();
                        golfer.phase = GolfPhase::WalkingOff;
                        walk(hole.walk_off);
                    }
                    break;
                case GolfPhase::Swinging:
                {
                    // Facing the way the ball will go.
                    const std::vector<glm::vec3>& roll = hole.plays[golfer.play].balls[golfer.stroke];
                    auto& pose = r.get<Pose>(g);
                    if (roll.size() > 1 && glm::length(glm::vec2(roll[1].x - roll[0].x, roll[1].z - roll[0].z)) > 0)
                        pose.heading.value = math::atan2(roll[1].x - roll[0].x, roll[1].z - roll[0].z);
                    golfer.in_phase.value += dt;
                    if (golfer.in_phase.value >= tuning.swing.value)
                    {
                        golfer.phase = GolfPhase::Rolling;
                        golfer.ball_next = 1;
                    }
                    break;
                }
                case GolfPhase::Rolling:
                {
                    const rct3::park::track::PieceHole::Play& play = hole.plays[golfer.play];
                    const std::vector<glm::vec3>& roll = play.balls[golfer.stroke];
                    f32 left = tuning.ball.value * dt;
                    glm::vec3 ball = golfer.ball.value_or(roll.front());
                    while (left > 0 && golfer.ball_next < roll.size())
                    {
                        const f32 gap = glm::distance(ball, roll[golfer.ball_next]);
                        if (gap > left)
                        {
                            ball += (roll[golfer.ball_next] - ball) * (left / gap);
                            break;
                        }
                        ball = roll[golfer.ball_next++];
                        left -= gap;
                    }
                    golfer.ball = ball;
                    if (golfer.ball_next < roll.size())
                        break;
                    golfer.phase = GolfPhase::ToBall;
                    walk(play.walks[golfer.stroke]);
                    break;
                }
                case GolfPhase::Leaving:
                    r.remove<Golfer>(g);
                    break;
            }
        }
    }

} // namespace rct3::simulation
