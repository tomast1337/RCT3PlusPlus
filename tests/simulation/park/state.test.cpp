// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/state.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <limits>

using namespace rct3;

TEST_CASE("a park starts from what its save holds")
{
    save::model::ParkModel park;
    park.has_finance = true;
    park.finance.cash = 123456;
    park.finance.loan = 5000;
    park.has_park = true;
    park.park.guests_in_park.samples = { 41.6f, 10.0f }; // Newest first
    park.park.park_rating.samples = { 250.0f };
    save::model::WorldModel world;
    world.weather = save::model::Weather { };
    world.weather->type = save::model::WeatherType::Cloudy;
    world.weather->forecast = save::model::WeatherType::LightRain;
    world.weather->temperature = { 19.5f };

    const simulation::park::ParkState s = simulation::park::park_state(&park, &world);
    CHECK(s.cash == units::Money { 123456 });
    CHECK(s.loan == units::Money { 5000 });
    CHECK(s.guests == 42);
    REQUIRE(s.rating);
    CHECK(*s.rating == doctest::Approx(0.25f));
    CHECK(s.weather == save::model::WeatherType::Cloudy);
    CHECK(s.forecast == save::model::WeatherType::LightRain);
    CHECK(s.temperature->value == 19.5f);
    CHECK(s.speed == simulation::GameSpeed { });
}

TEST_CASE("a park keeps the temperatures its save gives the weather and the forecast, but not broken ones")
{
    save::model::WorldModel world;
    world.weather = save::model::Weather { };
    world.weather->temperature = { 26 };
    world.weather->forecast_temperature = 17;
    simulation::park::ParkState s = simulation::park::park_state(nullptr, &world);
    REQUIRE(s.weather_warmth);
    CHECK(s.weather_warmth->value == 26);
    REQUIRE(s.forecast_warmth);
    CHECK(s.forecast_warmth->value == 17);

    world.weather->temperature = { std::numeric_limits<f32>::quiet_NaN() };
    world.weather->forecast_temperature = 1e9f;
    s = simulation::park::park_state(nullptr, &world);
    CHECK_FALSE(s.temperature);
    CHECK_FALSE(s.weather_warmth);
    CHECK_FALSE(s.forecast_warmth);
}

TEST_CASE("unlimited money has no amount, and a missing park leaves defaults")
{
    save::model::ParkModel park;
    park.has_finance = true;
    park.finance.flags = save::model::Finance::kUnlimitedCash;
    park.finance.cash = 99;
    const save::model::WorldModel world_model;
    CHECK_FALSE(simulation::park::park_state(&park, &world_model).cash);

    const simulation::park::ParkState none = simulation::park::park_state(nullptr, &world_model);
    CHECK_FALSE(none.cash);
    CHECK_FALSE(none.rating);
    CHECK(none.weather == save::model::WeatherType::Unknown);
    CHECK_FALSE(none.temperature);
}

TEST_CASE("the calendar runs on with game time, a whole day of the clock taking more than a month")
{
    save::model::ParkModel park;
    park.has_clock = true;
    park.clock.time = save::model::GameClock::kUnitsPerMonth * 7 + save::model::GameClock::kUnitsPerWeek * 3; // Last week of the year
    const save::model::WorldModel world_model;
    simulation::park::ParkState s = simulation::park::park_state(&park, &world_model);
    CHECK(s.date.month == 7);
    CHECK(s.date.year == 0);

    // A game hour moves the calendar on by its units; the last week runs out and a new year starts.
    CHECK(simulation::park::pass_time(&s, simulation::kSecondsPerHour * 4) == 1);
    CHECK(s.date.year == 1);
    CHECK(s.date.month == 0);

    // A whole day of the clock is longer than a month of the calendar, shorter than two.
    const f32 before = s.time;
    simulation::park::pass_time(&s, simulation::kSecondsPerHour * simulation::kHoursPerDay);
    CHECK(s.time - before > save::model::GameClock::kUnitsPerMonth);
    CHECK(s.time - before < 2 * save::model::GameClock::kUnitsPerMonth);

    // At normal speed the calendar moves on a unit a second, as the game's date does: a month in six minutes.
    const f32 second = s.time;
    simulation::park::pass_time(&s, 1);
    CHECK(s.time - second == doctest::Approx(1));

    // Paused, nothing moves.
    const f32 paused = s.time;
    CHECK(simulation::park::pass_time(&s, 0) == 0);
    CHECK(s.time == paused);
}

TEST_CASE("weeks are counted from the calendar's start, and a new week rates the park again")
{
    save::model::ParkModel park;
    park.has_clock = true;
    park.clock.zero_time = 50;
    park.clock.time = 50 + save::model::GameClock::kUnitsPerWeek - 10;
    park.has_park = true;
    park.park.park_rating.samples = { 900.0f };
    park.park.flags.raw = static_cast<u32>(save::model::ParkFlag::HarderRating);
    const save::model::WorldModel world_model;
    simulation::park::ParkState s = simulation::park::park_state(&park, &world_model);
    CHECK(s.harder_rating);
    CHECK_FALSE(s.rating_parts);

    // Less than an hour leaves the week; a whole hour starts the next.
    CHECK(simulation::park::pass_time(&s, simulation::kSecondsPerHour / 4) == 0);
    CHECK(simulation::park::pass_time(&s, simulation::kSecondsPerHour) == 1);

    // An empty park scores half its happiness, less the harder rating's share; the rating moves half way there.
    simulation::park::rate_week(&s, { });
    REQUIRE(s.rating_parts);
    CHECK(s.rating_parts->total == 250 - 38);
    REQUIRE(s.rating);
    CHECK(*s.rating == doctest::Approx((0.9f + 0.212f) / 2));
}

TEST_CASE("the date counts its months and years from the calendar's start")
{
    save::model::ParkModel park;
    park.has_clock = true;
    // Started part way into an absolute month, and run for a year, a month and a week since.
    park.clock.zero_time = 1000;
    park.clock.time = 1000 + save::model::GameClock::kUnitsPerYear + save::model::GameClock::kUnitsPerMonth + save::model::GameClock::kUnitsPerWeek;
    const save::model::WorldModel world_model;
    simulation::park::ParkState s = simulation::park::park_state(&park, &world_model);
    CHECK(s.date.year == 1);
    CHECK(s.date.month == 1);
    CHECK(s.date.week == 1);

    // Moving on keeps counting from the start.
    simulation::park::pass_time(&s, simulation::kSecondsPerHour * 4);
    CHECK(s.date.week == 2);
    CHECK(s.date.month == 1);
}
