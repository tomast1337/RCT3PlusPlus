// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/weather_cycle.hpp"

#include "core/types.hpp"
#include "simulation/park/state.hpp"
#include "simulation/random_events.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <utility>

namespace rct3::simulation
{

    namespace
    {
        constexpr usize kMonths = 8;

        using KindOdds = std::array<f64, kRolledWeathers>; ///< Weights of the kinds, sunny first

        /// A climate through the season, March to October.
        struct ClimateShape
        {
            std::array<units::Degrees, kMonths> warmth; ///< On a sunny day
            std::array<KindOdds, kMonths> odds;
        };

        /// A climate no career park has, so there was nothing to measure: chosen by eye from its name.
        struct EyedClimate
        {
            std::array<units::Degrees, kMonths> warmth; ///< On a sunny day
            std::array<f64, kMonths> wet;               ///< Share of rolls that rain
            f64 storm = 0;                              ///< Share of the rain that comes as thunderstorms
            f64 cloud = 0;                              ///< Share of the dry weather that is not plain sunny
        };

        constexpr ClimateShape by_eye(EyedClimate c)
        {
            constexpr f64 kLightShare = 0.6; // Of the rain that is not a storm. Chosen by eye
            ClimateShape shape { .warmth = c.warmth, .odds = { } };
            for (usize m = 0; m < kMonths; ++m)
            {
                const f64 wet = c.wet[m];
                const f64 dry = 1 - wet;
                const f64 rain = wet * (1 - c.storm);
                shape.odds[m] = { dry * (1 - c.cloud), dry * c.cloud / 2, dry * c.cloud / 2, rain * kLightShare, rain * (1 - kLightShare), wet * c.storm };
            }
            return shape;
        }

        // Measured from saves the original game wrote in its 18 base career parks: each keeps its forecast's kind and
        // temperature and the time left until it comes, which dates the roll to its month. The warmth is the same in
        // every forecast of a climate and month. The odds are percentages of the kinds seen, from 19 to 458 forecasts a
        // month, so good to a few points; rounded, a month may not add up to 100. Mountain range is seen in one park.
        // Jungle is measured the same way in the three expansion parks that have it (Aqua Mountain, Insect World and Lost
        // Land of the Dinosaurs), from 61 to 105 forecasts a month, so its odds are good to about ten points. No career
        // park has winter or alpine forest.
        constexpr std::array<ClimateShape, static_cast<usize>(Climate::Count_)> kClimates { {
            // Temperate
            { .warmth = { 17, 19, 20, 22, 24, 26, 22, 19 },
              .odds = { {
                  { 14, 33, 28, 10, 15, 0 },
                  { 29, 27, 24, 10, 10, 0 },
                  { 30, 30, 34, 7, 0, 0 },
                  { 52, 13, 30, 4, 0, 0 },
                  { 82, 8, 9, 0, 0, 0 },
                  { 87, 2, 11, 0, 0, 0 },
                  { 42, 26, 26, 5, 0, 0 },
                  { 7, 56, 37, 0, 0, 0 },
              } } },
            // Spooky
            { .warmth = { 17, 20, 22, 24, 21, 20, 17, 17 },
              .odds = { {
                  { 0, 35, 27, 0, 0, 38 },
                  { 0, 22, 26, 19, 0, 34 },
                  { 0, 23, 40, 15, 0, 23 },
                  { 18, 26, 36, 12, 0, 8 },
                  { 2, 23, 34, 32, 9, 0 },
                  { 0, 0, 34, 40, 17, 9 },
                  { 0, 0, 34, 45, 9, 13 },
                  { 0, 0, 53, 0, 0, 47 },
              } } },
            // Plains
            { .warmth = { 9, 20, 22, 27, 27, 22, 30, 12 },
              .odds = { {
                  { 43, 17, 40, 0, 0, 0 },
                  { 53, 15, 32, 0, 0, 0 },
                  { 56, 12, 32, 0, 0, 0 },
                  { 44, 12, 44, 0, 0, 0 },
                  { 45, 13, 42, 0, 0, 0 },
                  { 46, 13, 40, 0, 0, 0 },
                  { 48, 13, 39, 0, 0, 0 },
                  { 53, 31, 16, 0, 0, 0 },
              } } },
            // Martian
            { .warmth = { 34, 37, 38, 39, 39, 37, 36, 35 },
              .odds = { {
                  { 68, 0, 32, 0, 0, 0 },
                  { 63, 0, 37, 0, 0, 0 },
                  { 72, 0, 28, 0, 0, 0 },
                  { 65, 0, 35, 0, 0, 0 },
                  { 58, 0, 42, 0, 0, 0 },
                  { 71, 0, 29, 0, 0, 0 },
                  { 76, 0, 24, 0, 0, 0 },
                  { 36, 0, 64, 0, 0, 0 },
              } } },
            // Winter
            by_eye({ .warmth = { 0, 3, 6, 9, 10, 8, 4, 1 }, .wet = { 0.25, 0.25, 0.2, 0.2, 0.2, 0.2, 0.25, 0.3 }, .storm = 0, .cloud = 0.6 }),
            // Desert
            { .warmth = { 24, 25, 26, 27, 27, 27, 26, 25 },
              .odds = { {
                  { 54, 0, 46, 0, 0, 0 },
                  { 63, 0, 37, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 77, 0, 23, 0, 0, 0 },
              } } },
            // Tropical island
            { .warmth = { 22, 24, 26, 28, 30, 28, 26, 24 },
              .odds = { {
                  { 54, 0, 46, 0, 0, 0 },
                  { 70, 0, 30, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 100, 0, 0, 0, 0, 0 },
                  { 2, 35, 33, 26, 4, 0 },
                  { 9, 34, 36, 15, 6, 0 },
                  { 2, 41, 36, 18, 3, 0 },
                  { 53, 0, 47, 0, 0, 0 },
              } } },
            // Mountain range
            { .warmth = { 17, 19, 22, 23, 23, 23, 20, 17 },
              .odds = { {
                  { 5, 29, 44, 14, 4, 5 },
                  { 29, 29, 26, 5, 5, 6 },
                  { 50, 38, 11, 2, 0, 0 },
                  { 54, 32, 9, 5, 0, 0 },
                  { 65, 22, 3, 11, 0, 0 },
                  { 58, 36, 4, 2, 0, 0 },
                  { 53, 21, 25, 1, 0, 0 },
                  { 21, 17, 54, 8, 0, 0 },
              } } },
            // Alpine forest
            by_eye({ .warmth = { 12, 15, 19, 22, 23, 21, 17, 13 }, .wet = { 0.45, 0.4, 0.35, 0.3, 0.3, 0.35, 0.4, 0.45 }, .storm = 0.2, .cloud = 0.6 }),
            // Jungle
            { .warmth = { 26, 29, 32, 32, 30, 27, 24, 22 },
              .odds = { {
                  { 23, 22, 49, 5, 1, 0 },
                  { 22, 25, 42, 4, 6, 0 },
                  { 49, 11, 33, 4, 4, 0 },
                  { 49, 5, 30, 6, 5, 6 },
                  { 17, 33, 29, 7, 9, 5 },
                  { 29, 26, 27, 12, 5, 0 },
                  { 26, 26, 37, 8, 4, 0 },
                  { 23, 33, 41, 3, 0, 0 },
              } } },
        } };

