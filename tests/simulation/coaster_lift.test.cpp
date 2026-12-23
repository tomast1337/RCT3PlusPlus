// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/coaster.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>
#include <numbers>
#include <vector>

using namespace rct3::simulation;

namespace
{
    constexpr f32 kOpen = std::numeric_limits<f32>::infinity();

    /// A 100 m circuit: a 10 m station, a lift tower whose car carries 20 m of track from the station's end to 26 m
    /// of rails going up from 14 m on, then a 30 m drop and level back home.
    Coaster tower_lift()
    {
        Coaster c;
        c.distance = { 0, 10, 14, 40, 70, 100 };
        c.height = { 0, 0, 1, 27, 0, 0 };
        c.kinds = { Stretch::Station, Stretch::Lift, Stretch::Lift, Stretch::Plain, Stretch::Plain, Stretch::Plain };
        c.lifts = { { .entry = 10, .from = 14, .to = 40, .carried = { 20 }, .up = { 4 }, .down = { 8 }, .drop = 1 } };
        c.lift_speed = 3;
        c.station_speed = 2;
        c.train_length = 10;
        c.start = 10;
        c.at = 10;
        return c;
    }

    /// Drives `c` in tenths of a second, its lift's car going back down between, till `until` holds or `most`
    /// seconds pass; the seconds it took.
    f32 drive_until(Coaster* c, std::vector<Carriage>* cars, auto until, f32 most = 120, f32 room = kOpen)
    {
        f32 t = 0;
        for (; t < most && !until(); t += 0.1f)
        {
            lower_carriages(c, *cars, 0.1f);
            drive(c, 0.1f, room, *cars);
        }
        return t;
    }
} // namespace

TEST_CASE("a train boards a lift's car, is carried up, let go at the top, and the car goes back down")
{
    Coaster c = tower_lift();
    std::vector<Carriage> cars = carriages_of(&c);
    REQUIRE(cars.size() == 1);
    c.running = true;
    drive(&c, 0.1f, kOpen, cars);
    REQUIRE(c.lifted);
    CHECK(c.lifted->phase == LiftPhase::Boarding);
    CHECK(cars[0].state == CarriageState::Taken);
    // It rolls to a stop short of the far end of the car's track and stands a moment before the car sets off.
    drive_until(&c, &cars, [&] { return c.lifted->phase != LiftPhase::Boarding; });
    CHECK(c.lifted->phase == LiftPhase::Engaging);
    CHECK(c.lifted->aboard.value == doctest::Approx(19.5f));
    CHECK(c.at == doctest::Approx(10));
    const f32 standing = drive_until(&c, &cars, [&] { return c.lifted->phase != LiftPhase::Engaging; });
    CHECK(standing == doctest::Approx(2).epsilon(0.1));
    // Carried up, no faster than the car climbs.
    drive_until(&c, &cars, [&] { return c.lifted->phase != LiftPhase::Rising; });
    // With the block ahead clear, it is let go as soon as it is up.
    if (c.lifted->phase == LiftPhase::AtTop)
        drive(&c, 0.1f, kOpen, cars);
    CHECK(c.lifted->phase == LiftPhase::Releasing);
    CHECK(cars[0].at.value == doctest::Approx(40));
    CHECK(c.at == doctest::Approx(40));
    // Let go after a moment more, it rolls off and down; with its last car off, the car goes back down.
    drive_until(&c, &cars, [&] { return !c.lifted; });
    CHECK(cars[0].state == CarriageState::Lowering);
    CHECK(c.at > 40);
    // Its cars hang straight down from the tipped car's track till the last is off: it falls freely the 10.5 m
    // from where it stood to there, not held back by the tower's rails behind its front.
    CHECK(c.speed > 14);
    drive_until(&c, &cars, [&] { return cars[0].state == CarriageState::Waiting; });
    CHECK(cars[0].at.value == doctest::Approx(14));
    // And it comes round home.
    drive_until(&c, &cars, [&] { return !c.running; });
    CHECK(c.at == doctest::Approx(10));
}

