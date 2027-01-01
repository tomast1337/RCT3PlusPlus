// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/weather_cycle.hpp"

#include "core/types.hpp"
#include "simulation/park/state.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <numeric>

using namespace rct3;
using namespace rct3::simulation;
using namespace rct3::simulation::park;

namespace
{
    constexpr f32 kHour = 24; // Calendar units in a game hour, about

    /// Kinds of weather seen over `months` months of `climate`, by save number.
    std::array<i32, kRolledWeathers> season(Climate climate, i32 months)
    {
        ParkState s;
        s.climate = static_cast<i32>(climate);
        auto dice = random::seeded({ 7 });
        std::array<i32, kRolledWeathers> seen { };
        for (i32 m = 0; m < months; ++m)
        {
            s.date.month = m % 8;
            for (i32 h = 0; h < 15 * 24; ++h) // About a month of game hours
            {
                advance_weather(&s, kHour, &dice, false);
                ++seen.at(static_cast<usize>(s.weather));
            }
        }
        return seen;
    }
} // namespace

TEST_CASE("every climate's odds add up to one in every month")
{
    for (i32 c = 0; c < static_cast<i32>(Climate::Count_); ++c)
        for (i32 m = 0; m < 8; ++m)
        {
            const auto odds = climate_month(c, m).odds;
            CHECK(std::accumulate(odds.begin(), odds.end(), 0.0) == doctest::Approx(1.0));
        }
    // An unknown climate is temperate, and months wrap.
    CHECK(climate_month(99, 0).warmth.value == climate_month(0, 0).warmth.value);
    CHECK(climate_month(0, 9).warmth.value == climate_month(0, 1).warmth.value);
}

TEST_CASE("a dry climate never rains and a wet one does")
{
    for (const Climate dry : { Climate::Plains, Climate::Martian, Climate::Desert })
    {
        const auto seen = season(dry, 8);
        CHECK(seen[3] + seen[4] + seen[5] == 0);
    }
    const auto spooky = season(Climate::Spooky, 8);
    CHECK(spooky[3] + spooky[4] > 0);
    CHECK(spooky[5] > 0);
    const auto jungle = season(Climate::Jungle, 8);
    CHECK(jungle[3] + jungle[4] > 0);
    CHECK(jungle[5] > 0);
}

TEST_CASE("the jungle is hottest in May and June and mostly dry")
{
    const auto sunny = [](i32 month) { return weather_temperature(static_cast<i32>(Climate::Jungle), month, save::model::WeatherType::Sunny).value; };
    CHECK(sunny(0) == 26);
    CHECK(sunny(2) == 32);
    CHECK(sunny(3) == 32);
    CHECK(sunny(7) == 22);
    for (i32 m = 0; m < 8; ++m)
    {
        if (m != 2 && m != 3)
            CHECK(sunny(m) < sunny(2));
        const auto odds = climate_month(static_cast<i32>(Climate::Jungle), m).odds;
        CHECK(odds[3] + odds[4] + odds[5] > 0);
        CHECK(odds[3] + odds[4] + odds[5] < 0.25);
    }
}

TEST_CASE("the forecast arrives when the weather's hold runs out, and a new one is rolled")
{
    ParkState s;
    s.weather = save::model::WeatherType::Sunny;
    s.forecast = save::model::WeatherType::HeavyRain;
    s.weather_hold = 10;
    s.temperature = units::Degrees { 20 };
    auto dice = random::seeded({ 3 });
    advance_weather(&s, 5, &dice, false);
    CHECK(s.weather == save::model::WeatherType::Sunny);
    CHECK(s.weather_hold == doctest::Approx(5));
    advance_weather(&s, 6, &dice, false);
    CHECK(s.weather == save::model::WeatherType::HeavyRain);
    CHECK(s.forecast);
    CHECK(s.weather_hold > 0);
}

