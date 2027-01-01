// SPDX-License-Identifier: GPL-3.0-or-later
//
// Animated rides: the kinds of ride that move by playing animations on a fixed model, such as a
// carousel or a ferris wheel.
#pragma once

#include "core/types.hpp"
#include "ovl/attraction.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace rct3::ovl
{

    /// What a ride's item says it is worth to riders, each an excitement, intensity and nausea: the ratings it always
    /// has, those each circuit of a round adds, those each second of a round adds, and the most the scenery round it
    /// can add. The item keeps them as a list of amounts, each with what it goes by (always, circuits, seconds,
    /// scenery and some others) and a scale; amounts that count only under a condition, or go by anything else, are
    /// left out. Summed up so, with the circuits run, they give the ratings saved parks hold for flat rides.
    struct RideRatingItems
    {
        std::array<f32, 3> fixed { };
        std::array<f32, 3> per_circuit { };
        std::array<f32, 3> per_second { };
        std::array<f32, 3> scenery { };
    };

    struct AnimatedRide
    {
        AttractionInfo info;
        /// "spl" items, version 4 and 5 files only. Empty slots are normal. Version 1 files keep their
        /// splines in a part of the item that is not read.
        std::array<std::string_view, 4> splines;
        /// Guests the ride makes room for in the park while it is open and working.
        std::optional<u32> guests;
        std::optional<u8> seating; ///< How its riders sit; nothing when the item does not say
        /// Nothing when the item has no list of amounts, or one that does not read as such.
        std::optional<RideRatingItems> ratings;
    };

    struct AnimatedRideItem
    {
        std::string_view name;            ///< Symbol name without the tag
        std::optional<AnimatedRide> ride; ///< Nothing when the start of the record does not fit its block
    };

    /// Animated rides of one part of an overlay: pointer symbols tagged "anr". Only the start of each item,
    /// the guests it makes room for and what it is worth to riders are read. The rest holds a variable amount of data (animation sets, effects, texture references) that
    /// is not interpreted yet. Views in the result point into the overlay's bytes.
    [[nodiscard]] std::vector<AnimatedRideItem> read_animated_rides(const Overlay* overlay, const Part* part);

} // namespace rct3::ovl
