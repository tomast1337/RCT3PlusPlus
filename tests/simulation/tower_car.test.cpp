// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/tower_car.hpp"

#include "simulation/coaster.hpp"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A tower 65 m tall straight up: its base, a station 5 m tall, and its shaft. The car's front waits at the
    /// station's top.
    Coaster tower()
    {
        Coaster c;
        c.distance = { 0, 5, 65 };
        c.height = { 0, 5, 65 };
        c.kinds = { Stretch::Station, Stretch::Plain, Stretch::Plain };
        c.train_length = 3;
        c.start = 5;
        c.at = 5;
        c.shuttle = Shuttle::UpAndDown;
        c.fixed_speed = 4;
        c.top_wait = { 10 };
        c.top_short = { 0.5f };
        c.running = true;
        return c;
    }
} // namespace

TEST_CASE("a tower's car climbs at the ride's speed, waits at the top and comes back down to where it set off")
{
    Coaster c = tower();
    f32 fastest = 0;
    f32 highest = 0;
    f32 waited = 0; // Seconds stopped up the tower
    bool back = false;
    for (i32 i = 0; i < 2000 && !back; ++i)
    {
        back = drive(&c, 0.05f);
        fastest = std::max(fastest, std::abs(c.speed));
        highest = std::max(highest, c.at);
        waited += c.speed == 0 && c.at > 10 ? 0.05f : 0;
    }
    CHECK(back);
    CHECK_FALSE(c.running);
    CHECK(c.at == 5);
    CHECK(c.travelled == 0);
    CHECK(fastest == doctest::Approx(4));
    CHECK(highest == doctest::Approx(64.5f)); // Its front stops short of the track's end
    CHECK(waited == doctest::Approx(10).epsilon(0.02));
}

TEST_CASE("a tower's car eases off where it set off and slows to a crawl coming in")
{
    Coaster c = tower();
    c.top_wait = { };
    drive(&c, 0.05f);
    CHECK(c.speed == doctest::Approx(0.8f)); // A fifth of the ride's speed
    // 4 m out it is at full speed.
    while (c.at < 9.5f)
        drive(&c, 0.05f);
    CHECK(c.speed == doctest::Approx(4));
    // A metre short of the top it is slowing.
    while (c.at < 63.5f)
        drive(&c, 0.05f);
    CHECK(c.speed > 0);
    CHECK(c.speed < 3);
    // Coming down it goes the other way, as fast.
    for (i32 i = 0; i < 200 && c.at > 30; ++i)
        drive(&c, 0.05f);
    CHECK(c.speed == doctest::Approx(-4));
}

TEST_CASE("a tower's car with no speed of its own goes at the ride's lift speed, no faster than it")
{
    Coaster c = tower();
    c.fixed_speed.reset();
    c.lift_speed = 1;
    f32 fastest = 0;
    for (i32 i = 0; i < 4000 && c.running; ++i)
    {
        drive(&c, 0.05f);
        fastest = std::max(fastest, std::abs(c.speed));
    }
    CHECK(fastest == doctest::Approx(1));
}

TEST_CASE("an elevator's car stops at the station at the top of its tower, then goes back down to the foot")
{
    Coaster c = tower();
    c.top_wait = { };
    c.stops = { 60 };
    bool back = false;
    for (i32 i = 0; i < 2000 && c.running; ++i)
        back = drive(&c, 0.05f);
    CHECK_FALSE(back);
    CHECK(c.at == doctest::Approx(64.5f));
    CHECK(standing_at(&c) == 1u);
    // Sent off again, it comes down and its run is over at the foot.
    c.running = true;
    for (i32 i = 0; i < 2000 && c.running; ++i)
        back = drive(&c, 0.05f);
    CHECK(back);
    CHECK(c.at == 5);
    CHECK(standing_at(&c) == 0u);
    CHECK(c.next_stop == 0);
}