TEST_CASE("a lift's car holds a train at the top while the block ahead is taken")
{
    Coaster c = tower_lift();
    std::vector<Carriage> cars = carriages_of(&c);
    c.running = true;
    drive_until(&c, &cars, [&] { return c.lifted && c.lifted->phase == LiftPhase::Rising; });
    REQUIRE(c.lifted);
    drive_until(&c, &cars, [&] { return c.lifted->phase == LiftPhase::AtTop; }, 30, 0);
    drive_until(&c, &cars, [] { return false; }, 10, 0);
    CHECK(c.lifted->phase == LiftPhase::AtTop);
    CHECK(c.at == doctest::Approx(40));
    drive_until(&c, &cars, [&] { return c.lifted->phase == LiftPhase::Leaving; });
    CHECK(c.lifted->phase == LiftPhase::Leaving);
}

TEST_CASE("a train waits short of a lift till its car is back down")
{
    Coaster first = tower_lift();
    Coaster second = tower_lift();
    std::vector<Carriage> cars = carriages_of(&first);
    first.running = true;
    drive(&first, 0.1f, kOpen, cars);
    REQUIRE(first.lifted);
    // The second, set off from the station's start, comes to the lift while the car is away.
    second.start = 0;
    second.at = 5;
    second.travelled = 5;
    second.speed = 2;
    second.running = true;
    for (i32 k = 0; k < 100; ++k)
        drive(&second, 0.1f, kOpen, cars);
    CHECK_FALSE(second.lifted);
    CHECK(second.at == doctest::Approx(10));
    cars[0] = { };
    cars[0].at = { 14 };
    drive(&second, 0.1f, kOpen, cars);
    CHECK(second.lifted);
}

TEST_CASE("without its car known, a lift tower pulls a train up as a chain does")
{
    Coaster c = tower_lift();
    c.running = true;
    f32 t = 0;
    for (; t < 120 && c.running; t += 0.1f)
        drive(&c, 0.1f);
    CHECK_FALSE(c.lifted);
    CHECK_FALSE(c.running);
    CHECK(t < 60);
}

namespace
{
    /// A 100 m circuit: a 10 m station, 10 m level, then a rotating tower's cap: 20 m of chain, 16 m of it straight
    /// up to where the cap holds a train, then 20 m down and level back home.
    Coaster tower_cap()
    {
        Coaster c;
        c.distance = { 0, 10, 20, 36, 40, 60, 100 };
        c.height = { 0, 0, 0, 16, 18, 0, 0 };
        c.kinds = { Stretch::Station, Stretch::Plain, Stretch::Chain, Stretch::Chain, Stretch::Plain, Stretch::Plain, Stretch::Plain };
        c.caps = { { .from = 20, .stop = 36, .hold = { 3 } } };
        c.lift_speed = 3;
        c.station_speed = 2;
        c.train_length = 4;
        c.start = 10;
        c.at = 10;
        return c;
    }
} // namespace

TEST_CASE("a rotating tower's cap slows a fast train to its chain's speed up to where it holds it")
{
    Coaster c = tower_cap();
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 20;
    c.travelled = 10;
    c.speed = 8;
    drive(&c, 0.1f, kOpen, cars);
    CHECK(c.speed < 8);
    drive_until(&c, &cars, [&] { return c.at > 30; });
    CHECK(c.speed == doctest::Approx(3));
    drive_until(&c, &cars, [&] { return c.speed == 0; }, 10);
    CHECK(c.at == doctest::Approx(36));
}

TEST_CASE("a rotating tower's cap with no chain under the train eases it up at a crawl")
{
    Coaster c = tower_cap();
    std::ranges::fill(c.kinds, Stretch::Plain);
    c.kinds[0] = Stretch::Station;
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 20;
    c.travelled = 10;
    c.speed = 8;
    drive_until(&c, &cars, [&] { return c.at > 30; });
    CHECK(c.speed == doctest::Approx(2.5f));
    drive_until(&c, &cars, [&] { return c.speed == 0; }, 10);
    CHECK(c.at == doctest::Approx(36));
}

