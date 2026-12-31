// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/track/course.hpp"

#include "core/types.hpp"
#include "ovl/spline.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <string>
#include <vector>

using namespace rct3;

namespace
{
    /// 10 along x, then 10 along z.
    park::track::TrackCourse corner()
    {
        park::track::TrackCourse c;
        c.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 0, 10 } };
        c.distance = { 0, 10, 20 };
        c.kinds = { park::track::CourseKind::Plain, park::track::CourseKind::Plain, park::track::CourseKind::Plain };
        return c;
    }

    void check_near(glm::vec3 a, glm::vec3 b)
    {
        CHECK(a.x == doctest::Approx(b.x));
        CHECK(a.y == doctest::Approx(b.y));
        CHECK(a.z == doctest::Approx(b.z));
    }
} // namespace

TEST_CASE("a course finds points along its length, and round again when closed")
{
    park::track::TrackCourse c = corner();
    check_near(park::track::course_point(&c, 15), { 10, 0, 5 });
    check_near(park::track::course_direction(&c, 15), { 0, 0, 1 });
    check_near(park::track::course_point(&c, 25), { 10, 0, 10 }); // Held at the end of an open course
    c.closed = true;
    check_near(park::track::course_point(&c, 25), { 5, 0, 0 });
}

TEST_CASE("a car moved along a course keeps its place off the track and turns with it")
{
    const park::track::TrackCourse c = corner();
    // Kept 2 above the track with its wheels at 4 and 6 along, facing +x (its model faces +z).
    const glm::mat4 saved = glm::rotate(glm::translate(glm::mat4(1.0f), { 5, 2, 0 }), glm::radians(90.0f), { 0, 1, 0 });
    check_near(glm::vec3(park::track::moved_along(&c, &saved, { 6, 4 }, 0)[3]), { 5, 2, 0 });
    const glm::mat4 moved = park::track::moved_along(&c, &saved, { 6, 4 }, 10);
    check_near(glm::vec3(moved[3]), { 10, 2, 5 });
    check_near(glm::vec3(moved * glm::vec4(0, 0, 1, 0)), { 0, 0, 1 }); // Its front now faces along z
    check_near(glm::vec3(moved * glm::vec4(0, 1, 0, 0)), { 0, 1, 0 });
}

TEST_CASE("a train stands nose to tail back from its front, its wheels on the track")
{
    const park::track::TrackCourse c = corner();
    save::model::Train train;
    train.cars.resize(3);
    // A car 2 long, its wheels 0.5 and 1.5 behind its front and 1 below its middle; the last fits as the second.
    const std::array fits { park::object::CarFit { .length = 2, .front_wheels = 0.5f, .rear_wheels = 1.5f, .on_track = { 0, -1, 0 } }, park::object::CarFit { .length = 3, .front_wheels = 1, .rear_wheels = 2, .on_track = { 0, 0, -0.5f } } };
    park::track::stand_train(&c, &train, fits, 8);
    CHECK(train.distance.value == 8);
    CHECK(train.length.value == 8);
    const save::model::Car& first = train.cars[0];
    CHECK(first.distance.value == 8);
    CHECK(first.length.value == 2);
    CHECK(first.front_wheel_distance == doctest::Approx(7.5f));
    CHECK(first.rear_wheel_distance == doctest::Approx(6.5f));
    CHECK(first.position_valid);
    // Raised so the point between its wheels is on the track, which is at 7 along.
    check_near({ first.position[0], first.position[1], first.position[2] }, { 7, 1, 0 });
    // Turned from its model, which faces +z, to face +x along the track.
    const glm::vec3 axis { first.orientation[0], first.orientation[1], first.orientation[2] };
    check_near(glm::vec3(glm::rotate(glm::mat4(1.0f), glm::length(axis), glm::normalize(axis)) * glm::vec4(0, 0, 1, 0)), { 1, 0, 0 });
    // The second's front 2 behind, its wheels at 5 and 4 along, its point between them 0.5 behind its origin.
    CHECK(train.cars[1].distance.value == 6);
    check_near({ train.cars[1].position[0], train.cars[1].position[1], train.cars[1].position[2] }, { 5, 0, 0 });
    CHECK(train.cars[2].distance.value == 3);
}

