// SPDX-License-Identifier: GPL-3.0-or-later
//
// The numbers pool slides' cars ride by. All of it is data: assets/simulation/pool_slides.json, where each has a
// note saying what it does and its unit; a player's own copy in their config folder can change any of them. Read
// once as the program starts, then shared by every slide.
#pragma once

#include "core/types.hpp"
#include "units/units.hpp"

#include <array>
#include <expected>
#include <string>
#include <string_view>
#include <tuple>

namespace rct3::simulation
{

    struct SlideTuning
    {
        // Setting off.
        units::Pace leave { };        ///< A car is eased off its platform at
        units::Acceleration ease { }; ///< It is sped up to that by
        // In the trough.
        units::Radians rim { };         ///< Swung this far up an open trough's wall, a car goes over its rim
        units::Distance bend_reach { }; ///< A turn's pull is worked out from the track this far either side of the car
        units::Distance arm { };        ///< From the middle of the swing down to the car, where its shape gives none
        // Booster jets.
        units::Acceleration jet_pull { }; ///< They push a car slower than their speed by
        // Back through the pool to the lift.
        units::Pace wade { };              ///< A car is carried through the pool at
        units::Acceleration wade_drag { }; ///< The water slows a faster car to that by
        // Off an open end.
        units::PerSecond afloat_drag { }; ///< How fast a car afloat slows
        units::Seconds afloat { };        ///< A car is gone this long after it left the track
        units::Distance sink { };         ///< It sinks this far in its last second
        units::Seconds settle { };        ///< A car come down nose first takes this to lie level afloat
        units::Distance wall_search { };  ///< How far along its flight the pool's far wall is looked for
        units::Distance nose { };         ///< From a car's middle to its nose, short of the wall it stops at
    };

    /// Each of `tuning`'s numbers by its group and name in the data file.
    [[nodiscard]] std::array<std::tuple<std::string_view, std::string_view, f32*>, 14> slide_tuning_fields(SlideTuning* tuning);

    /// `base` with the numbers `json` sets; an error for a name it does not know or a value that is not a number.
    [[nodiscard]] std::expected<SlideTuning, std::string> parse_slide_tuning(std::string_view json, const SlideTuning* base);

    /// The numbers every slide rides by: those built in, from the data file shipped with the program, read once,
    /// unless use_slide_tuning has put others in their place.
    [[nodiscard]] const SlideTuning& slide_tuning();

    /// Makes `tuning` the numbers every slide rides by from now on: the player's own, as the program starts.
    void use_slide_tuning(const SlideTuning* tuning);

} // namespace rct3::simulation
