// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/person/mesh.hpp"

#include "core/types.hpp"
#include "park/person/motions.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <doctest/doctest.h>
#include <string_view>
#include <utility>

using namespace rct3;

TEST_CASE("a person's colour picks a cell along the bottom row first, then up")
{
    CHECK(park::person::colour_cell(0) == glm::vec2(0.0f, 0.0f));
    CHECK(park::person::colour_cell(3) == glm::vec2(0.75f, 0.0f));
    CHECK(park::person::colour_cell(4) == glm::vec2(0.0f, -0.25f));
    CHECK(park::person::colour_cell(15) == glm::vec2(0.75f, -0.75f));
}

TEST_CASE("nobody to draw makes an empty mesh")
{
    const std::array<std::string_view, 1> folders { "Characters" };
    const std::filesystem::path nowhere = "/nonexistent";
    const park::person::PersonLibrary library(&nowhere, folders);
    park::person::PersonRuns runs;
    const park::object::ObjectMesh mesh = park::person::person_mesh(&library, { }, &runs);
    CHECK(mesh.vertices.empty());
    CHECK(mesh.batches.empty());
}

TEST_CASE("groups of people carried together are each one piece, standing where their carrier puts them")
{
    const std::array<std::string_view, 1> folders { "Characters" };
    const std::filesystem::path nowhere = "/nonexistent";
    const park::person::PersonLibrary library(&nowhere, folders);
    const std::array<park::person::PlacedPerson, 3> riders { };
    const std::array<std::span<const park::person::PlacedPerson>, 2> cars { std::span(riders).first(1), std::span(riders).subspan(1) };
    park::person::PersonRuns runs, gathered;
    const park::MovingMeshes meshes = park::person::carried_people_meshes(&library, cars, &runs, &gathered);
    CHECK(meshes.ends.size() == 2);
    CHECK(meshes.places.size() == 2);
    CHECK(meshes.mesh.drawn == 3);
    CHECK(meshes.mesh.batches.empty()); // A library without models draws nobody
}

TEST_CASE("a hand's socket is at the middle of its triangle as the motion poses it")
{
    // One key: three points a step of 0.01 apart, packed eleven bits across, ten up, eleven along.
    park::person::PieceModel socket;
    socket.left_hand = true;
    socket.mesh.points = 3;
    socket.mesh.normals = 1;
    socket.mesh.tracks = 1;
    for (u16 p = 0; p < 3; ++p)
        socket.mesh.corners.push_back({ p, 0, { } });
    socket.mesh.indices = { 0, 1, 2 };
    ovl::FrameAnimation motion;
    motion.scale = { 0.01f, 0.01f, 0.01f };
    motion.times = { 1.0f };
    const std::array<std::array<u32, 3>, 3> steps { { { 10, 100, 20 }, { 13, 100, 20 }, { 10, 103, 23 } } };
    for (const auto& [x, y, z] : steps)
    {
        const u32 word = x << 21 | y << 11 | z;
        for (i32 b = 0; b < 4; ++b)
            motion.keys.push_back(static_cast<std::byte>(word >> (8 * b)));
    }
    motion.keys.resize(socket.mesh.key_size(), std::byte { 127 });
    socket.mesh.animations.push_back(motion);
    const park::person::PlacedPerson placed_person { .world = glm::translate(glm::mat4(1.0f), glm::vec3(50.0f)) };
    const auto hand = park::person::socket_point(&socket, &placed_person);
    REQUIRE(hand.has_value());
    // In the person's own space, wherever they stand.
    CHECK(hand->x == doctest::Approx(0.11f));
    CHECK(hand->y == doctest::Approx(1.01f));
    CHECK(hand->z == doctest::Approx(0.21f));
}

TEST_CASE("a walk's pace is how fast the foot on the ground slides back beneath the walker")
{
    // Two points: a foot on the ground sliding back 0.1 a key, and a knee above it swinging ahead.
    park::person::PieceModel legs;
    legs.mesh.points = 2;
    legs.mesh.normals = 1;
    ovl::FrameAnimation walk;
    walk.scale = { 0.01f, 0.01f, 0.01f };
    walk.times = { 0.25f, 0.5f, 0.75f, 1.0f };
    for (u32 k = 0; k < 4; ++k)
    {
        const std::array<std::array<u32, 3>, 2> steps { { { 10, 0, 60 - 10 * k }, { 10, 50, 60 + 10 * k } } };
        for (const auto& [x, y, z] : steps)
        {
            const u32 word = x << 21 | y << 11 | z;
            for (i32 b = 0; b < 4; ++b)
                walk.keys.push_back(static_cast<std::byte>(word >> (8 * b)));
        }
        walk.keys.resize((k + 1) * legs.mesh.key_size(), std::byte { 127 });
    }
    legs.mesh.animations.push_back(walk);
    // Three of the four steps slide the foot back 0.1 in 0.25 s; the last brings it forward again.
    const auto pace = park::person::walk_pace(&legs, park::person::motion::kWalk);
    REQUIRE(pace.has_value());
    CHECK(*pace == doctest::Approx(0.4f));

    legs.mesh.animations.clear();
    CHECK_FALSE(park::person::walk_pace(&legs, park::person::motion::kWalk).has_value());
}

TEST_CASE("a shape lying on its own keeps its part's blend, so a cut-out picture stays cut out")
{
    const std::array<std::string_view, 1> folders { "Characters" };
    const std::filesystem::path nowhere = "/nonexistent";
    const park::person::PersonLibrary library(&nowhere, folders);
    park::object::ObjectModel sheet;
    park::object::ModelPart& part = sheet.levels.emplace_back().parts.emplace_back();
    part.texture = "sheet";
    part.blend = park::object::PartBlend::Cutout;
    part.vertices.resize(3);
    part.indices = { 0, 1, 2 };
    const std::array<park::person::PlacedPerson, 1> lying { park::person::PlacedPerson { .held = &sheet } };
    park::person::PersonRuns runs;
    const park::object::ObjectMesh mesh = park::person::person_mesh(&library, lying, &runs);
    REQUIRE(mesh.batches.size() == 1);
    CHECK(mesh.batches.front().blend == park::object::PartBlend::Cutout);
    CHECK(mesh.batches.front().count == 3);

    // Built again into the old mesh's memory: the same, nothing of the old one left over.
    park::object::ObjectMesh old = mesh;
    old.owners.push_back(7);
    old.missing = 2;
    const park::object::ObjectMesh again = park::person::person_mesh(&library, lying, &runs, std::move(old));
    CHECK(again.vertices.size() == mesh.vertices.size());
    CHECK(again.indices == mesh.indices);
    CHECK(again.batches.size() == 1);
    CHECK(again.owners.empty());
    CHECK(again.missing == 0);

    park::person::PersonRuns carried, gathered;
    const std::array<std::span<const park::person::PlacedPerson>, 1> groups { lying };
    const park::MovingMeshes meshes = park::person::carried_people_meshes(&library, groups, &carried, &gathered);
    REQUIRE(meshes.mesh.batches.size() == 1);
    CHECK(meshes.mesh.batches.front().blend == park::object::PartBlend::Cutout);
}