        /// Degrees each kind adds to a sunny day, sunny first. Measured from the same saves, alike in every climate.
        constexpr std::array<f32, kRolledWeathers> kKindWarmth { 0, -1, -2, -3, -4, -1 };

        // Measured from the same saves: a forecast waits 60 units, then the change to it takes 4, and 4 more for each
        // degree between the two. Here the new weather comes at once, and its hold covers the change.
        constexpr f32 kHold = 64;           ///< Calendar units weather holds when the temperature stays
        constexpr f32 kUnitsPerDegree = 4;  ///< Calendar units the temperature takes to move a degree
        constexpr f32 kWindStep = 1;        ///< Calendar units between the wind's changes of mind
        constexpr f32 kGust = 0.02f;        ///< How far each step may push the wind's change. Chosen by eye
        constexpr f32 kWindCalm = 0.15f;    ///< Share of the change lost each step, so the wind does not run away
        constexpr f32 kWindPull = 0.03f;    ///< Share of the way to the weather's usual wind made each step
        constexpr f32 kWindMostSteps = 600; ///< Steps taken at most in one go; a longer jump settles the rest at once

        /// How hard the wind usually blows in each kind, 0 calm to 1 strong, sunny first. Chosen by eye.
        constexpr std::array<f32, kRolledWeathers> kKindWind { 0.2f, 0.3f, 0.35f, 0.4f, 0.6f, 0.85f };

        const ClimateShape& shape(i32 climate)
        {
            const bool known = climate >= 0 && climate < static_cast<i32>(Climate::Count_);
            return kClimates[known ? static_cast<usize>(climate) : 0];
        }

        usize month_index(i32 month)
        {
            return static_cast<usize>(((month % static_cast<i32>(kMonths)) + static_cast<i32>(kMonths)) % static_cast<i32>(kMonths));
        }

        /// The kind's place among the rolled kinds; snow and unknown weather count as cloudy.
        usize kind_index(save::model::WeatherType type)
        {
            const auto i = static_cast<i32>(type);
            return i >= 0 && i < static_cast<i32>(kRolledWeathers) ? static_cast<usize>(i) : static_cast<usize>(save::model::WeatherType::Cloudy);
        }