TEST_CASE("a link couples a train's cars, reaching along the track from where one couples on to where the next does")
{
    const park::track::TrackCourse c = corner();
    save::model::Train train;
    train.cars.resize(3);
    // Cars 2 long, coupling on 0.25 behind their front and 0.25 ahead of their rear, 0.5 over their wheels; a link
    // reaching 1 between them, its ends 0.2 over its wheels.
    const park::object::CarFit car { .length = 2, .front_wheels = 0.5f, .rear_wheels = 1.5f, .on_track = { 0, 0, 1 }, .link_front = 0.25f, .link_rear = 1.75f, .link_height = 0.5f, .link = false };
    const park::object::CarFit link { .length = 1, .front_wheels = 0, .rear_wheels = 1, .on_track = { 0, 0, 0 }, .link_front = 0, .link_rear = 1, .link_height = 0.2f, .link = true };
    const std::array fits { car, link, car };
    park::track::stand_train(&c, &train, fits, 8);
    // The link from 6.25 to 5.25 along, so the car behind's front is 0.25 further on, at 5.5; its ends at the height the
    // cars couple at.
    CHECK(train.cars[1].distance.value == 6);
    CHECK(train.cars[1].length.value == doctest::Approx(0.5f));
    CHECK(train.cars[1].front_wheel_distance == doctest::Approx(6.25f));
    CHECK(train.cars[1].rear_wheel_distance == doctest::Approx(5.25f));
    check_near({ train.cars[1].position[0], train.cars[1].position[1], train.cars[1].position[2] }, { 5.75f, 0.3f, 0 });
    CHECK(train.cars[2].distance.value == doctest::Approx(5.5f));
    CHECK(train.length.value == doctest::Approx(4.5f));
    CHECK(park::track::train_length(fits) == doctest::Approx(4.5f));
}

TEST_CASE("a car points from its rear wheels to its front ones, and leans with the track")
{
    // The corner, then on along z, banked to the right from the corner on.
    park::track::TrackCourse c = corner();
    c.points.push_back({ 10, 0, 20 });
    c.distance.push_back(30);
    c.kinds.push_back(park::track::CourseKind::Plain);
    const glm::vec3 leaning = glm::normalize(glm::vec3 { 1, 1, 0 });
    c.ups = { { 0, 1, 0 }, { 0, 1, 0 }, leaning, leaning };
    check_near(park::track::course_up(&c, 25), leaning);
    // Kept flat on the track with its wheels at 4 and 6 along, facing +x.
    const glm::mat4 saved = glm::rotate(glm::translate(glm::mat4(1.0f), { 5, 0, 0 }), glm::radians(90.0f), { 0, 1, 0 });
    // Straddling the corner, it stands on the line between its wheels rather than on the bend.
    const glm::mat4 straddling = park::track::moved_along(&c, &saved, { 6, 4 }, 5);
    check_near(glm::vec3(straddling[3]), { 9.5f, 0, 0.5f });
    check_near(glm::vec3(straddling * glm::vec4(0, 0, 1, 0)), glm::normalize(glm::vec3 { 1, 0, 1 }));
    // Both wheels on the banked stretch: it leans as the track does.
    const glm::mat4 banked = park::track::moved_along(&c, &saved, { 6, 4 }, 16);
    check_near(glm::vec3(banked[3]), { 10, 0, 11 });
    check_near(glm::vec3(banked * glm::vec4(0, 1, 0, 0)), leaning);
    check_near(glm::vec3(banked * glm::vec4(0, 0, 1, 0)), { 0, 0, 1 });
}

TEST_CASE("station runs are measured from one end of the station to the other, joined over a closed course's end")
{
    using K = park::track::CourseKind;
    park::track::TrackCourse c;
    c.points.resize(6);
    c.distance = { 0, 4, 10, 12, 15, 20 };
    c.kinds = { K::Station, K::Plain, K::Station, K::Station, K::Plain, K::Plain };
    CHECK(park::track::station_runs(&c) == std::vector<f32> { 4, 5 });
    c.closed = true;
    CHECK(park::track::station_runs(&c) == std::vector<f32> { 4, 5 });
    // The last stretch is a station too: on a closed course it runs on into the first.
    c.kinds = { K::Station, K::Plain, K::Plain, K::Plain, K::Station, K::Plain };
    CHECK(park::track::station_runs(&c) == std::vector<f32> { 9 });
    c.closed = false;
    CHECK(park::track::station_runs(&c) == std::vector<f32> { 4, 5 });
    const auto track_course = corner();
    CHECK(park::track::station_runs(&track_course).empty());
}

