// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/ride/cars.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <numbers>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::ride;

TEST_CASE("ride cars stand where the park kept them, turned as it kept them")
{
    save::model::Ride ride;
    ride.car_colours = { 3, 4, 5 };
    save::model::Train& train = ride.trains.emplace_back();
    train.symbol = "Coaster:rit";
    train.overlay_path = "Cars\\Coaster";
    save::model::Car& car = train.cars.emplace_back();
    car.design_slot = 2;
    car.position = { 10, 2, -4 };
    car.position_valid = true;
    // A half turn about the vertical.
    car.orientation = { 0, std::numbers::pi_v<f32>, 0 };
    train.cars.emplace_back(); // no kept place: left out

    const RideCars cars = ride_cars(std::span(&ride, 1), 100);
    REQUIRE(cars.pieces.size() == 1);
    const save::model::PlacedObject& piece = cars.pieces[0];
    CHECK(piece.id == 101);
    CHECK(piece.colours == std::array<i32, 3> { 3, 4, 5 });
    CHECK_FALSE(piece.light_colours); // Its park kept no light colours: its lamps take the cars' colours
    CHECK(cars.designs[0].train == "Coaster");
    CHECK(cars.designs[0].slot == 2);
    const glm::mat4& placed = cars.fitted.at(101);
    const glm::vec4 front = placed * glm::vec4(0, 0, 1, 1);
    CHECK(front.x == doctest::Approx(10));
    CHECK(front.y == doctest::Approx(2));
    CHECK(front.z == doctest::Approx(-5));
}

TEST_CASE("a train's cars take the front, second, middle, second-to-last and last designs, with links between")
{
    using S = std::vector<usize>;
    CHECK(car_slots(4, { true, false, true, false, true, true }) == S { 0, 5, 2, 5, 2, 5, 4 });
    CHECK(car_slots(5, { true, true, true, true, true, false }) == S { 0, 1, 2, 3, 4 });
    CHECK(car_slots(3, { true, false, false, false, true, true }) == S { 0, 5, 0, 5, 4 });
    CHECK(car_slots(3, { true, false, false, false, false, false }) == S { 0, 0, 0 });
    CHECK(car_slots(1, { true, true, true, true, true, true }) == S { 0 });
}

TEST_CASE("a ride's cars carry its lamps' colours where its park kept them")
{
    save::model::Ride ride;
    ride.car_colours = { 3, 4, 5 };
    ride.car_light_colours = save::model::RideColours { 7, 18, 28 };
    save::model::Train& train = ride.trains.emplace_back();
    train.symbol = "Coaster:rit";
    save::model::Car& car = train.cars.emplace_back();
    car.position_valid = true;

    const RideCars cars = ride_cars(std::span(&ride, 1), 100);
    REQUIRE(cars.pieces.size() == 1);
    CHECK(cars.pieces[0].colours == std::array<i32, 3> { 3, 4, 5 });
    CHECK(cars.pieces[0].light_colours == std::array<i32, 3> { 7, 18, 28 });
}
