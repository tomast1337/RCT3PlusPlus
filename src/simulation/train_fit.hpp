// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tracked ride's kind of train, as plain data: what fitting trains of it to a course and standing them there
// needs to know of its cars. The app fills it from the car models it loads.
#pragma once

#include "core/types.hpp"
#include "ovl/ride_train.hpp"
#include "park/object/models.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace rct3::simulation
{

    /// One car design of a kind of train.
    struct CarTraits
    {
        std::optional<rct3::park::object::CarFit> fit { }; ///< How it sits on the track; none: it takes no room
        u32 seats = 0;
        bool arms = false; ///< Whether its riders sit on arms
        ovl::BoatHandling boat_handling { };
    };

    /// A kind of train: its car designs by slot (rct3::park::ride::car_slots), a slot it does not fill left empty.
    struct TrainKind
    {
        std::array<std::optional<CarTraits>, 6> designs { };
        i32 fewest_cars = 1;
        /// How long the track the course's lift car carries is, metres, which no train may outgrow; none where the
        /// course has no lift car.
        std::optional<f32> lift_carries { };
    };

} // namespace rct3::simulation