TEST_CASE("an arm holds each piece's angles at its middle and turns evenly between them")
{
    park::track::TrackCourse c;
    c.distance = { 0, 40 };
    c.points = { { 0, 0, 0 }, { 40, 0, 0 } };
    c.piece_starts = { 0, 10, 20, 30 }; // Middles at 5, 15, 25 and 35
    c.closed = true;
    using A = park::track::ArmAngles;
    const std::vector<std::optional<A>> held { A { 0, 0, 0, 0 }, A { 100, 10, -20, 40 }, std::nullopt, A { 20, 0, 0, 0 } };
    CHECK(park::track::arm_angles_at(&c, held, 15) == A { 100, 10, -20, 40 });
    CHECK(park::track::arm_angles_at(&c, held, 10) == A { 50, 5, -10, 20 });
    // Beside a piece that holds none, the car takes the angles of the one that does.
    CHECK(park::track::arm_angles_at(&c, held, 22) == A { 100, 10, -20, 40 });
    CHECK(park::track::arm_angles_at(&c, held, 28) == A { 20, 0, 0, 0 });
    // Round the end of the circuit, from the last middle to the first.
    CHECK(park::track::arm_angles_at(&c, held, 0) == A { 10, 0, 0, 0 });
    CHECK(park::track::arm_angles_at(&c, held, 40) == A { 10, 0, 0, 0 });
    CHECK_FALSE(park::track::arm_angles_at(&c, std::vector<std::optional<A>>(4), 12));
}

TEST_CASE("as many trains run as fill half the course with gaps between them, within its kind's and its blocks' limits, and always one")
{
    park::track::TrackCourse c = corner();
    c.points.push_back({ 0, 0, 10 });
    c.distance.push_back(100);
    c.kinds.push_back(park::track::CourseKind::Plain);
    // Trains of two cars 3 and 5 long take 8, and 10 with the gap after them: five fill the 50 of half the course.
    const std::array fits { park::object::CarFit { .length = 3 }, park::object::CarFit { .length = 5 } };
    CHECK(park::track::trains_fitting(&c, fits, false, std::nullopt) == 5);
    const auto track_course = corner();
    CHECK(park::track::trains_fitting(&track_course, fits, false, std::nullopt) == 1);
    // Its kind may set fewer.
    CHECK(park::track::trains_fitting(&c, fits, false, 3u) == 3);
    // Kept a block apart, one fewer than its blocks: a station and a block brake make two.
    c.kinds = { park::track::CourseKind::Station, park::track::CourseKind::Plain, park::track::CourseKind::BlockBrake, park::track::CourseKind::Plain };
    CHECK(park::track::trains_fitting(&c, fits, true, std::nullopt) == 1);
    c.kinds = { park::track::CourseKind::Station, park::track::CourseKind::Chain, park::track::CourseKind::BlockBrake, park::track::CourseKind::Plain };
    CHECK(park::track::trains_fitting(&c, fits, true, std::nullopt) == 2);
}

TEST_CASE("several trains stand at the stations first, then queued behind them or a block apart")
{
    // A closed 100 m course: a station ending at 10, a lift ending at 40, a second station ending at 60.
    park::track::TrackCourse c;
    for (i32 i = 0; i <= 10; ++i)
    {
        c.points.push_back({ static_cast<f32>(i) * 10, 0, 0 });
        c.distance.push_back(static_cast<f32>(i) * 10);
        c.kinds.push_back(park::track::CourseKind::Plain);
    }
    c.closed = true;
    c.kinds[0] = park::track::CourseKind::Station;
    c.kinds[3] = park::track::CourseKind::Chain;
    c.kinds[5] = park::track::CourseKind::Station;
    // One at each station from the first; then queued 8 + 2 behind each in turn.
    CHECK(park::track::train_fronts(&c, 10, 8, 2, false) == std::vector<f32> { 10, 60 });
    CHECK(park::track::train_fronts(&c, 10, 8, 4, false) == std::vector<f32> { 10, 60, 0, 50 });
    // Behind the second station only 20 m to the lift top: room for two. Behind the first, 50 to the second: five.
    // The lift top then takes what is left, back to the first station's end.
    CHECK(park::track::train_fronts(&c, 10, 8, 9, false).size() == 9);
    CHECK(park::track::train_fronts(&c, 10, 8, 20, false).size() == 2 + 5 + 3);
    // A block apart, one at each block end: the stations, then the lift top.
    CHECK(park::track::train_fronts(&c, 10, 8, 5, true) == std::vector<f32> { 10, 60, 40 });
    // Starting from the second station puts the first train there.
    CHECK(park::track::train_fronts(&c, 60, 8, 2, false) == std::vector<f32> { 60, 10 });
}