        save::model::WeatherType roll(i32 climate, i32 month, random::RandomState* dice)
        {
            const ClimateMonth m = climate_month(climate, month);
            const auto picked = pick_weighted(dice, m.odds);
            return static_cast<save::model::WeatherType>(picked.value_or(0));
        }

        /// How long the weather that has just come holds, with the change of temperature it brings.
        f32 hold(const park::ParkState* state)
        {
            const units::Degrees goal = state->weather_warmth.value_or(weather_temperature(state->climate, state->date.month, state->weather));
            const f32 change = state->temperature ? std::abs(goal.value - state->temperature->value) : 0.0f;
            return kHold + kUnitsPerDegree * change;
        }

    } // namespace

    ClimateMonth climate_month(i32 climate, i32 month)
    {
        const ClimateShape& c = shape(climate);
        const usize m = month_index(month);
        ClimateMonth out { .warmth = c.warmth[m], .odds = c.odds[m] };
        const f64 sum = std::accumulate(out.odds.begin(), out.odds.end(), 0.0);
        for (f64& share : out.odds)
            share /= sum;
        return out;
    }

    units::Degrees weather_temperature(i32 climate, i32 month, save::model::WeatherType type)
    {
        return { shape(climate).warmth[month_index(month)].value + kKindWarmth[kind_index(type)] };
    }

    std::optional<i32> career_climate(std::string_view scenario)
    {
        // The original game's career park files all name the same climate, but in play each park has one of its own,
        // which the game puts back when a save is loaded. Measured: these are the climates in saves the game wrote in
        // each park, and not all fit their name here. The expansions' files name fitting climates of their own.
        using enum Climate;
        constexpr std::array<std::pair<std::string_view, Climate>, 18> kCareer { {
            { "VanillaHills", Desert },
            { "GoKarts", Plains },
            { "NationalTreasure", Temperate },
            { "MovieBacklot", Temperate },
            { "BroomLake", Martian },
            { "CliffCanyon", Martian },
            { "FrightNight", Spooky },
            { "GhostTown", Plains },
            { "Goldrush", Desert },
            { "WaterTemple", TropicalIsland },
            { "OkCorral", Plains },
            { "IslandHopping", TropicalIsland },
            { "LaLaLand", Temperate },
            { "MountainRange", MountainRange },
            { "Transylvania", Spooky },
            { "ParadiseIsland", TropicalIsland },
            { "TheMoneyPit", Temperate },
            { "ValleyofKings", Desert },
        } };
        const auto found = std::ranges::find(kCareer, scenario, &std::pair<std::string_view, Climate>::first);
        if (found == kCareer.end())
            return std::nullopt;
        return static_cast<i32>(found->second);
    }

    void advance_weather(park::ParkState* state, f32 units, random::RandomState* dice, bool frozen)
    {
        if (frozen || !(units > 0))
            return;
        const i32 month = state->date.month;
        // A park without weather starts with some, and with its forecast.
        if (state->weather == save::model::WeatherType::Unknown)
            state->weather = roll(state->climate, month, dice);
        if (!state->forecast || *state->forecast == save::model::WeatherType::Unknown)
        {
            state->forecast = roll(state->climate, month, dice);
            state->weather_hold = hold(state);
        }

        state->weather_hold -= units;
        if (state->weather_hold <= 0)
        {
            state->weather = *state->forecast;
            state->weather_warmth = std::exchange(state->forecast_warmth, std::nullopt);
            state->forecast = roll(state->climate, month, dice);
            state->weather_hold = std::max(state->weather_hold + hold(state), 0.0f);
        }

        // The temperature follows the weather and the month.
        const f32 goal = state->weather_warmth.value_or(weather_temperature(state->climate, month, state->weather)).value;
        const f32 now = state->temperature ? state->temperature->value : goal;
        const f32 step = units / kUnitsPerDegree;
        state->temperature = units::Degrees { std::abs(goal - now) <= step ? goal : now + std::copysign(step, goal - now) };

        // The wind wanders round what the weather usually blows, a step at a time.
        state->wind_wait -= units;
        const f32 steps = std::min(std::ceil(-state->wind_wait / kWindStep), kWindMostSteps);
        if (steps > 0)
        {
            const f32 usual = kKindWind[kind_index(state->weather)];
            for (i32 i = 0; i < static_cast<i32>(steps); ++i)
            {
                state->wind_change += static_cast<f32>(random::between(dice, -1.0, 1.0)) * kGust - state->wind_change * kWindCalm;
                state->wind = std::clamp(state->wind + state->wind_change + (usual - state->wind) * kWindPull, 0.0f, 1.0f);
            }
            state->wind_wait = std::max(state->wind_wait + steps * kWindStep, 0.0f);
        }
    }

} // namespace rct3::simulation
