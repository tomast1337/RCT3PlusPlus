// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/train_fit.hpp"

#include "core/types.hpp"
#include "park/track/course.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;

namespace
{
    /// A closed course of `pieces` pieces 10 m long along x, its first a station.
    park::track::TrackCourse loop(i32 pieces)
    {
        park::track::TrackCourse c;
        for (i32 i = 0; i <= pieces; ++i)
        {
            c.points.push_back({ static_cast<f32>(i) * 10, 0, 0 });
            c.distance.push_back(static_cast<f32>(i) * 10);
            c.kinds.push_back(i == 0 ? park::track::CourseKind::Station : park::track::CourseKind::Plain);
        }
        c.closed = true;
        return c;
    }

    /// A seatless front car 3 m long and middle cars 2 m long with four seats each.
    simulation::TrainKind invented_kind()
    {
        simulation::TrainKind kind;
        kind.designs[0] = simulation::CarTraits { .fit = park::object::CarFit { .length = 3 } };
        kind.designs[2] = simulation::CarTraits { .fit = park::object::CarFit { .length = 2 }, .seats = 4 };
        return kind;
    }

    save::model::Ride ride_with_a_train()
    {
        save::model::Ride ride;
        ride.kind = save::model::RideKind::Tracked;
        ride.trains.push_back({ .symbol = "Invented:rit", .overlay_path = "Cars/Invented" });
        return ride;
    }
} // namespace

TEST_CASE("a train gets as many cars as its station takes, and the course as many trains as it has room for")
{
    const park::track::TrackCourse course = loop(10);
    save::model::Ride ride = ride_with_a_train();
    // Four cars (3 + 2 + 2 + 2) fill 9 of the 10 m station; trains of 9 and their gap fill half the 100 m course four times.
    const auto train_kind = invented_kind();
    const auto fitted = simulation::fit_trains(&ride, &train_kind, course, std::nullopt, 6, 6);
    REQUIRE(fitted);
    CHECK(fitted->fits.size() == 4);
    CHECK_FALSE(fitted->arms);
    CHECK(ride.cars_per_train == 4);
    CHECK(ride.train_count == 4);
    REQUIRE(ride.trains.size() == 4);
    CHECK(ride.trains[3].symbol == "Invented:rit");
    CHECK(ride.trains[3].length.value == doctest::Approx(9));
    std::vector<i32> slots;
    for (const save::model::Car& car : ride.trains[0].cars)
        slots.push_back(car.design_slot);
    CHECK(slots == std::vector<i32> { 0, 2, 2, 2 });
    CHECK(ride.seats.size() == 4 * 3 * 4);

    SUBCASE("its kind may set fewer trains")
    {
        const auto train_kind_2 = invented_kind();
        CHECK(simulation::fit_trains(&ride, &train_kind_2, course, 2u, 6, 6));
        CHECK(ride.train_count == 2);
    }
    SUBCASE("no longer than the track a lift's car carries")
    {
        simulation::TrainKind kind = invented_kind();
        kind.lift_carries = units::Distance { 6 };
        CHECK(simulation::fit_trains(&ride, &kind, course, std::nullopt, 1, 6));
        CHECK(ride.cars_per_train == 2);
    }
    SUBCASE("a car more where the one there has no seat")
    {
        const auto train_kind_3 = invented_kind();
        CHECK(simulation::fit_trains(&ride, &train_kind_3, std::nullopt, std::nullopt, 1, 1));
        CHECK(ride.cars_per_train == 2);
        CHECK(ride.seats.size() == 4);
    }
    SUBCASE("whether riders sit on arms")
    {
        simulation::TrainKind kind = invented_kind();
        kind.designs[2]->arms = true;
        CHECK(simulation::fit_trains(&ride, &kind, course, std::nullopt, 1, 2)->arms);
    }
    SUBCASE("nothing for a ride without a train, or no trains or cars asked for")
    {
        const auto train_kind_4 = invented_kind();
        CHECK_FALSE(simulation::fit_trains(&ride, &train_kind_4, course, std::nullopt, 0, 2));
        const auto train_kind_5 = invented_kind();
        CHECK_FALSE(simulation::fit_trains(&ride, &train_kind_5, course, std::nullopt, 1, 0));
        save::model::Ride empty;
        const auto train_kind_6 = invented_kind();
        CHECK_FALSE(simulation::fit_trains(&empty, &train_kind_6, course, std::nullopt, 1, 2));
    }
}

TEST_CASE("trains stand at the station, those with no block of their own left out with their seats")
{
    const park::track::TrackCourse course = loop(10);
    save::model::Ride ride = ride_with_a_train();
    const auto train_kind = invented_kind();
    const auto fitted = simulation::fit_trains(&ride, &train_kind, course, std::nullopt, 2, 4);
    REQUIRE(fitted);
    REQUIRE(ride.trains.size() == 2);
    simulation::stand_trains(&ride, &course, fitted->fits);
    // The first at the station's end, the second queued behind it, round over the course's end.
    CHECK(ride.trains[0].distance.value == doctest::Approx(10));
    CHECK(ride.trains[1].distance.value == doctest::Approx(10 - 9 - park::track::kTrainGap + 100));

    // Kept a block apart, the one block takes one.
    ride.options.block_sectioned = true;
    simulation::stand_trains(&ride, &course, fitted->fits);
    CHECK(ride.train_count == 1);
    CHECK(ride.trains.size() == 1);
    CHECK(ride.seats.size() == 3 * 4);
}

TEST_CASE("boats wait back along their dock from its end")
{
    park::track::TrackCourse dock = loop(4);
    dock.closed = false;
    dock.kinds[0] = park::track::CourseKind::Plain;
    save::model::Ride ride = ride_with_a_train();
    ride.mode = save::model::OperatingMode::Boat;
    const auto train_kind = invented_kind();
    const auto fitted = simulation::fit_trains(&ride, &train_kind, dock, std::nullopt, 2, 2);
    REQUIRE(fitted);
    REQUIRE(ride.trains.size() == 2);
    simulation::stand_trains(&ride, &dock, fitted->fits);
    CHECK(ride.trains[0].distance.value == doctest::Approx(40));
    CHECK(ride.trains[1].distance.value == doctest::Approx(40 - 5 - park::track::kTrainGap));
}

TEST_CASE("a train weighs each of its cars and links as its design does")
{
    simulation::TrainKind kind;
    kind.designs[0] = simulation::CarTraits { .mass = units::Mass { 400 } };
    kind.designs[2] = simulation::CarTraits { .mass = units::Mass { 700 } };
    kind.designs[5] = simulation::CarTraits { .mass = units::Mass { 30 } };
    save::model::Train train;
    for (const i32 slot : { 0, 5, 2, 5, 2 })
        train.cars.push_back({ .design_slot = slot });
    CHECK(simulation::train_mass(&kind, &train).value == doctest::Approx(400 + 2 * 700 + 2 * 30));
    SUBCASE("a car whose design the kind lacks weighs nothing")
    {
        train.cars.push_back({ .design_slot = 4 });
        train.cars.push_back({ .design_slot = -1 });
        CHECK(simulation::train_mass(&kind, &train).value == doctest::Approx(1860));
    }
}