TEST_CASE("a train as long as its station stands in it, and the next waits at the block end behind it")
{
    // A closed 100 m course: a 10 m station ending at 10, a block brake running into it, a lift ending at 40.
    park::track::TrackCourse c;
    for (i32 i = 0; i <= 10; ++i)
    {
        c.points.push_back({ static_cast<f32>(i) * 10, 0, 0 });
        c.distance.push_back(static_cast<f32>(i) * 10);
        c.kinds.push_back(park::track::CourseKind::Plain);
    }
    c.closed = true;
    c.kinds[0] = park::track::CourseKind::Station;
    c.kinds[3] = park::track::CourseKind::Chain;
    c.kinds[9] = park::track::CourseKind::BlockBrake;
    CHECK(park::track::train_fronts(&c, 10, 10, 2, true) == std::vector<f32> { 10, 0 });
    // A third goes on back round, to the lift top.
    CHECK(park::track::train_fronts(&c, 10, 10, 3, true) == std::vector<f32> { 10, 0, 40 });
}

TEST_CASE("a train has as many cars as fit along its shortest station, within what its kind allows")
{
    park::track::TrackCourse c = corner();
    c.kinds = { park::track::CourseKind::Station, park::track::CourseKind::Plain, park::track::CourseKind::Plain };
    // A front car 3 long and the others 2 each: four take 9 of the station's 10.
    const std::array lengths { 3.0f, 5.0f, 7.0f, 9.0f, 11.0f, 13.0f };
    CHECK(park::track::cars_fitting(&c, lengths, 1) == 4);
    CHECK(park::track::cars_fitting(&c, std::span(lengths).first(3), 1) == 3);
    CHECK(park::track::cars_fitting(&c, lengths, 5) == 0);
    c.kinds[0] = park::track::CourseKind::Plain;
    CHECK(park::track::cars_fitting(&c, lengths, 1) == 6);
}

TEST_CASE("a track in several stretches runs along the first one with a station")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    park::track::PieceShape station = plain;
    station.use = park::track::PieceUse::Station;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    // Two plain pieces, then a stretch of a station and a plain piece that closes on itself.
    for (u64 i = 0; i < 4; ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.id = 1 + i;
        piece.symbol = i == 2 ? "Station" : "Plain";
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 2 }, { .first_piece = 2, .piece_count = 2, .closed = true } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Station" ? station : plain; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    CHECK(course->first_piece == 2);
    CHECK(course->piece_starts.size() == 2);
    CHECK(course->piece_ids == std::vector<u64> { 3, 4 });
    CHECK(course->closed);
    CHECK(course->kinds.front() == park::track::CourseKind::Station);
    // Without a station anywhere, the first stretch.
    track.pieces[2].symbol = "Plain";
    const auto bare = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(bare);
    CHECK(bare->first_piece == 0);
    CHECK(!bare->closed);
}