TEST_CASE("a rotating tower's cap holds a train standing for its time and the block ahead, then its chain takes it on")
{
    Coaster c = tower_cap();
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 30;
    c.travelled = 20;
    c.speed = 2.5f;
    drive_until(&c, &cars, [&] { return c.speed == 0; }, 10);
    REQUIRE(c.at == doctest::Approx(36));
    // Held past its time while the block beyond the chain's end is taken.
    drive_until(&c, &cars, [] { return false; }, 5, 2);
    CHECK(c.speed == 0);
    CHECK(c.at == doctest::Approx(36));
    // Clear, it is let go standing and the chain pulls it on at the lift's speed.
    drive(&c, 0.1f, kOpen, cars);
    CHECK(c.speed == doctest::Approx(3));
    CHECK(c.at > 36);
    CHECK(c.at < 36.2f);
}

TEST_CASE("a rotating tower's cap holds a train no shorter than its set time")
{
    Coaster c = tower_cap();
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 35;
    c.travelled = 25;
    c.speed = 3;
    // A metre at the chain's speed, then its 3 s.
    const f32 took = drive_until(&c, &cars, [&] { return c.at > 36.1f; }, 10);
    CHECK(took >= 3.3f);
    CHECK(took < 3.6f);
}

TEST_CASE("a car turns round going over a reverser piece and runs on facing back, and turns again over the next")
{
    Coaster c = tower_cap();
    std::ranges::fill(c.kinds, Stretch::Plain);
    c.kinds[0] = Stretch::Station;
    c.height = { 0, 0, 0, 0, 0, 0, 0 };
    c.caps.clear();
    c.reversers = { { 40, 48 } };
    c.fixed_speed = 4;
    c.cars = 1;
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 30;
    c.travelled = 20;
    c.speed = 4;
    // Its middle, 2 m behind its front, halfway over the piece: half turned.
    drive_until(&c, &cars, [&] { return c.at >= 46; }, 10);
    CHECK(c.turned == 0);
    CHECK(turned_round(&c, 0, 46).value == doctest::Approx(std::numbers::pi_v<f32> / 2));
    drive_until(&c, &cars, [&] { return c.at > 51; }, 10);
    CHECK(c.turned == 1);
    CHECK(turned_round(&c, 0, c.at).value == doctest::Approx(std::numbers::pi_v<f32>));
    CHECK(c.speed > 0); // Still going on along the track
    // Over it again it turns back.
    c.at = 30;
    drive_until(&c, &cars, [&] { return c.at > 51; }, 10);
    CHECK(c.turned == 0);
}

TEST_CASE("a log reverser's turntable holds a log centred on it while it turns, then for its hold, and lets it go facing back")
{
    Coaster c = tower_cap();
    std::ranges::fill(c.kinds, Stretch::Plain);
    c.kinds[0] = Stretch::Station;
    c.height = { 0, 0, 0, 0, 0, -4, 0 }; // Downhill past the turntable, so a log let go rolls on
    c.caps = { { .from = 40, .stop = 42, .hold = { 1 }, .turns = true, .turning = { 6 } } };
    c.cars = 1;
    std::vector<Carriage> cars;
    c.running = true;
    c.at = 35;
    c.travelled = 25;
    c.speed = 2.5f;
    drive_until(&c, &cars, [&] { return c.speed == 0; }, 10);
    REQUIRE(c.at == doctest::Approx(44)); // Its 4 m centred on the turntable's middle
    drive_until(&c, &cars, [] { return false; }, 3);
    CHECK(c.speed == 0);
    CHECK(turned_round(&c, 0, c.at).value == doctest::Approx(std::numbers::pi_v<f32> / 2).epsilon(0.05));
    CHECK(c.turned == 0);
    // Turned the whole 6 s and held 1 s more, it is let go facing back.
    const f32 took = drive_until(&c, &cars, [&] { return c.at > 44.01f; }, 10);
    CHECK(took > 3.8f);
    CHECK(took < 4.5f);
    CHECK(c.turned == 1);
    CHECK(turned_round(&c, 0, c.at).value == doctest::Approx(std::numbers::pi_v<f32>));
}
