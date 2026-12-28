// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/crash.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "physics/body.hpp"
#include "physics/world.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <optional>
#include <variant>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// Thrown level at 20 m/s from 10 m up.
    Wreck thrown()
    {
        return Wreck { .at = { 0, 10, 0 }, .velocity = { 20, 0, 0 }, .spin = { 0, 0, 3 } };
    }

    /// The same as a body: a car 3 m long, tumbling forwards.
    Wreck tumbling()
    {
        physics::Body body = physics::box({ 0, 10, 0 }, { 1, 0, 0, 0 }, { 0.6f, 0.5f, 1.5f }, { 1000 });
        body.grip = 0.5f;
        body.water_drag = { 3 };
        physics::set_moving(&body, { 20, 0, 0 }, { 0, 0, 3 });
        const physics::Frame start = physics::frame_of(&body);
        return Wreck { .at = start.at, .from = start.at, .velocity = { 20, 0, 0 }, .body = std::move(body), .start = start };
    }

    /// Flies `w` in ticks of a quarter of a second for at most `seconds` till `until` holds, or it is gone; the
    /// events it gave, in order, but for none.
    template<typename Until> std::vector<WreckEvent> fly_for(Wreck* w, const WreckSurroundings* around, f32 seconds, Until until)
    {
        std::vector<WreckEvent> events;
        for (f32 t = 0; t < seconds && w->state != WreckState::Gone && !until(); t += 0.25f)
            if (const WreckEvent e = fly(w, 0.25f, around, &builtin_crash_tuning()); e != WreckEvent::None)
                events.push_back(e);
        return events;
    }
} // namespace

TEST_CASE("a wreck falls as it flies on, tumbling")
{
    Wreck w = thrown();
    const WreckSurroundings wreck_surroundings;
    CHECK(fly(&w, 0.5f, &wreck_surroundings, &builtin_crash_tuning()) == WreckEvent::None);
    CHECK(w.at.x == doctest::Approx(10).epsilon(0.01));
    CHECK(w.at.y < 10 - 1);
    CHECK(w.turned != glm::quat(1, 0, 0, 0));
}

TEST_CASE("a wreck bounces the first time it lands and blows up the next")
{
    Wreck w = thrown();
    WreckEvent first = WreckEvent::None;
    const WreckSurroundings open_air;
    for (i32 i = 0; i < 100 && first == WreckEvent::None; ++i)
        first = fly(&w, 0.05f, &open_air, &builtin_crash_tuning());
    CHECK(first == WreckEvent::Bounced);
    CHECK(w.velocity.y > 0);
    CHECK(w.state == WreckState::Flying);
    WreckEvent next = WreckEvent::None;
    for (i32 i = 0; i < 100 && next == WreckEvent::None; ++i)
        next = fly(&w, 0.05f, &open_air, &builtin_crash_tuning());
    CHECK(next == WreckEvent::BlewUp);
    CHECK(w.state == WreckState::Burning);
    CHECK(w.at.y == 0);
}

TEST_CASE("a wreck lands on the ground's own height")
{
    Wreck w = thrown();
    const WreckSurroundings hill { .ground = [](glm::vec2 p) { return p.x > 5 ? 6.0f : 0.0f; } };
    WreckEvent event = WreckEvent::None;
    for (i32 i = 0; i < 100 && event == WreckEvent::None; ++i)
        event = fly(&w, 0.05f, &hill, &builtin_crash_tuning());
    CHECK(event == WreckEvent::Bounced);
    CHECK(w.at.y == 6);
}

TEST_CASE("a wreck blows up on what it hits")
{
    Wreck w = thrown();
    const WreckSurroundings wall { .struck = [](glm::vec3 p) { return p.x > 4; } };
    WreckEvent event = WreckEvent::None;
    for (i32 i = 0; i < 100 && event == WreckEvent::None; ++i)
        event = fly(&w, 0.05f, &wall, &builtin_crash_tuning());
    CHECK(event == WreckEvent::BlewUp);
    CHECK(w.at.x < 6);
    CHECK(w.at.y > 5); // Still up in the air
}

TEST_CASE("a wreck flying too long blows up in the air")
{
    Wreck w = thrown();
    const WreckSurroundings pit { .ground = [](glm::vec2) { return -10000.0f; } };
    f32 seconds = 0;
    while (seconds < 60 && w.state == WreckState::Flying)
    {
        fly(&w, 0.5f, &pit, &builtin_crash_tuning());
        seconds += 0.5f;
    }
    CHECK(w.state == WreckState::Burning);
    CHECK(seconds < 10);
}

TEST_CASE("a wreck burns where it lies for a while, then is gone")
{
    Wreck w = thrown();
    w.state = WreckState::Burning;
    const glm::vec3 lies = w.at;
    const WreckSurroundings wreck_surroundings;
    CHECK(fly(&w, 1, &wreck_surroundings, &builtin_crash_tuning()) == WreckEvent::None);
    CHECK(w.at == lies);
    WreckEvent event = WreckEvent::None;
    for (i32 i = 0; i < 100 && event == WreckEvent::None; ++i)
        event = fly(&w, 0.5f, &wreck_surroundings, &builtin_crash_tuning());
    CHECK(event == WreckEvent::Vanished);
    CHECK(w.state == WreckState::Gone);
    CHECK(fly(&w, 1, &wreck_surroundings, &builtin_crash_tuning()) == WreckEvent::None);
}