TEST_CASE("a track run out and back goes out along one rail of its pieces and comes back along the other")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    // Pieces 4 long whose rails are 2 apart; the middle one laid backwards, its left rail 3 long and its right 5.
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { 0, 0, 0 }, { -2, 0, 0 } };
    plain.line.sides = { { 0, 0, 2 }, { 0, 0, 2 }, { 0, 0, 2 } };
    plain.line.length = 4;
    plain.line.rail_lengths = { 4, 4 };
    park::track::PieceShape bent = plain;
    bent.line.rail_lengths = { 3, 5 };
    park::track::PieceShape station = plain;
    station.use = park::track::PieceUse::Station;
    // The far station's end, a station piece by its role alone.
    park::track::PieceShape end = plain;
    end.record.role = park::track::kRoleStation;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    for (u64 i = 0; i < 3; ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.id = 1 + i;
        piece.symbol = i == 0 ? "Station" : i == 1 ? "Bent" : "End";
        piece.reversed = i == 1;
        piece.scenery = o.id;
    }
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Bent" ? bent : p.symbol == "End" ? end : station; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OutAndBack);
    REQUIRE(course);
    CHECK(course->closed);
    // Out over the backwards piece's right rail, back over its left.
    CHECK(course->length() == doctest::Approx(4 + 5 + 4 + 4 + 3 + 4));
    REQUIRE(course->piece_starts.size() == 6);
    CHECK(course->piece_ids == std::vector<u64> { 1, 2, 3, 3, 2, 1 });
    CHECK(course->piece_starts[2] == doctest::Approx(9));
    CHECK(course->piece_starts[4] == doctest::Approx(17));
    // Out on one side of the middle line, back on the other; the backwards piece swaps them. Each taken in the second
    // half of a piece, past the step from the piece before.
    const f32 out_side = park::track::course_point(&*course, 3).z;
    CHECK(std::abs(park::track::course_point(&*course, 16).z - out_side) == doctest::Approx(2));
    CHECK(park::track::course_point(&*course, 7.75f).z == doctest::Approx(park::track::course_point(&*course, 16).z));
    CHECK(park::track::course_point(&*course, 19.25f).z == doctest::Approx(out_side));
    // Each station's way out and way back make one run.
    CHECK(park::track::station_runs(&*course) == std::vector<f32> { 8, 8 });
    const auto one_way = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(one_way);
    CHECK(!one_way->closed);
    CHECK(one_way->length() == doctest::Approx(12));
}

TEST_CASE("a piece is as long along the course as the mean of its rails, and cars stand by that length")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    // Straight rails 4 long along -X, a metre apart, whose stored lengths say 4.5 and 5.5, as rails rolling round the
    // middle line would be.
    const auto rail = [](f32 z, f32 length) {
        ovl::Spline s;
        s.length = length;
        s.segment_lengths = { length };
        s.nodes = { { .position = { 2, 0, z }, .tangent_out = { -4.0f / 3, 0, 0 } }, { .position = { -2, 0, z }, .tangent_in = { 4.0f / 3, 0, 0 } } };
        return s;
    };
    const auto rail_line = rail(0.5f, 5.5f);
    const auto spline = rail(-0.5f, 4.5f);
    const auto line = park::track::middle_line(&spline, &rail_line);
    REQUIRE(line);
    CHECK(line->length == doctest::Approx(5));
    park::track::PieceShape piece;
    piece.line = *line;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    for (u64 i = 0; i < 2; ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& p = track.pieces.emplace_back();
        p.symbol = "Rolled";
        p.scenery = o.id;
    }
    const auto shape_of = [&](const save::model::TrackPiece&, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return piece; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->piece_starts.size() == 2);
    CHECK(course->piece_starts[1] == doctest::Approx(5));
    CHECK(course->length() == doctest::Approx(10));
    // Halfway along the first piece by its length is halfway along its drawn line.
    const glm::vec3 start = park::track::course_point(&*course, 0);
    const glm::vec3 end = park::track::course_point(&*course, 5);
    check_near(park::track::course_point(&*course, 2.5f), (start + end) / 2.0f);
    // A car with its wheels 1.25 either side of 2.5 along stands there.
    save::model::Train train;
    train.cars.resize(1);
    const std::array fits { park::object::CarFit { .length = 3, .front_wheels = 0.25f, .rear_wheels = 2.75f } };
    park::track::stand_train(&*course, &train, fits, 4);
    check_near({ train.cars[0].position[0], train.cars[0].position[1], train.cars[0].position[2] }, (start + end) / 2.0f);
}

