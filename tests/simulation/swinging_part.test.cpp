// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/swinging_part.hpp"

#include "core/types.hpp"

#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A suspended car's seat swinging side to side about the car's forward line, from a pivot 1.5 m up.
    SwingingPart sideways()
    {
        return { .line = { 0, 0, 1 }, .arm = { 1.5f }, .damping = { 1 }, .pull = { 1 } };
    }

    /// The car heading +Z, level.
    const glm::mat3 kLevel { 1.0f };

    /// Where the part hangs, from its pivot, swung by `angle` about +Z from straight down.
    glm::vec3 hang(f32 angle)
    {
        return glm::mat3(glm::rotate(glm::mat4(1.0f), angle, glm::vec3(0, 0, 1))) * glm::vec3(0, -1, 0);
    }

    /// Steps `swing` of `part` on by a twentieth of a second, its car going at 10 m/s with `axes` and `acceleration`.
    void step(Swing* swing, const SwingingPart* part, glm::mat3 axes, glm::vec3 acceleration)
    {
        const SwingCar car { .axes = axes, .acceleration = acceleration, .speed = { 10 } };
        swing_on(swing, part, &car, 0.05f);
    }

    void run(Swing* swing, const SwingingPart* part, glm::vec3 acceleration, f32 seconds)
    {
        for (f32 t = 0; t < seconds; t += 0.05f)
            step(swing, part, kLevel, acceleration);
    }
} // namespace

TEST_CASE("a swinging part at rest on a standing car hangs straight down")
{
    Swing swing;
    const auto swinging_part = sideways();
    run(&swing, &swinging_part, glm::vec3(0.0f), 10);
    CHECK(swing.angle.value == doctest::Approx(0));
    CHECK(swing.rate.value == doctest::Approx(0));
}

TEST_CASE("in a steady turn a swinging part swings out of it, as far as the turn's pull against gravity")
{
    // Turning left at 5 m/s² towards the turn's middle, at +X: it settles hanging along gravity less that pull.
    for (const f32 pull : { 1.0f, 0.5f })
    {
        CAPTURE(pull);
        SwingingPart part = sideways();
        part.pull = { pull };
        Swing swing;
        run(&swing, &part, { 5, 0, 0 }, 20);
        const f32 expected = std::atan(pull * 5 / units::kGravity.value);
        CHECK(std::abs(swing.angle.value) == doctest::Approx(expected).epsilon(1e-3));
        CHECK(hang(swing.angle.value).x < 0); // Out, away from the turn's middle
        CHECK(std::abs(swing.rate.value) < 1e-3f);
    }
}

TEST_CASE("a swinging part's damping makes it settle, and faster the more it has")
{
    const auto left_after = [](f32 damping) {
        SwingingPart part = sideways();
        part.damping = { damping };
        Swing swing { .angle = { 0.6f } };
        run(&swing, &part, glm::vec3(0.0f), 3);
        // How far it would swing out from here: its angle, and its turning as an angle at its swing's pace.
        const f32 pace = std::sqrt(part.arm.value * units::kGravity.value);
        return std::hypot(swing.angle.value, swing.rate.value / pace);
    };
    CHECK(left_after(2) < 0.05f);
    CHECK(left_after(2) < left_after(0.2f));
    CHECK(left_after(0.2f) < 0.6f);
}

TEST_CASE("a swinging part's centring draws it back to rest even against a turn's pull")
{
    SwingingPart part = sideways();
    part.centring = { 4 };
    Swing swing;
    run(&swing, &part, { 5, 0, 0 }, 20);
    CHECK(std::abs(swing.angle.value) < 0.9f * std::atan(5 / units::kGravity.value));
}

TEST_CASE("a swinging part swings no further than its furthest angle, and turns no faster than its fastest")
{
    SwingingPart part = sideways();
    part.furthest = units::Radians { 0.3f };
    part.fastest = units::TurnRate { 0.5f };
    Swing swing;
    for (i32 k = 0; k < 400; ++k)
    {
        step(&swing, &part, kLevel, { 20, 0, 0 });
        CHECK(std::abs(swing.angle.value) <= 0.3f + 1e-6f);
        CHECK(std::abs(swing.rate.value) <= 0.5f + 1e-6f);
    }
    CHECK(std::abs(swing.angle.value) == doctest::Approx(0.3f));
}

TEST_CASE("a swinging part's bearing friction stops a slow swing dead rather than turning it back")
{
    SwingingPart part = sideways();
    part.damping = { };
    part.friction = 0.5f;
    Swing swing { .angle = { 0.05f }, .rate = { 0.01f } };
    step(&swing, &part, kLevel, glm::vec3(0.0f));
    CHECK(swing.rate.value == 0);
}

TEST_CASE("a part swinging forward and back swings back as its car speeds up, and hangs level up a slope")
{
    SwingingPart part = sideways();
    part.line = { 1, 0, 0 };
    Swing swing;
    run(&swing, &part, { 0, 0, 3 }, 20);
    const glm::vec3 hung = glm::mat3(glm::rotate(glm::mat4(1.0f), swing.angle.value, glm::vec3(1, 0, 0))) * glm::vec3(0, -1, 0);
    CHECK(hung.z < 0); // Behind its pivot
    CHECK(std::abs(swing.angle.value) == doctest::Approx(std::atan(3 / units::kGravity.value)).epsilon(1e-3));
    // Standing on a slope, its rest is level: it does not swing.
    Swing still;
    const glm::mat3 climbing(glm::rotate(glm::mat4(1.0f), -0.4f, glm::vec3(1, 0, 0)));
    for (i32 k = 0; k < 100; ++k)
        step(&still, &part, climbing, glm::vec3(0.0f));
    CHECK(still.angle.value == doctest::Approx(0));
}

