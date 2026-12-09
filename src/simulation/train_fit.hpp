// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tracked ride's trains: its kind of train as plain data (what fitting trains of it to a course and standing them
// there needs to know of its cars, filled from the car models the app loads), how many trains and cars of it a
// course takes, and where they stand on it.
#pragma once

#include "core/types.hpp"
#include "ovl/ride_train.hpp"
#include "park/object/models.hpp"
#include "park/track/course.hpp"
#include "save/model/rides.hpp"
#include "units/units.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::simulation
{

    /// One car design of a kind of train.
    struct CarTraits
    {
        std::optional<rct3::park::object::CarFit> fit { }; ///< How it sits on the track; none: it takes no room
        u32 seats = 0;
        bool arms = false;    ///< Whether its riders sit on arms
        units::Mass mass { }; ///< Empty, as its file has it
    };

    /// A kind of train, as one tracked ride runs it: its car designs by slot (rct3::park::ride::car_slots), a slot it
    /// does not fill left empty.
    struct TrainKind
    {
        std::string name { };         ///< As the ride's trains are named, without their tag
        std::string overlay_path { }; ///< Of its file, as the ride's trains keep it
        std::string platform { };     ///< The platforms its stations take; empty where it names none
        std::array<std::optional<CarTraits>, 6> designs { };
        i32 fewest_cars = 1;
        i32 most_cars = 1;
        i32 usual_cars = 1; ///< What a new train of it has
        /// How its boats handle on open water; none turning at all where its file does not say.
        ovl::BoatHandling boat_handling { };
        /// How long the track the course's lift car carries is, which no train may outgrow; none where the course has
        /// no lift car.
        std::optional<units::Distance> lift_carries { };
    };

    /// What fitting trains gave: how each car of a train sits on the track (none where no car has a model to stand
    /// it by), and whether riders sit on arms.
    struct FittedTrains
    {
        std::vector<rct3::park::object::CarFit> fits { };
        bool arms = false;
    };

    /// What `train` of `kind` weighs empty: each of its cars and links as heavy as its design.
    [[nodiscard]] units::Mass train_mass(const TrainKind* kind, const save::model::Train* train);

    /// Gives `ride` `trains` trains of `cars` cars of `kind`, named as its first train already is, with their seats.
    /// On `course`, where it has a station, the cars are as many as its shortest station takes (the fewest the kind
    /// allows where even those do not fit), and no train outgrows the track a lift's car carries; a train whose cars
    /// would have no seat gets one more. The trains are as many as the course takes, no more than `most_trains`; a
    /// shuttle runs one. Nothing, and the ride unchanged, when it has no train or no trains or cars are asked for.
    [[nodiscard]] std::optional<FittedTrains> fit_trains(save::model::Ride* ride, const TrainKind* kind, std::optional<const rct3::park::track::TrackCourse&> course, std::optional<u32> most_trains, i32 trains, i32 cars);

    /// Stands `ride`'s trains, their cars fitted as `fits` has them (by car), on `course`: a coaster's spread over its
    /// stations and blocks from where trains set off, those with no room left out with their seats; a pool slide's
    /// first at the station and the rest past the open end; boats back along their dock from its end. Nothing for a
    /// course that runs no train.
    void stand_trains(save::model::Ride* ride, const rct3::park::track::TrackCourse* course, std::span<const rct3::park::object::CarFit> fits);

} // namespace rct3::simulation