TEST_CASE("holding pieces end blocks, lift tops are lift, a tower's chain-marked base is chain and a spiral lift is chain")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    park::track::PieceShape holds = plain;
    holds.record.flags = park::track::kPieceHolds;
    park::track::PieceShape top = plain;
    top.record.flags = park::track::kPieceLiftTop;
    park::track::PieceShape tower = plain;
    tower.toggles = park::track::toggle_bit(park::track::PieceToggle::Chain);
    tower.record.role = park::track::kRoleTowerFirst;
    park::track::PieceShape spiral = plain;
    spiral.record.role = park::track::kRoleSpiralLiftFirst;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    const std::array<std::string, 4> symbols { "Holds", "Top", "Tower", "Spiral" };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 4 } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Holds" ? holds : p.symbol == "Top" ? top : p.symbol == "Tower" ? tower : p.symbol == "Spiral" ? spiral : plain; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->piece_starts.size() == 4);
    const auto kind_of = [&](usize piece) {
        const auto after = std::ranges::upper_bound(course->distance, course->piece_starts[piece] + 0.01f);
        return course->kinds[static_cast<usize>(after - course->distance.begin() - 1)];
    };
    CHECK(kind_of(0) == park::track::CourseKind::BlockBrake);
    CHECK(kind_of(1) == park::track::CourseKind::Lift);
    CHECK(kind_of(2) == park::track::CourseKind::Chain);
    CHECK(kind_of(3) == park::track::CourseKind::Chain);
}

TEST_CASE("a rotating tower's base laid reversed has no chain; its cap holds a train at the top of its straight climb, a chain over its first half")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape base;
    base.line.path = { { 0, 0, 0 }, { 0, 4, 0 } };
    base.toggles = park::track::toggle_bit(park::track::PieceToggle::Chain);
    base.record.role = park::track::kRoleTowerFirst;
    // A cap 10 m straight up, 4 m over and 10 m back down.
    park::track::PieceShape cap = base;
    cap.line.path = { { 0, 4, 0 }, { 0, 9, 0 }, { 0, 14, 0 }, { 4, 14, 0 }, { 4, 9, 0 }, { 4, 4, 0 } };
    cap.record.role = park::track::kRoleTowerCapFirst;
    cap.record.flags = park::track::kPieceHolds;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    for (u64 i = 0; i < 3; ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = i == 1 ? "Cap" : "Base";
        piece.reversed = i == 2;
        piece.holding_time = 3;
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 3 } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Cap" ? cap : base; };
    const park::object::ObjectModels object_models;
    const park::object::Fitted fitted;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->caps.size() == 1);
    CHECK(course->caps[0].from == doctest::Approx(4));
    CHECK(course->caps[0].stop == doctest::Approx(14));
    CHECK(course->caps[0].hold.value == doctest::Approx(3));
    const auto kind_at = [&](f32 d) { return course->kinds[static_cast<usize>(std::ranges::upper_bound(course->distance, d) - course->distance.begin() - 1)]; };
    CHECK(kind_at(2) == park::track::CourseKind::Chain);
    CHECK(kind_at(10) == park::track::CourseKind::Chain);
    CHECK(kind_at(20) == park::track::CourseKind::Plain);
    CHECK(kind_at(30) == park::track::CourseKind::Plain);
}

TEST_CASE("a reverser piece is where cars turn round; a log reverser's turntable holds a train at its middle while its turning animation runs")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    park::track::PieceShape reverser = plain;
    reverser.record.flags = park::track::kPieceReverser;
    park::track::PieceShape turntable = plain;
    turntable.record.role = park::track::kRoleLogReverser;
    turntable.record.flags = park::track::kPieceHolds;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    park::object::ObjectModels object_models;
    const std::array<std::string, 3> symbols { "Plain", "Reverser", "Turntable" };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.symbol = symbols[i];
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
        piece.holding_time = 2;
    }
    park::object::ObjectModel turning;
    turning.animation_names = { "TurntableIdle", "TurntableRotate" };
    turning.animation_seconds = { 3, 6 };
    object_models.emplace(park::object::model_key(&objects[2]), turning);
    track.segments = { { .first_piece = 0, .piece_count = 3 } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Reverser" ? reverser : p.symbol == "Turntable" ? turntable : plain; };
    const park::object::Fitted fitted;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->reversers.size() == 1);
    CHECK(course->reversers[0][0] == doctest::Approx(4));
    CHECK(course->reversers[0][1] == doctest::Approx(8));
    REQUIRE(course->caps.size() == 1);
    CHECK(course->caps[0].turns);
    CHECK(course->caps[0].from == doctest::Approx(8));
    CHECK(course->caps[0].stop == doctest::Approx(10));
    CHECK(course->caps[0].turning.value == doctest::Approx(6));
    CHECK(course->caps[0].hold.value == doctest::Approx(2));
}