TEST_CASE("a part sprung to its car rests on the car, banked with it")
{
    SwingingPart part = sideways();
    part.spring = 50;
    Swing swing;
    const glm::mat3 banked(glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0, 0, 1)));
    for (i32 k = 0; k < 400; ++k)
        step(&swing, &part, banked, glm::vec3(0.0f));
    // Gravity pulls it towards straight down, half a radian off the car's own down; the spring holds it near the car.
    CHECK(std::abs(swing.angle.value) < 0.5f);
    CHECK(std::abs(swing.angle.value) > 0.01f);
}

TEST_CASE("a swinging part slow near rest stops there")
{
    const auto part = sideways();
    Swing near { .angle = { 0.005f }, .rate = { 0.005f } };
    step(&near, &part, kLevel, glm::vec3(0.0f));
    CHECK(near.angle.value == 0);
    CHECK(near.rate.value == 0);
    // Further out, or quicker, it swings on.
    Swing out { .angle = { 0.05f }, .rate = { 0.005f } };
    step(&out, &part, kLevel, glm::vec3(0.0f));
    CHECK(out.angle.value != 0);
}

TEST_CASE("a sprung part is held to its car harder the slower its car goes")
{
    SwingingPart part = sideways();
    part.spring = 50;
    const glm::mat3 banked(glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0, 0, 1)));
    const auto settled_at = [&](f32 speed) {
        Swing swing;
        const SwingCar car { .axes = banked, .speed = { speed } };
        for (i32 k = 0; k < 400; ++k)
            swing_on(&swing, &part, &car, 0.05f);
        return std::abs(swing.angle.value);
    };
    CHECK(settled_at(0.05f) < settled_at(0.7f));
    CHECK(settled_at(0.7f) < settled_at(10));
}

TEST_CASE("a part held at stops only hangs on a lift chain, brakes or a station")
{
    SwingingPart part = sideways();
    part.friction = 0.1f;
    part.held_at_stops = true;
    const auto swung_by_turn = [&](SwingGround ground) {
        Swing swing;
        const SwingCar car { .acceleration = { 5, 0, 0 }, .speed = { 10 }, .ground = ground };
        for (i32 k = 0; k < 200; ++k)
            swing_on(&swing, &part, &car, 0.05f);
        return std::abs(swing.angle.value);
    };
    CHECK(swung_by_turn(SwingGround::Stop) == 0);
    CHECK(swung_by_turn(SwingGround::Track) > 0.05f);
    // Another car's part swings there too.
    part.held_at_stops = false;
    CHECK(swung_by_turn(SwingGround::Stop) > 0.05f);
}

TEST_CASE("parts hung on a swinging part swing it quicker, as far")
{
    SwingingPart light = sideways();
    SwingingPart loaded = sideways();
    loaded.load = 9;
    Swing a, b;
    run(&a, &light, { 5, 0, 0 }, 0.2f);
    run(&b, &loaded, { 5, 0, 0 }, 0.2f);
    CHECK(std::abs(b.angle.value) > 2 * std::abs(a.angle.value));
    run(&a, &light, { 5, 0, 0 }, 20);
    run(&b, &loaded, { 5, 0, 0 }, 20);
    CHECK(std::abs(b.angle.value) == doctest::Approx(std::abs(a.angle.value)).epsilon(1e-2));
}

TEST_CASE("a part the track turns reaches its piece's angle as its car leaves the piece, whatever turns the car")
{
    // A seat turning forward and back about the car's right, on a ride whose track turns it: a quarter turn
    // to go, a second from the piece's end; banked hard and thrown out of a turn, none of which moves it.
    const SwingingPart seat { .line = { 1, 0, 0 }, .damping = { 4 }, .pull = { 1 }, .turned_by_track = true };
    const glm::mat3 banked(glm::rotate(glm::mat4(1.0f), 1.0f, glm::vec3(0, 0, 1)));
    Swing swing;
    constexpr f32 kStep = 0.05f;
    for (f32 t = 0; t < 1 - kStep / 2; t += kStep)
    {
        const SwingCar car { .axes = banked, .acceleration = { 20, 0, 0 }, .speed = { 10 }, .turn = { .to = { 1.5f }, .left = { 1 - t } } };
        swing_on(&swing, &seat, &car, kStep);
    }
    CHECK(swing.angle.value == doctest::Approx(1.5f).epsilon(0.05));

    // Standing, with the piece's end out of reach, it barely turns on once its last step's turn is taken.
    const SwingCar standing { .speed = { 0 }, .turn = { .to = { 0 }, .left = { 1e6f } } };
    swing_on(&swing, &seat, &standing, kStep);
    const f32 was = swing.angle.value;
    swing_on(&swing, &seat, &standing, kStep);
    CHECK(swing.angle.value == doctest::Approx(was).epsilon(0.01));

    // Set past a half turn, it keeps on turning round: its angle stays within a half turn either way.
    Swing round;
    for (i32 i = 0; i < 100; ++i)
    {
        const SwingCar car { .speed = { 10 }, .turn = { .to = { 7.0f }, .left = { 0.5f } } };
        swing_on(&round, &seat, &car, kStep);
        CHECK(std::abs(round.angle.value) <= 3.1416f);
    }
    CHECK(round.rate.value > 0);
}
