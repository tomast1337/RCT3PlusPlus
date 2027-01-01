// SPDX-License-Identifier: GPL-3.0-or-later
//
// The weather as it moves on by itself. Each park has a climate, kept in its save; for every month of the
// season the climate says how warm it is and how likely each kind of weather is. The coming weather, the
// forecast, is rolled ahead: the weather now holds for a while, then the forecast arrives and the next one is
// rolled. The temperature eases towards what the weather and the month make it, and the wind wanders,
// stronger in bad weather. Snow never comes by itself. A park loaded keeps the temperatures its save gives the
// weather now and the forecast, until another weather comes.
//
// The climates' warmth and odds, how long weather holds and how fast the temperature follows are measured from
// saves the original game wrote in its base career parks. The climates none of them has, and the wind, are
// chosen by eye.
#pragma once

#include "core/types.hpp"
#include "random/generator.hpp"
#include "save/model/world.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace rct3::simulation
{

    namespace park
    {
        struct ParkState;
    } // namespace park

    /// The climates a park file can name, in the order of the scenario editor's list.
    enum class Climate : i32
    {
        Temperate,
        Spooky,
        Plains,
        Martian,
        Winter,
        Desert,
        TropicalIsland,
        MountainRange,
        AlpineForest,
        Jungle,
        Count_,
    };

    /// The kinds the weather moves between by itself: sunny to thunderstorm, by their save numbers.
    inline constexpr usize kRolledWeathers = 6;

    /// What a climate is like in one month.
    struct ClimateMonth
    {
        units::Degrees warmth { };                 ///< On a sunny day
        std::array<f64, kRolledWeathers> odds { }; ///< Of each kind, sunny first; they add up to 1
    };

    /// Climate `climate` (a park file's number; an unknown one is temperate) in month `month`, 0 March to 7
    /// October (other numbers wrap).
    [[nodiscard]] ClimateMonth climate_month(i32 climate, i32 month);

    /// The temperature weather `type` brings in month `month` of `climate`.
    [[nodiscard]] units::Degrees weather_temperature(i32 climate, i32 month, save::model::WeatherType type);

    /// The climate the original game's career scenario `scenario` (by its id) is played in; none for any other
    /// park, which keeps its file's.
    [[nodiscard]] std::optional<i32> career_climate(std::string_view scenario);

    /// Moves the weather on by `units` of calendar time, rolling forecasts with `dice`. Nothing changes while
    /// `frozen` (the Disable weather option).
    void advance_weather(park::ParkState* state, f32 units, random::RandomState* dice, bool frozen);

} // namespace rct3::simulation
