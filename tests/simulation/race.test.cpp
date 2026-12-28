// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/race.hpp"

#include "core/types.hpp"
#include "random/generator.hpp"
#include "simulation/coaster.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <numbers>
#include <optional>
#include <vector>

using namespace rct3::simulation;

namespace
{
    constexpr f32 kStraight = 60;
    constexpr f32 kRadius = 5;
    constexpr f32 kStation = 15;

    /// A flat oval kart track: a 60 m straight, the first 15 m of it the station, a half circle 5 m round, the
    /// straight back and the other half circle, a point every half metre.
    Coaster oval()
    {
        Coaster c;
        const f32 bend = std::numbers::pi_v<f32> * kRadius;
        const f32 length = 2 * (kStraight + bend);
        const auto at = [&](f32 d) -> glm::vec3 {
            if (d < kStraight)
                return { 0, 0, d };
            if (d < kStraight + bend)
            {
                const f32 a = (d - kStraight) / kRadius;
                return { kRadius - kRadius * std::cos(a), 0, kStraight + kRadius * std::sin(a) };
            }
            if (d < 2 * kStraight + bend)
                return { 2 * kRadius, 0, kStraight - (d - kStraight - bend) };
            const f32 a = (d - 2 * kStraight - bend) / kRadius;
            return { kRadius + kRadius * std::cos(a), 0, -kRadius * std::sin(a) };
        };
        for (f32 d = 0; d < length + 0.25f; d += 0.5f)
        {
            const f32 e = std::min(d, length);
            c.points.push_back(e < length ? at(e) : at(0));
            c.distance.push_back(e);
            c.height.push_back(0);
            c.ups.emplace_back(0, 1, 0);
            c.kinds.push_back(e < kStation ? Stretch::Station : Stretch::Plain);
        }
        c.train_length = 1.6f;
        c.station_speed = 2;
        c.start = kStation;
        c.at = kStation;
        return c;
    }

    Racer driver(f32 top)
    {
        return Racer { .top = { top }, .speeding = { 6 }, .braking = { 10 }, .lane_changes = { 0 }, .apex = { 0 }, .corner_slowing = { 1 } };
    }

    /// No two karts racing overlap: those in one lane are a kart's length apart.
    bool apart(const Race* race, const std::vector<Coaster>* karts)
    {
        const f32 length = karts->front().length();
        for (usize a = 0; a < karts->size(); ++a)
            for (usize b = 0; b < karts->size(); ++b)
            {
                if (a == b || race->racers[a].bay || race->racers[b].bay || std::abs(race->racers[a].lane - race->racers[b].lane) * kLaneWidth.value >= race->kart_width.value)
                    continue;
                const f32 d = std::fmod(std::fmod((*karts)[b].at - (*karts)[a].at, length) + length, length);
                if (d > 0.01f && d < (*karts)[b].train_length - 0.01f)
                    return false;
            }
        return true;
    }
} // namespace

TEST_CASE("a race's finish is where its station begins, and its corners bend the way the track turns")
{
    const Coaster track = oval();
    const Race race = race_of(std::vector { track }, 2);
    CHECK(race.finish == doctest::Approx(0));
    CHECK(race.laps == 2u);
    // On the straights the track does not bend; on the half circles it bends 1/5 of a radian a metre, towards
    // its middle.
    const usize straight = 60;
    const usize corner = static_cast<usize>((kStraight + kRadius * 1.5f) * 2);
    CHECK(race.bends[straight] == doctest::Approx(0).epsilon(0.01));
    CHECK(std::abs(race.bends[corner]) == doctest::Approx(1 / kRadius).epsilon(0.05));
    const glm::vec3 middle(kRadius, 0, kStraight);
    const f32 inward = glm::dot(middle - track.points[corner], track_right(&track, track.distance[corner]));
    CHECK((race.bends[corner] > 0) == (inward > 0));
}

TEST_CASE("a track running along +z has its right lane towards +x, where saved parks park lane 1")
{
    const Coaster track = oval();
    const glm::vec3 right = track_right(&track, kStraight / 2);
    CHECK(right.x == doctest::Approx(1));
    CHECK(right.z == doctest::Approx(0));
}

TEST_CASE("karts stand in the station two by two, a kart and a gap apart")
{
    std::vector karts(5, oval());
    Race race = race_of(karts, 1);
    grid_karts(&race, karts);
    CHECK(karts[0].at == doctest::Approx(kStation));
    CHECK(karts[1].at == doctest::Approx(kStation));
    CHECK(karts[2].at == doctest::Approx(kStation - 1.6f - kKartGap.value));
    CHECK(karts[4].at == doctest::Approx(kStation - 2 * (1.6f + kKartGap.value)));
    CHECK(race.racers[0].lane == 0);
    CHECK(race.racers[1].lane == 1);
    CHECK(all_parked(karts));
}

TEST_CASE("a faster kart catching a slower one in its lane passes it in the other lane")
{
    std::vector karts(2, oval());
    Race race = race_of(karts, 50);
    race.stage = RaceStage::Running;
    for (usize k = 0; k < 2; ++k)
    {
        race.racers[k] = driver(k == 0 ? 4.0f : 12.0f);
        race.racers[k].left = { 1000 };
        karts[k].running = true;
        karts[k].speed = race.racers[k].top.value;
    }
    karts[0].at = 30;
    karts[1].at = 20;
    rct3::random::RandomState dice = rct3::random::seeded(rct3::random::Seed { 1 });
    bool moved_over = false;
    f32 behind_by = 0;
    for (i32 step = 0; step < 400; ++step)
    {
        for (usize k = 0; k < 2; ++k)
            race_on(&race, karts, k, 0.05f, &dice);
        moved_over = moved_over || race.racers[1].lane > 0.5f;
        behind_by = karts[0].travelled - karts[1].travelled + 10;
        REQUIRE(apart(&race, &karts));
    }
    CHECK(moved_over);
    CHECK(behind_by < 0);
}

