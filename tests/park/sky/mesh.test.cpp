// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/sky/mesh.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::sky;

namespace
{
    SkyShape triangle(std::string texture, f32 size)
    {
        SkyShape s;
        s.texture = std::move(texture);
        s.vertices = { { { size, 0, 0 }, { }, { 0.5f, 0.0f } }, { { 0, size, 0 }, { }, { 0.5f, 1.0f } }, { { 0, 0, size }, { }, { 0.25f, 0.5f } } };
        s.indices = { 0, 1, 2 };
        return s;
    }

    SkyModels sky_models()
    {
        SkyModels m;
        m.dome = triangle("dome", 10);
        m.stars = triangle("stars", 8);
        m.milky_way = triangle("band", 8);
        m.clouds = triangle("clouds", 20);
        return m;
    }
} // namespace

TEST_CASE("the sky is centred on the eye, its farthest point at the radius")
{
    const SkyView sky_view { .eye = { 100, 5, -40 }, .radius = 1000 };
    const auto models = sky_models();
    object::ObjectMesh m;
    sky_mesh(&models, &sky_view, &m);
    // Clouds reach farthest: scaled to the radius, the dome half as far.
    REQUIRE(m.batches.size() == 3);
    CHECK(m.batches[0].texture == "dome");
    CHECK(m.batches[0].blend == object::PartBlend::Opaque);
    const GroundVertex& dome = m.vertices[m.indices[m.batches[0].first]];
    CHECK(dome.position.x == doctest::Approx(600));
    CHECK(dome.position.y == doctest::Approx(5));
    CHECK(dome.position.z == doctest::Approx(-40));
    const GroundVertex& cloud = m.vertices[m.indices[m.batches[1].first + 1]];
    CHECK(cloud.position.y == doctest::Approx(1005));

    // Moving the eye moves the sky with it.
    const SkyView origin_view { .eye = { 0, 0, 0 }, .radius = 1000 };
    object::ObjectMesh moved;
    sky_mesh(&models, &origin_view, &moved);
    CHECK(moved.vertices[0].position.x == doctest::Approx(500));
}

TEST_CASE("the dome reads one column of its picture, for the time of day")
{
    const SkyView sky_view { .radius = 1, .day = 0.8f };
    const auto models = sky_models();
    object::ObjectMesh m;
    sky_mesh(&models, &sky_view, &m);
    for (u32 i = 0; i < m.batches[0].count; ++i)
        CHECK(m.vertices[m.indices[m.batches[0].first + i]].uv.x == doctest::Approx(0.8f));
    CHECK(m.vertices[m.indices[1]].uv.y == doctest::Approx(1));
}

TEST_CASE("a fading look is the dome again in its column, drawn over the other")
{
    const SkyView sky_view { .radius = 1, .day = 0.1f, .faded_day = 0.7f, .fade = 0.25f };
    const auto models = sky_models();
    object::ObjectMesh m;
    sky_mesh(&models, &sky_view, &m);
    REQUIRE(m.batches.size() == 4);
    CHECK(m.batches[1].texture == "dome");
    CHECK(m.batches[1].blend == object::PartBlend::Blended);
    const GroundVertex& v = m.vertices[m.indices[m.batches[1].first]];
    CHECK(v.uv.x == doctest::Approx(0.7f));
    CHECK(v.colour.a == doctest::Approx(0.25f));
    CHECK(m.vertices[m.indices[m.batches[0].first]].uv.x == doctest::Approx(0.1f));
}

TEST_CASE("stars show only at night, and clouds drift in two layers")
{
    const SkyView sky_view { .radius = 1 };
    const auto models = sky_models();
    object::ObjectMesh day;
    sky_mesh(&models, &sky_view, &day);
    CHECK(day.batches.size() == 3);
    CHECK(day.batches[1].texture == "clouds");
    CHECK(day.batches[2].texture == "clouds");
    CHECK(day.batches[1].blend == object::PartBlend::Blended);

    const SkyView night_view { .radius = 1, .night = 1 };
    object::ObjectMesh night;
    sky_mesh(&models, &night_view, &night);
    REQUIRE(night.batches.size() == 5);
    CHECK(night.batches[1].texture == "stars");
    CHECK(night.batches[2].texture == "band");
    // Clouds are darker at night.
    CHECK(night.vertices[night.indices[night.batches[3].first]].colour.r < day.vertices[day.indices[day.batches[1].first]].colour.r);

    const SkyView later_view { .radius = 1, .time = { 10 } };
    object::ObjectMesh later;
    sky_mesh(&models, &later_view, &later);
    const glm::vec2 before = day.vertices[day.indices[day.batches[1].first]].uv;
    const glm::vec2 after = later.vertices[later.indices[later.batches[1].first]].uv;
    CHECK(after.x == doctest::Approx(before.x + 10 * kCloudDrift));
    // The second layer repeats twice as often.
    CHECK(day.vertices[day.indices[day.batches[2].first + 1]].uv.y == doctest::Approx(2));

    // Filled over the night's mesh, the day's leaves none of the night's behind.
    sky_mesh(&models, &sky_view, &night);
    CHECK(night.batches.size() == day.batches.size());
    CHECK(night.vertices.size() == day.vertices.size());
    CHECK(night.indices == day.indices);
    CHECK(night.drawn == day.drawn);
}

TEST_CASE("an overcast sky is darker, its clouds thicker, and it hides the stars")
{
    const SkyView sky_view { .radius = 1 };
    const auto models = sky_models();
    object::ObjectMesh clear;
    sky_mesh(&models, &sky_view, &clear);
    const SkyView grey_view { .radius = 1, .tint = glm::vec3(0.5f), .overcast = 1 };
    object::ObjectMesh grey;
    sky_mesh(&models, &grey_view, &grey);
    CHECK(grey.vertices[grey.indices[grey.batches[0].first]].colour.r == doctest::Approx(0.5f));
    const auto cloud = [](const object::ObjectMesh& m) { return m.vertices[m.indices[m.batches[1].first]].colour; };
    CHECK(cloud(grey).r < cloud(clear).r);
    CHECK(cloud(grey).a > cloud(clear).a);
    // At night the stars are there but do not show through.
    const SkyView night_view { .radius = 1, .night = 1, .overcast = 1 };
    object::ObjectMesh night;
    sky_mesh(&models, &night_view, &night);
    CHECK(night.batches.size() == 3);
}

TEST_CASE("an empty sky draws nothing")
{
    const SkyView sky_view { .radius = 1 };
    const SkyModels sky_models;
    object::ObjectMesh m;
    sky_mesh(&sky_models, &sky_view, &m);
    CHECK(m.batches.empty());
}