TEST_CASE("a tumbling wreck lands, rolls to rest on the ground and blows up there")
{
    Wreck w = tumbling();
    const WreckSurroundings open_air;
    f32 lowest = 10;
    const std::vector<WreckEvent> events = fly_for(&w, &open_air, 30, [&] {
        for (const physics::Point& p : w.body->points)
            lowest = std::min(lowest, p.at.y);
        return w.state != WreckState::Flying;
    });
    CHECK(std::ranges::contains(events, WreckEvent::Bounced));
    CHECK(w.landings >= 1);
    CHECK(events.back() == WreckEvent::BlewUp);
    CHECK(w.state == WreckState::Burning);
    CHECK(w.flying.value < 10); // At rest before its time was up
    CHECK(lowest > -0.2f);      // On the ground, sunk in no more than a little
    CHECK(w.at.y < 1.6f);       // Lying there, whichever side up
    CHECK(w.at.x > 20);         // Having flown on the way it went
    // Burning, it lies still, drawn where it lies.
    const glm::vec3 lies = w.at;
    fly(&w, 1, &open_air, &builtin_crash_tuning());
    CHECK(w.at == lies);
    CHECK(w.body->before.at == physics::frame_of(&*w.body).at);
}

TEST_CASE("a tumbling wreck still in the air after a while blows up there")
{
    Wreck w = tumbling();
    const WreckSurroundings pit { .bodies = { .ground = [](glm::vec3, glm::vec3, std::vector<physics::Triangle>*) { } } };
    fly_for(&w, &pit, 30, [&] { return w.state != WreckState::Flying; });
    CHECK(w.state == WreckState::Burning);
    CHECK(w.flying.value == doctest::Approx(10).epsilon(0.03));
    CHECK(w.at.y < -100);
}

TEST_CASE("a tumbling wreck passes through what stands about its track a moment, then is stopped by what it hits")
{
    // Walls across its way just ahead and further on.
    const auto wall = [](f32 x) {
        return [x](glm::vec3, glm::vec3, std::vector<physics::Triangle>* out) {
            out->push_back({ .a = { x, -1, -50 }, .b = { x, 50, -50 }, .c = { x, -1, 50 } });
            out->push_back({ .a = { x, 50, 50 }, .b = { x, -1, 50 }, .c = { x, 50, -50 } });
        };
    };
    Wreck w = tumbling();
    w.body->grace = { 0.2f };
    const auto near = wall(2);
    const auto far = wall(15);
    const WreckSurroundings walls { .bodies = { .standing = [&](glm::vec3 low, glm::vec3 high, std::vector<physics::Triangle>* out) { near(low, high, out), far(low, high, out); } } };
    fly_for(&w, &walls, 30, [&] { return w.state != WreckState::Flying; });
    CHECK(w.at.x > 2);
    CHECK(w.at.x < 15);
}

TEST_CASE("a tumbling wreck coming down in water splashes once, where it meets the surface")
{
    Wreck w = tumbling();
    const WreckSurroundings lake { .bodies = { .water = [](glm::vec2) { return std::optional<f32> { 1 }; } } };
    std::optional<glm::vec3> splash;
    fly_for(&w, &lake, 30, [&] {
        if (!splash && w.splash)
            splash = w.splash;
        return w.state != WreckState::Flying;
    });
    REQUIRE(splash);
    CHECK(splash->y == 1);
    CHECK(w.splash == splash);      // Not again as it lies under the surface
    CHECK(w.at.x < splash->x + 10); // The water slowed it, from 20 m/s
}

TEST_CASE("a car drawn as its tumbling wreck sits where it left the track till it moves, then moves with it")
{
    Wreck w = tumbling();
    const glm::mat4 place = glm::translate(glm::mat4(1.0f), glm::vec3(0.2f, 9.5f, -1)) * glm::mat4_cast(math::angle_axis(0.4f, { 0, 1, 0 }));
    const glm::mat4 drawn = wrecked(&w, &place, 1);
    for (i32 c = 0; c < 4; ++c)
        for (i32 r = 0; r < 4; ++r)
            CHECK(drawn[c][r] == doctest::Approx(place[c][r]).epsilon(0.001));
    const WreckSurroundings open_air;
    fly(&w, 0.25f, &open_air, &builtin_crash_tuning());
    const glm::vec3 moved = glm::vec3(wrecked(&w, &place, 1)[3]) - glm::vec3(place[3]);
    CHECK(moved.x == doctest::Approx(5).epsilon(0.05));
    CHECK(glm::distance(glm::vec3(wrecked(&w, &place, 0)[3]), glm::vec3(place[3])) < 0.001f); // Drawn as it was before the step
    w.state = WreckState::Gone;
    CHECK(wrecked(&w, &place, 1) == glm::mat4(0.0f));
}

TEST_CASE("the crash numbers come from the data file shipped, and a player's own file changes only those it names")
{
    CrashTuning builtin = builtin_crash_tuning();
    for (const auto& [group, name, into] : crash_tuning_fields(&builtin))
        std::visit([&](const auto* value) { CHECK_MESSAGE(*value > 0, group, " ", name, " set"); }, into);
    const auto own = parse_crash_tuning(R"({ "wreck": { "burns": { "value": 20 }, "landings": 3 } })", &builtin_crash_tuning());
    REQUIRE(own.has_value());
    CHECK(own->burns.value == 20);
    CHECK(own->landings == 3);
    CHECK(own->seen.value == builtin.seen.value);
    CHECK_FALSE(parse_crash_tuning(R"({ "wreck": { "burn": 1 } })", &builtin).has_value());
    CHECK_FALSE(parse_crash_tuning(R"({ "wreck": { "burns": "long" } })", &builtin).has_value());
}