TEST_CASE("a lift tower's foot, middle and top make one lift run, its foot keeping the start of the car's rails")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    // The foot's rails start 3 m up, above the far end of the track before it, and climb 2 m more.
    park::track::PieceShape foot;
    foot.line.path = { { -2, 3, 0 }, { -2, 5, 0 } };
    foot.record.flags = park::track::kPieceLiftBottom;
    park::track::PieceShape middle;
    middle.line.path = { { -2, 5, 0 }, { -2, 9, 0 } };
    middle.record.flags = park::track::kPieceLiftMiddle;
    park::track::PieceShape top = middle;
    top.line.path = { { -2, 9, 0 }, { -2, 13, 0 } };
    top.record.flags = park::track::kPieceLiftTop;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    const std::array<std::string, 5> symbols { "Plain", "Foot", "Middle", "Top", "Plain" };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = 0;
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 5 } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Foot" ? foot : p.symbol == "Middle" ? middle : p.symbol == "Top" ? top : plain; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->lifts.size() == 1);
    const park::track::LiftRun& run = course->lifts.front();
    CHECK(run.entry == doctest::Approx(4));
    CHECK(run.from == doctest::Approx(7));
    CHECK(run.to == doctest::Approx(17));
    CHECK(course->kinds[1] == park::track::CourseKind::Lift);
}

TEST_CASE("brakes and block brakes keep their own speed, else the piece's speed, and other pieces none at all")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    park::track::PieceShape brakes = plain;
    brakes.record.role = park::track::kRoleBrakes;
    park::track::PieceShape block = plain;
    block.record.role = park::track::kRoleBlockBrake;
    park::track::PieceShape holds = plain;
    holds.record.flags = park::track::kPieceHolds;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    const std::array<std::string, 4> symbols { "Brakes", "Block", "Holds", "Plain" };
    const std::array<std::optional<i32>, 4> speeds { 6, std::nullopt, std::nullopt, 9 };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
        piece.brake_speed = speeds[i];
        piece.speed_class = 5; // Where the game keeps a brake's speed: the piece's own brake speed comes first
    }
    track.segments = { { .first_piece = 0, .piece_count = 4 } };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Brakes" ? brakes : p.symbol == "Block" ? block : p.symbol == "Holds" ? holds : plain; };
    const park::object::Fitted fitted;
    const park::object::ObjectModels object_models;
    const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->piece_starts.size() == 4);
    const auto speed_of = [&](usize piece) {
        const auto after = std::ranges::upper_bound(course->distance, course->piece_starts[piece] + 0.01f);
        return course->brake_speeds[static_cast<usize>(after - course->distance.begin() - 1)];
    };
    CHECK(speed_of(0) == 6);
    CHECK(speed_of(1) == 5);
    CHECK(speed_of(2) < 0);
    CHECK(speed_of(3) < 0);
}

TEST_CASE("a pool slide's track ends open at a bowl, a funnel or an end piece, and any other last piece is no slide end")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape plain;
    plain.line.path = { { 2, 0, 0 }, { -2, 0, 0 } };
    const auto ends_open = [&](u32 role) {
        park::track::PieceShape last = plain;
        last.record.role = role;
        save::model::Ride ride;
        auto& track = ride.track.emplace();
        std::vector<save::model::PlacedObject> objects;
        for (u64 i = 0; i < 2; ++i)
        {
            save::model::PlacedObject& o = objects.emplace_back();
            o.id = 100 + i;
            o.col = static_cast<i32>(i);
            o.force_absolute_height = true;
            save::model::TrackPiece& piece = track.pieces.emplace_back();
            piece.symbol = i == 0 ? "Plain" : "Last";
            piece.scenery = o.id;
        }
        track.segments = { { .first_piece = 0, .piece_count = 2 } };
        const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Last" ? last : plain; };
        const park::object::Fitted fitted;
        const park::object::ObjectModels object_models;
        const auto course = park::track::track_course(&ride, objects, &object_models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
        REQUIRE(course);
        return course->splash_end;
    };
    CHECK(ends_open(park::track::kRoleSlideBowl));
    CHECK(ends_open(park::track::kRoleSlideFunnel));
    CHECK(ends_open(park::track::kRoleSlideEnd));
    CHECK_FALSE(ends_open(0));
    CHECK_FALSE(ends_open(park::track::kRoleBrakes));
}