TEST_CASE("a loaded park's temperatures hold for its weather and its forecast, then the month's and weather's own")
{
    ParkState s;
    s.climate = static_cast<i32>(Climate::Desert);
    s.weather = save::model::WeatherType::Sunny;
    s.forecast = save::model::WeatherType::Sunny;
    s.weather_hold = 500;
    s.temperature = units::Degrees { 12 };
    s.weather_warmth = units::Degrees { 12 };
    s.forecast_warmth = units::Degrees { 8 };
    auto dice = random::seeded({ 5 });
    for (i32 i = 0; i < 400; ++i)
        advance_weather(&s, 1, &dice, false);
    CHECK(s.temperature->value == doctest::Approx(12));
    // The forecast comes with the temperature the park gave it.
    for (i32 i = 0; i < 200 && s.forecast_warmth; ++i)
        advance_weather(&s, 1, &dice, false);
    REQUIRE(s.weather_warmth);
    CHECK(s.weather_warmth->value == 8);
    CHECK_FALSE(s.forecast_warmth);
    // The weather after it brings what the month and weather make it.
    for (i32 i = 0; i < 100000 && s.weather_warmth; ++i)
        advance_weather(&s, 1, &dice, false);
    CHECK_FALSE(s.weather_warmth);
}

TEST_CASE("the temperature eases towards what the weather and month bring")
{
    ParkState s;
    s.climate = static_cast<i32>(Climate::Desert);
    s.weather = save::model::WeatherType::Sunny;
    s.forecast = save::model::WeatherType::Sunny;
    s.weather_hold = 1e6f;
    s.temperature = units::Degrees { 0 };
    auto dice = random::seeded({ 1 });
    const f32 goal = weather_temperature(s.climate, 0, save::model::WeatherType::Sunny).value;
    advance_weather(&s, 1, &dice, false);
    CHECK(s.temperature->value > 0);
    CHECK(s.temperature->value < goal);
    for (i32 i = 0; i < 1000; ++i)
        advance_weather(&s, 1, &dice, false);
    CHECK(s.temperature->value == doctest::Approx(goal));
    CHECK(s.wind >= 0);
    CHECK(s.wind <= 1);
}

TEST_CASE("each kind of weather is a fixed step cooler than a sunny day")
{
    using enum save::model::WeatherType;
    const auto desert = [](save::model::WeatherType type) { return weather_temperature(static_cast<i32>(Climate::Desert), 0, type).value; };
    CHECK(desert(Sunny) == 24);
    CHECK(desert(SunnyCloudy) == 23);
    CHECK(desert(Cloudy) == 22);
    CHECK(desert(LightRain) == 21);
    CHECK(desert(HeavyRain) == 20);
    CHECK(desert(Thunderstorm) == 23);
}

TEST_CASE("new weather holds longer the further the temperature has to move")
{
    const auto hold_after = [](f32 degrees_off) {
        ParkState s;
        s.climate = static_cast<i32>(Climate::Desert);
        s.weather = save::model::WeatherType::Cloudy;
        s.forecast = save::model::WeatherType::Sunny;
        s.weather_hold = 1;
        s.temperature = units::Degrees { weather_temperature(s.climate, 0, save::model::WeatherType::Sunny).value - degrees_off };
        auto dice = random::seeded({ 2 });
        advance_weather(&s, 1, &dice, false);
        return s.weather_hold;
    };
    CHECK(hold_after(0) == doctest::Approx(64));
    CHECK(hold_after(5) == doctest::Approx(84));
}

TEST_CASE("frozen weather stays as it is")
{
    ParkState s;
    s.weather = save::model::WeatherType::LightRain;
    s.forecast = save::model::WeatherType::Sunny;
    s.weather_hold = 1;
    s.temperature = units::Degrees { 14 };
    s.wind = 0.5f;
    auto dice = random::seeded({ 5 });
    advance_weather(&s, 1000, &dice, true);
    CHECK(s.weather == save::model::WeatherType::LightRain);
    CHECK(s.forecast == save::model::WeatherType::Sunny);
    CHECK(s.temperature->value == 14);
    CHECK(s.wind == 0.5f);
}

TEST_CASE("career scenarios are given the climate they have in the original game")
{
    CHECK(career_climate("VanillaHills") == static_cast<i32>(Climate::Desert));
    CHECK(career_climate("GhostTown") == static_cast<i32>(Climate::Plains));
    CHECK(career_climate("ValleyofKings") == static_cast<i32>(Climate::Desert));
    CHECK(career_climate("IslandHopping") == static_cast<i32>(Climate::TropicalIsland));
    CHECK_FALSE(career_climate("NoSuchPark"));
    CHECK_FALSE(career_climate("Atlantis")); // An expansion's park names its own
}
