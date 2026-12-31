// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/camera_flight.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"

#include <cstddef>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;

namespace
{

    park::CameraFlight sample()
    {
        return {
            .name = "Over the lake",
            .speed = 1.25f,
            .flags = 2,
            .points = {
                { .position = { 10.0f, 20.0f, 30.0f }, .target = { 0.0f, -2.0f, 9.0f }, .time = 0.0f },
                { .position = { 40.0f, 25.0f, 30.0f }, .target = { 9.0f, -2.0f, 0.0f }, .control = { 1.0f, 2.0f, 3.0f }, .time = 6.5f },
            },
        };
    }

} // namespace

TEST_CASE("a camera flight written to a flight file reads back whole")
{
    const park::CameraFlight flight = sample();
    const auto bytes = park::write_flight(&flight);
    REQUIRE(bytes);
    const auto read = park::read_flight(*bytes);
    REQUIRE(read);
    CHECK(*read == flight);
    const auto again = park::write_flight(&*read);
    REQUIRE(again);
    CHECK(*again == *bytes);
}

TEST_CASE("a flight file is a container with a header and a checksum")
{
    const park::CameraFlight flight = sample();
    const auto bytes = park::write_flight(&flight);
    REQUIRE(bytes);
    const auto file = save::read_save(*bytes);
    REQUIRE(file);
    CHECK(file->has_header);
    CHECK(file->has_checksum);
    REQUIRE(file->objects.size() == 1);
    CHECK(park::flights_in(&*file).size() == 1);
}

TEST_CASE("a flight without flags is written with 0 and one with no points still reads")
{
    const park::CameraFlight flight { .name = "Empty" };
    const auto bytes = park::write_flight(&flight);
    REQUIRE(bytes);
    const auto read = park::read_flight(*bytes);
    REQUIRE(read);
    CHECK(read->flags == 0);
    CHECK(read->points.empty());
    CHECK(read->name == "Empty");
}

TEST_CASE("bytes that hold no flight are refused")
{
    const std::vector<std::byte> junk(8, std::byte { 0x7f });
    CHECK(park::read_flight(junk).error() == park::FlightError::Container);
}
