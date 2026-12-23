// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/golf.hpp"

#include "core/types.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3::simulation;

namespace
{
    /// A hole beside `at`: on from its +X side to the tee, one play of two strokes, the ball rolling along -X and the
    /// player walking after it, and off at its -X side.
    rct3::park::track::PieceHole hole_at(glm::vec3 at)
    {
        const glm::vec3 tee = at + glm::vec3(0.5f, 0, 0.5f);
        const glm::vec3 lies = at + glm::vec3(0, 0, 0.5f);
        const glm::vec3 cup = at + glm::vec3(-0.5f, 0, 0.5f);
        const glm::vec3 beside { 0, 0, 0.2f };
        return rct3::park::track::PieceHole {
            .walk_on = { at + glm::vec3(1, 0, 1), tee },
            .walk_off = { cup + beside, at + glm::vec3(-1, 0, 1) },
            .plays = { { .walks = { { tee, lies + beside }, { lies + beside, cup + beside } }, .balls = { { tee, lies }, { lies, cup } } } },
        };
    }

    struct Course
    {
        Sandbox park;
        entt::entity ride = entt::null;
        std::vector<rct3::park::track::PieceHole> holes;
    };

    /// A course of two holes along a track out from the entrance and back to the exit.
    void lay(Course* c)
    {
        c->park.path({ 0, 0 }, { 4, 0 }).path({ 4, 1 }, { 4, 3 });
        c->ride = c->park.flat_ride("Golf", { 4, 0 }, 100, { .capacity = 8, .cycle_seconds = 10, .exit = glm::ivec2 { 4, 3 } });
        auto& r = c->park.world().registry;
        const auto& paths = c->park.world().paths;
        const glm::vec3 entrance = paths.centre(*r.get<Attraction>(c->ride).entrance);
        const glm::vec3 exit = paths.centre(*r.get<CycleRide>(c->ride).exit);
        const std::vector<glm::vec3> track { entrance + glm::vec3(2, 0, 0), entrance + glm::vec3(5, 0, 0), entrance + glm::vec3(8, 0, 0), exit + glm::vec3(8, 0, 0), exit + glm::vec3(5, 0, 0), exit + glm::vec3(2, 0, 0) };
        c->holes = { hole_at(track[1]), hole_at(track[4]) };
        r.emplace<WalkThrough>(c->ride, WalkThrough { .track = track });
        r.emplace<GolfCourse>(c->ride, GolfCourse { .holes = c->holes });
    }
} // namespace

TEST_CASE("a course makes room for a party at each hole")
{
    const std::vector<rct3::park::track::PieceHole> holes(3);
    CHECK(golf_room(holes) == 3 * kTuning.golf.party);
}

TEST_CASE("a player walks on to each hole, strikes the ball stroke by stroke as it rolls on, walks off and leaves at the exit")
{
    Course c;
    lay(&c);
    auto& r = c.park.world().registry;
    const auto g = c.park.guest({ 4, 0 }, { .cash = { 1000 } });
    r.get<Errand>(g) = { ErrandKind::Heading, c.ride, 0 };

    REQUIRE(c.park.run_until([&] { return r.all_of<Golfer>(g); }, 30));
    CHECK(r.get<Wallet>(g).cash.value == 900);
    // Each hole in turn, each stroke struck where the ball lies and rolled to the end of its way.
    std::vector<GolfPhase> seen;
    std::vector<usize> holes_played;
    bool ball_ended = false;
    REQUIRE(c.park.run_until(
        [&] {
            const auto* golfer = r.try_get<Golfer>(g);
            if (golfer == nullptr)
                return true;
            if (seen.empty() || seen.back() != golfer->phase)
                seen.push_back(golfer->phase);
            if (golfer->phase == GolfPhase::Swinging && (holes_played.empty() || holes_played.back() != golfer->hole))
                holes_played.push_back(golfer->hole);
            if (golfer->phase == GolfPhase::Swinging && golfer->stroke == 1)
                ball_ended = ball_ended || glm::distance(*golfer->ball, c.holes[golfer->hole].plays[0].balls[0].back()) < 0.01f;
            return false;
        },
        300));
    CHECK(holes_played == std::vector<usize> { 0, 1 });
    CHECK(ball_ended);
    for (const GolfPhase p : { GolfPhase::ToHole, GolfPhase::WalkingOn, GolfPhase::ToBall, GolfPhase::Swinging, GolfPhase::Rolling, GolfPhase::WalkingOff, GolfPhase::Leaving })
        CHECK(std::ranges::contains(seen, p));
    // Off the course at its exit, having played it.
    CHECK(c.park.run_until([&] { return r.get<Errand>(g).kind != ErrandKind::Riding; }, 10));
    CHECK(std::ranges::contains(r.get<Ridden>(g).rides, c.ride));
    const glm::vec3 exit = c.park.world().paths.centre(*r.get<CycleRide>(c.ride).exit);
    CHECK(glm::distance(glm::vec2(r.get<Pose>(g).position.x, r.get<Pose>(g).position.z), glm::vec2(exit.x, exit.z)) < 1.0f);
}

TEST_CASE("a party plays a hole together, one stroke-maker at a time, and another party waits till the hole is clear")
{
    Course c;
    lay(&c);
    auto& r = c.park.world().registry;
    std::vector<entt::entity> players;
    for (usize i = 0; i < 3; ++i)
        players.push_back(c.park.guest({ 4, 0 }, { .cash = { 1000 } }));
    const std::vector<entt::entity> party { players[0], players[1] };
    c.park.party(&party);
    for (const entt::entity g : players)
        r.get<Errand>(g) = { ErrandKind::Heading, c.ride, 0 };
    bool together = false;    // Both of the party on one hole at once
    bool two_playing = false; // Both of the party striking or rolling at once
    bool crowded = false;     // The lone player on a hole with the party
    usize done = 0;
    REQUIRE(c.park.run_until(
        [&] {
            std::vector<const Golfer*> on(players.size(), nullptr);
            done = 0;
            for (usize i = 0; i < players.size(); ++i)
            {
                on[i] = r.try_get<Golfer>(players[i]);
                done += on[i] == nullptr && r.get<Errand>(players[i]).kind != ErrandKind::Riding && r.all_of<Ridden>(players[i]) ? 1 : 0;
            }
            constexpr std::array kOnHole { GolfPhase::WalkingOn, GolfPhase::Turn, GolfPhase::ToBall, GolfPhase::Swinging, GolfPhase::Rolling, GolfPhase::WalkingOff };
            constexpr std::array kPlaying { GolfPhase::ToBall, GolfPhase::Swinging, GolfPhase::Rolling };
            const auto at = [&](usize i, std::span<const GolfPhase> phases) { return on[i] != nullptr && std::ranges::contains(phases, on[i]->phase); };
            if (at(0, kOnHole) && at(1, kOnHole) && on[0]->hole == on[1]->hole)
                together = true;
            if (at(0, kPlaying) && at(1, kPlaying) && on[0]->hole == on[1]->hole)
                two_playing = true;
            for (usize i = 0; i < 2; ++i)
                if (at(i, kOnHole) && at(2, kOnHole) && on[i]->hole == on[2]->hole)
                    crowded = true;
            return done == players.size();
        },
        900));
    CHECK(together);
    CHECK_FALSE(two_playing);
    CHECK_FALSE(crowded);
}
