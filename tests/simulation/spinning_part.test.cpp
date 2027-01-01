// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/spinning_part.hpp"

#include "core/types.hpp"

#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <numbers>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A spinning coaster's tub, its weight a metre behind its pivot.
    SpinningPart tub()
    {
        return { .lever = { 0, 0, -1 }, .damping = { 0.3f }, .pull = { 0.3f } };
    }

    /// A car heading +Z, level, going round a steady left turn (its middle off to +X) at 8 m/s, 5 m/s² towards it.
    SpinCar turning()
    {
        return { .acceleration = { 5, 0, 0 }, .turning = { 8 * 5 / 64.0f } };
    }

    void run(Spin* spin, const SpinningPart* part, const SpinCar* car, f32 seconds)
    {
        for (f32 t = 0; t < seconds; t += 0.05f)
            spin_on(spin, part, car, 0.05f);
    }

    constexpr f32 kQuarter = std::numbers::pi_v<f32> / 2;
} // namespace

TEST_CASE("a spinning part on a car going straight on level track stays as it is")
{
    Spin spin { .angle = { 0.4f } };
    const SpinCar spin_car;
    const auto spinning_part = tub();
    run(&spin, &spinning_part, &spin_car, 10);
    CHECK(spin.angle.value == doctest::Approx(0.4f));
    CHECK(spin.rate.value == doctest::Approx(0));
}

TEST_CASE("in a steady turn a spinning part turns its weight out of the turn and settles turning with its car")
{
    Spin spin;
    const auto spin_car = turning();
    const auto spinning_part = tub();
    run(&spin, &spinning_part, &spin_car, 60);
    // Its weight, behind its pivot at first, ends up out of the turn, at -X, a little behind as its damping drags.
    const glm::vec3 weight = glm::mat3(glm::rotate(glm::mat4(1.0f), spin.angle.value, glm::vec3(0, 1, 0))) * glm::vec3(0, 0, -1);
    CHECK(weight.x < -0.95f);
    CHECK(spin.angle.value == doctest::Approx(kQuarter).epsilon(0.1));
    CHECK(spin.rate.value == doctest::Approx(turning().turning.value).epsilon(1e-2));
    // Settled: a further second moves it no more on its car.
    const f32 settled = spin.angle.value;
    const auto turning_car = turning();
    const auto tub_part = tub();
    run(&spin, &tub_part, &turning_car, 1);
    CHECK(spin.angle.value == doctest::Approx(settled).epsilon(1e-3));
}

TEST_CASE("a free spinning part keeps its heading while its car turns under it")
{
    SpinningPart part = tub();
    part.pull = { };
    part.damping = { };
    Spin spin;
    const auto spin_car = turning();
    run(&spin, &part, &spin_car, 1);
    CHECK(spin.angle.value == doctest::Approx(-turning().turning.value).epsilon(0.02));
}

TEST_CASE("on a slope a spinning part turns its weight downhill")
{
    // The car heads +Z, banked with its +X side up: gravity seen in the car pulls towards -X.
    const f32 bank = 0.3f;
    const glm::mat3 banked(glm::rotate(glm::mat4(1.0f), bank, glm::vec3(0, 0, 1)));
    Spin spin { .angle = { 0.1f } };
    const SpinCar spin_car { .axes = banked };
    const auto spinning_part = tub();
    run(&spin, &spinning_part, &spin_car, 60);
    const glm::vec3 weight = glm::mat3(glm::rotate(glm::mat4(1.0f), spin.angle.value, glm::vec3(0, 1, 0))) * glm::vec3(0, 0, -1);
    CHECK((banked * weight).y < -0.25f);
}

TEST_CASE("a spinning part's bearing friction stops a slow spin dead")
{
    SpinningPart part = tub();
    part.damping = { };
    part.friction = 0.5f;
    Spin spin { .rate = { 0.1f } };
    const SpinCar spin_car;
    spin_on(&spin, &part, &spin_car, 0.05f);
    CHECK(spin.rate.value == 0);
    // A fast one it only slows.
    Spin fast { .rate = { 5 } };
    spin_on(&fast, &part, &spin_car, 0.05f);
    CHECK(fast.rate.value > 4.5f);
    CHECK(fast.rate.value < 5);
}