TEST_CASE("a kart slows for a corner to its share of its top speed")
{
    std::vector karts(1, oval());
    Race race = race_of(karts, 50);
    race.stage = RaceStage::Running;
    race.racers[0] = driver(12);
    race.racers[0].corner_slowing = { 0.5f };
    race.racers[0].left = { 1000 };
    karts[0].running = true;
    rct3::random::RandomState dice = rct3::random::seeded(rct3::random::Seed { 1 });
    f32 fastest = 0;
    f32 in_corner = 0;
    for (i32 step = 0; step < 400; ++step)
    {
        race_on(&race, karts, 0, 0.05f, &dice);
        fastest = std::max(fastest, karts[0].speed);
        if (karts[0].at > kStraight + 4 && karts[0].at < kStraight + 12)
            in_corner = std::max(in_corner, karts[0].speed);
    }
    CHECK(fastest == doctest::Approx(12));
    CHECK(in_corner <= 6.1f);
}

TEST_CASE("the first kart round its laps wins, and every kart comes in and parks in the station's two rows")
{
    std::vector karts(4, oval());
    Race race = race_of(karts, 2);
    grid_karts(&race, karts);
    rct3::random::RandomState dice = rct3::random::seeded(rct3::random::Seed { 7 });
    start_race(&race, karts, &dice);
    for (Coaster& kart : karts)
        kart.running = true;
    CHECK(race.stage == RaceStage::Running);
    std::optional<usize> first;
    std::vector<i32> rounds(karts.size(), 0);
    for (i32 step = 0; step < 20 * 300 && !all_parked(karts); ++step)
        for (usize k = 0; k < karts.size(); ++k)
        {
            if (race_on(&race, karts, k, 0.05f, &dice))
                ++rounds[k];
            if (!first && race.stage == RaceStage::Over)
                first = k;
            REQUIRE(apart(&race, &karts));
        }
    REQUIRE(all_parked(karts));
    CHECK(race.stage == RaceStage::Over);
    REQUIRE(race.winner);
    CHECK(*race.winner == *first);
    CHECK(rounds[*race.winner] == 2);
    // Two by two from the station's end back, beside each other in its two lanes.
    i32 left = 0;
    for (usize k = 0; k < karts.size(); ++k)
    {
        CHECK(karts[k].at <= kStation + 0.01f);
        CHECK(karts[k].at >= kStation - 2 * (1.6f + kKartGap.value) - 0.01f);
        CHECK((race.racers[k].lane == 0 || race.racers[k].lane == 1));
        left += race.racers[k].lane == 0 ? 1 : 0;
    }
    CHECK(left == 2);
}

TEST_CASE("a kart coming in to the row the park had it make up its mind to park in goes there, not to the shorter")
{
    std::vector karts(2, oval());
    Race race = race_of(karts, 1);
    grid_karts(&race, karts);
    const f32 length = karts.front().length();
    race.stage = RaceStage::Over;
    race.winner = 0;
    for (usize k = 0; k < karts.size(); ++k)
    {
        const f32 to_go = 30 + 6 * static_cast<f32>(k);
        karts[k].at = length - to_go;
        karts[k].running = true;
        race.racers[k] = driver(5);
        race.racers[k].left = { to_go };
        race.racers[k].row = Lane::Left;
    }
    race.racers[1].lane = 1;
    race.racers[1].move = Lane::Right;
    rct3::random::RandomState dice = rct3::random::seeded(rct3::random::Seed { 3 });
    for (i32 step = 0; step < 20 * 60 && !all_parked(karts); ++step)
        for (usize k = 0; k < karts.size(); ++k)
            race_on(&race, karts, k, 0.05f, &dice);
    REQUIRE(all_parked(karts));
    CHECK(race.racers[0].lane == 0);
    CHECK(race.racers[1].lane == 0); // Not the empty right row
}

TEST_CASE("a kart coming in parks behind the one in at the station's end, its bay round past the end of the track")
{
    // The station is the track's last 15 m, so the bays behind the first wrap round to the end of the track.
    Coaster track = oval();
    const f32 length = track.length();
    for (usize p = 0; p < track.kinds.size(); ++p)
        track.kinds[p] = track.distance[p] >= length - kStation ? Stretch::Station : Stretch::Plain;
    track.start = 0;
    for (i32 offset = 0; offset < 40; ++offset)
    {
        CAPTURE(offset);
        std::vector karts(2, track);
        Race race = race_of(karts, 1);
        grid_karts(&race, karts);
        race.stage = RaceStage::Over;
        race.winner = 0;
        for (usize k = 0; k < karts.size(); ++k)
            race.racers[k] = driver(5 + 0.37f * static_cast<f32>(offset));
        // The first in, parked at the station's end; the second still out, in the same row.
        race.racers[0].bay = 0.0f;
        karts[0].at = 0;
        const f32 to_go = 30 + 0.173f * static_cast<f32>(offset);
        karts[1].at = length - kStation - to_go;
        karts[1].running = true;
        race.racers[1].left = { to_go };
        race.racers[1].row = Lane::Left;
        rct3::random::RandomState dice = rct3::random::seeded(rct3::random::Seed { 5 });
        for (i32 step = 0; step < 20 * 60 && !all_parked(karts); ++step)
            race_on(&race, karts, 1, 0.05f, &dice);
        REQUIRE(all_parked(karts));
        CHECK(karts[1].at == doctest::Approx(length - (1.6f + kKartGap.value)).epsilon(1e-4));
    }
}