TEST_CASE("a photo section's camera stands at its model's first camera point, or beside its middle where it has none")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape photo;
    photo.line.path = { { 2, 0, 0 }, { 0, 0, 0 }, { -2, 0, 0 } };
    photo.record.role = park::track::kRolePhoto;
    park::track::PieceShape plain = photo;
    plain.record.role = 0;
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    const std::array<std::string, 3> symbols { "Camera", "Bare", "Plain" };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.symbol = symbols[i];
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 3 } };
    park::object::ObjectModels models;
    park::object::ObjectModel& camera = models[park::object::model_key(&objects[0])];
    camera.view_places = { glm::translate(glm::mat4(1.0f), glm::vec3 { -1, 1.5f, -1.4f }), glm::translate(glm::mat4(1.0f), glm::vec3 { -1, 1.5f, 1.4f }) };
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Plain" ? plain : photo; };
    const park::object::Fitted fitted;
    const auto course = park::track::track_course(&ride, objects, &models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->photo_cameras.size() == 2);
    check_near(course->photo_cameras[0], glm::vec3(park::object::placed_transform(&objects[0], &camera, &grid) * glm::vec4(-1, 1.5f, -1.4f, 1)));
    check_near(course->photo_cameras[1], glm::vec3(park::object::placed_transform(&objects[1], nullptr, &grid) * glm::vec4(0, 1, 2, 1)));
}

TEST_CASE("a crazy golf course keeps its holes' ways on foot in course order, placed where each hole stands")
{
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 8;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(64);
    park::track::PieceShape path;
    path.line.path = { { 2, 0, 0 }, { 0, 0, 0 }, { -2, 0, 0 } };
    park::track::PieceShape hole = path;
    hole.record.hole = park::track::PieceHole { .walk_on = { { 2, 0, 1 }, { 1, 0, 1 } }, .walk_off = { { -1, 0, 1 }, { -2, 0, 1 } }, .plays = { { .walks = { { { 1, 0, 1 }, { 1, 0, 0 } } }, .balls = { { { 1, 0, 0 }, { -1, 0, 0 } } } } } };
    save::model::Ride ride;
    auto& track = ride.track.emplace();
    std::vector<save::model::PlacedObject> objects;
    const std::array<std::string, 3> symbols { "Hole", "Path", "Hole" };
    for (u64 i = 0; i < symbols.size(); ++i)
    {
        save::model::PlacedObject& o = objects.emplace_back();
        o.id = 100 + i;
        o.symbol = symbols[i];
        o.col = static_cast<i32>(i);
        o.force_absolute_height = true;
        save::model::TrackPiece& piece = track.pieces.emplace_back();
        piece.symbol = symbols[i];
        piece.scenery = o.id;
    }
    track.segments = { { .first_piece = 0, .piece_count = 3 } };
    const park::object::ObjectModels models;
    const auto shape_of = [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) -> std::optional<const park::track::PieceShape&> { return p.symbol == "Path" ? path : hole; };
    const park::object::Fitted fitted;
    const auto course = park::track::track_course(&ride, objects, &models, &grid, &fitted, shape_of, park::track::CarsRun::OneWay);
    REQUIRE(course);
    REQUIRE(course->holes.size() == 2);
    const auto placed = [&](usize object, glm::vec3 p) { return glm::vec3(park::object::placed_transform(&objects[object], nullptr, &grid) * glm::vec4(p, 1)); };
    check_near(course->holes[0].walk_on.front(), placed(0, { 2, 0, 1 }));
    check_near(course->holes[1].walk_off.back(), placed(2, { -2, 0, 1 }));
    REQUIRE(course->holes[1].plays.size() == 1);
    check_near(course->holes[1].plays[0].balls[0].back(), placed(2, { -1, 0, 0 }));
    check_near(course->holes[1].plays[0].walks[0].front(), placed(2, { 1, 0, 1 }));
}