TEST_CASE("a spinning part's damping slows its spin by its rate each second")
{
    Spin spin { .rate = { 2 } };
    const SpinCar spin_car;
    const auto spinning_part = tub();
    run(&spin, &spinning_part, &spin_car, 1);
    CHECK(spin.rate.value == doctest::Approx(2 * std::exp(-0.3f)).epsilon(0.02));
}

TEST_CASE("a spinning part held on a chain stops spinning there")
{
    SpinningPart part = tub();
    part.held_on_chains = true;
    Spin spin { .rate = { 3 } };
    const SpinCar spin_car { .ground = SpinGround::Chain };
    run(&spin, &part, &spin_car, 3);
    CHECK(spin.rate.value == 0);
    // One not held spins on.
    Spin free { .rate = { 3 } };
    const auto spinning_part = tub();
    run(&free, &spinning_part, &spin_car, 3);
    CHECK(free.rate.value > 1);
}

TEST_CASE("at a station a spinning part squares up to the nearest of its stops, and stays there")
{
    for (const u32 stops : { 1u, 4u })
        for (const f32 from : { 0.5f, -2.5f, 3.0f })
            for (const f32 rate : { 0.0f, 3.0f, -1.5f })
            {
                CAPTURE(stops);
                CAPTURE(from);
                CAPTURE(rate);
                SpinningPart part = tub();
                part.stops = stops;
                Spin spin { .angle = { from }, .rate = { rate } };
                const SpinCar station_car { .ground = SpinGround::Station };
                run(&spin, &part, &station_car, 20);
                CHECK(spin.squaring == Squaring::Squared);
                CHECK(spin.rate.value == 0);
                const f32 step = 2 * std::numbers::pi_v<f32> / static_cast<f32>(stops);
                const f32 off = std::remainder(spin.angle.value, step);
                CHECK(std::abs(off) < 1e-4f);
                const f32 squared = spin.angle.value;
                const SpinCar pushed_car { .acceleration = { 3, 0, 0 }, .ground = SpinGround::Station };
                run(&spin, &part, &pushed_car, 2);
                CHECK(spin.angle.value == squared);
            }
    // All but still, it turns the shorter way back to facing ahead.
    Spin spin { .angle = { 0.6f } };
    const SpinCar spin_car { .ground = SpinGround::Station };
    const auto spinning_part = tub();
    spin_on(&spin, &spinning_part, &spin_car, 0.05f);
    CHECK(spin.rate.value < 0);
}

TEST_CASE("at a station a part that settles slows to a stop wherever it faces")
{
    SpinningPart part = tub();
    part.rest = SpinRest::Settles;
    Spin spin { .angle = { 1 }, .rate = { 2 } };
    const SpinCar spin_car { .ground = SpinGround::Station };
    run(&spin, &part, &spin_car, 10);
    CHECK(spin.squaring == Squaring::Squared);
    CHECK(spin.rate.value == 0);
    CHECK(std::abs(std::remainder(spin.angle.value, kQuarter)) > 0.01f);
}

TEST_CASE("a sprung spinning part is drawn back to face ahead, and held within its furthest and fastest")
{
    SpinningPart part = tub();
    part.spring = 4;
    part.damping = { 2 };
    part.furthest = units::Radians { 0.5f };
    part.fastest = units::TurnRate { 1 };
    Spin spin;
    for (i32 k = 0; k < 400; ++k)
    {
        const auto spin_car = turning();
        spin_on(&spin, &part, &spin_car, 0.05f);
        CHECK(std::abs(spin.angle.value) <= 0.5f + 1e-6f);
        CHECK(std::abs(spin.rate.value) <= 1 + 1e-6f);
    }
    Spin back { .angle = { 0.4f } };
    const SpinCar still_car;
    run(&back, &part, &still_car, 10);
    CHECK(std::abs(back.angle.value) < 0.02f);
}

TEST_CASE("pulling in to a station nothing turns a spinning part, and its spin dies down twice as fast")
{
    Spin spin { .rate = { 2 } };
    SpinCar spin_car = turning();
    spin_car.turning = { };
    spin_car.ground = SpinGround::Stopping;
    const auto spinning_part = tub();
    run(&spin, &spinning_part, &spin_car, 1);
    CHECK(spin.rate.value == doctest::Approx(2 * std::exp(-0.6f)).epsilon(0.02));
    CHECK(spin.squaring == Squaring::Free);
    // A still one stays still, however hard its car is thrown.
    Spin still;
    run(&still, &spinning_part, &spin_car, 1);
    CHECK(still.rate.value == 0);
}

TEST_CASE("squaring up a spinning part turns no faster than a slow pace once eased to it, and stops within a turn")
{
    SpinningPart part = tub();
    Spin spin { .angle = { 3 }, .rate = { 0.05f } };
    const SpinCar station_car { .ground = SpinGround::Station };
    f32 seconds = 0;
    for (; spin.squaring != Squaring::Squared && seconds < 20; seconds += 0.05f)
    {
        spin_on(&spin, &part, &station_car, 0.05f);
        CHECK(std::abs(spin.rate.value) <= 1 + 1e-4f);
    }
    // All but still at 3 rad, it goes the shorter way back to facing ahead: 3 rad, most of it at its pace after half a
    // second easing up to it.
    CHECK(spin.squaring == Squaring::Squared);
    CHECK(spin.angle.value == doctest::Approx(0));
    CHECK(seconds == doctest::Approx(3.3f).epsilon(0.05));
}

TEST_CASE("a piece that spins a part, as a whirlpool, turns it on up to the piece's fastest, either way")
{
    for (const f32 way : { 1.0f, -1.0f })
    {
        CAPTURE(way);
        SpinningPart part = tub();
        part.damping = { };
        Spin spin;
        const SpinCar whirlpool { .push = SpinPush { .turn = { 3 * way }, .fastest = { 3 } } };
        run(&spin, &part, &whirlpool, 0.5f);
        CHECK(spin.rate.value * way == doctest::Approx(1.5f).epsilon(0.05));
        run(&spin, &part, &whirlpool, 5);
        CHECK(std::abs(spin.rate.value) >= 3);
        CHECK(std::abs(spin.rate.value) <= 3 + 3 * 0.05f + 1e-4f);
        // Pulling in to a station it is not turned on.
        Spin stopping;
        SpinCar station = whirlpool;
        station.ground = SpinGround::Stopping;
        run(&stopping, &part, &station, 1);
        CHECK(stopping.rate.value == 0);
    }
}

TEST_CASE("a spinning part its piece holds turns the shorter way on to the way it is held at and stays there")
{
    // Facing a little left of backwards, held forwards: it turns back the shorter way, on through its left.
    Spin spin { .angle = { 2.5f }, .rate = { 3 } };
    const auto spinning_part = tub();
    SpinCar held = turning();
    held.held_at = units::Radians { 0 };
    spin_on(&spin, &spinning_part, &held, 0.05f);
    CHECK(spin.angle.value < 2.5f);
    run(&spin, &spinning_part, &held, 5);
    CHECK(spin.angle.value == doctest::Approx(0));
    // Held, it turns with its car, so it keeps that way round on it.
    CHECK(spin.rate.value == doctest::Approx(held.turning.value));
    run(&spin, &spinning_part, &held, 5);
    CHECK(spin.angle.value == doctest::Approx(0));
}

TEST_CASE("a spinning part held backwards comes to face backwards, and spins freely again once let go")
{
    Spin spin { .angle = { 0.3f } };
    const auto spinning_part = tub();
    SpinCar held = turning();
    held.held_at = units::Radians { std::numbers::pi_v<f32> };
    run(&spin, &spinning_part, &held, 5);
    CHECK(std::abs(spin.angle.value) == doctest::Approx(std::numbers::pi_v<f32>));
    // Let go in the turn, its weight is thrown out of it again.
    const auto free = turning();
    run(&spin, &spinning_part, &free, 60);
    CHECK(spin.angle.value == doctest::Approx(kQuarter).epsilon(0.1));
}

TEST_CASE("a spinning part held at a station is squared once it faces the way it is held at")
{
    Spin spin { .angle = { 1 } };
    const auto spinning_part = tub();
    const SpinCar held { .ground = SpinGround::Station, .held_at = units::Radians { 0 } };
    spin_on(&spin, &spinning_part, &held, 0.05f);
    CHECK(spin.squaring == Squaring::Free);
    run(&spin, &spinning_part, &held, 2);
    CHECK(spin.squaring == Squaring::Squared);
    CHECK(spin.angle.value == doctest::Approx(0));
}
