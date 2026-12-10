// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/water/flow.hpp"

#include "core/types.hpp"

#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::park;
using namespace rct3::park::water;

namespace
{

    // A straight spline of `parts` parts from `from` along -X, `length` long.
    ovl::Spline straight(std::array<f32, 3> from, f32 length, i32 parts)
    {
        ovl::Spline s;
        for (i32 i = 0; i <= parts; ++i)
        {
            ovl::SplineNode& n = s.nodes.emplace_back();
            n.position = { from[0] - length * i / parts, from[1], from[2] };
        }
        return s;
    }

} // namespace

TEST_CASE("a piece's water spans its two edges and its picture repeats a whole number of times along it")
{
    const auto track_line = straight({ 0, 0, 0 }, 9, 1);
    const auto right_edge = straight({ 0, 1, 0.5f }, 9, 2);
    const auto spline = straight({ 0, 1, -0.5f }, 9, 2);
    const auto part = flow_strip(&spline, &right_edge, &track_line, "flow");
    REQUIRE(part.has_value());
    CHECK(part->texture == "flow");
    CHECK(part->blend == object::PartBlend::Blended);
    REQUIRE(part->vertices.size() >= 4);
    CHECK(part->indices.size() == (part->vertices.size() - 2) * 3);
    CHECK(part->vertices.front().position.z == doctest::Approx(-0.5f));
    CHECK(part->vertices[1].position.z == doctest::Approx(0.5f));
    CHECK(part->vertices.front().uv.y == 0);
    // 9 units at about 4 a repeat: 2 whole repeats.
    CHECK(part->vertices.back().uv.y == doctest::Approx(2));
    CHECK(part->vertices.back().uv.x == 1);
    for (const object::ModelVertex& v : part->vertices)
        CHECK(v.normal.y == doctest::Approx(1));
    // How far along each vertex is, by the edges' nodes: 0 at the start, 1 at the end, the last of 2 parts a half.
    REQUIRE(part->flow.size() == part->vertices.size());
    CHECK(part->flow.front() == 0);
    CHECK(part->flow.back() == doctest::Approx(1));
    CHECK(part->flow_last == doctest::Approx(0.5f));
}

TEST_CASE("water whose edges do not pair up is left out")
{
    const ovl::Spline no_spline;
    const auto short_right = straight({ 0, 0, 1 }, 4, 3);
    const auto spline = straight({ 0, 0, 0 }, 4, 2);
    CHECK_FALSE(flow_strip(&spline, &short_right, &no_spline, "flow"));
    const auto empty_right = straight({ 0, 0, 0 }, 0, 1);
    const auto empty_left = straight({ 0, 0, 0 }, 0, 1);
    CHECK_FALSE(flow_strip(&empty_left, &empty_right, &no_spline, "flow"));
}

TEST_CASE("water listed from the track's far end still runs its picture the way the track runs")
{
    // The water's edges run from x = -9 back to 0, the rails from 0 to -9.
    const auto track_line = straight({ 0, 0, 0 }, 9, 1);
    const auto right_edge = straight({ -9, 1, 0.5f }, -9, 2);
    const auto spline = straight({ -9, 1, -0.5f }, -9, 2);
    const auto part = flow_strip(&spline, &right_edge, &track_line, "flow");
    REQUIRE(part.has_value());
    CHECK(part->vertices.front().position.x == doctest::Approx(-9));
    CHECK(part->vertices.front().uv.y == doctest::Approx(2));
    CHECK(part->vertices.back().uv.y == doctest::Approx(0));
    CHECK(part->chain);
}

TEST_CASE("flowing water slides its picture on along v, and back along it on pieces laid the other way round")
{
    const f32 quarter = kFlowRepeat / kFlowSpeed / 4;
    CHECK(flow_scroll(0, 1).lengths == 0);
    // Adding 0.75 to v reads the picture a quarter further back: it has moved on a quarter.
    CHECK(flow_scroll(quarter, 1).lengths == doctest::Approx(0.75f));
    CHECK(flow_scroll(quarter, 0).lengths == doctest::Approx(0.75f));
    CHECK(flow_scroll(quarter, -3).lengths == doctest::Approx(0.25f));
}

TEST_CASE("a piece's own water sheet flows as a strip does, its picture turned round when it runs from the far end")
{
    // A sheet whose picture runs along v from x = -4 to 0, on rails running from 0 to -4.
    object::ModelPart sheet;
    sheet.texture = "water";
    sheet.blend = object::PartBlend::Cutout;
    for (const f32 x : { -4.0f, 0.0f })
        for (const f32 z : { -1.0f, 1.0f })
            sheet.vertices.push_back({ .position = { x, 0.5f, z }, .uv = { z > 0 ? 1.0f : 0.0f, x == 0 ? 1.0f : 0.0f } });
    object::ModelPart turned = sheet;
    const auto spline = straight({ 0, 0, 0 }, 4, 1);
    flowing_sheet(&turned, &spline, "flow");
    CHECK(turned.texture == "flow");
    CHECK(turned.blend == object::PartBlend::Blended);
    CHECK(turned.chain);
    CHECK(turned.vertices[0].uv.y == doctest::Approx(1));
    CHECK(turned.vertices[2].uv.y == doctest::Approx(0));
    CHECK(turned.vertices[1].uv.x == 1);

    // Rails running the same way as the picture leave it as it is.
    object::ModelPart kept = sheet;
    const auto sheet_track = straight({ -4, 0, 0 }, -4, 1);
    flowing_sheet(&kept, &sheet_track, "flow");
    CHECK(kept.vertices[0].uv.y == 0);
    CHECK(kept.vertices[2].uv.y == 1);
}

TEST_CASE("water fades in after a dry piece, out before one, and over the last stretch of an open end")
{
    CHECK(flow_alpha({ }, 0.0f, 0.25f) == doctest::Approx(1.0f));
    CHECK(flow_alpha({ .in = true }, 0.25f, 0.25f) == doctest::Approx(0.25f));
    CHECK(flow_alpha({ .out = true }, 0.25f, 0.25f) == doctest::Approx(0.75f));
    CHECK(flow_alpha({ .in = true, .out = true }, 0.5f, 0.25f) == doctest::Approx(1.0f));
    CHECK(flow_alpha({ .in = true, .out = true }, 1.0f, 0.25f) == doctest::Approx(0.0f));
    // An open end keeps its water full to its last node but one, then falls to nothing at the lip.
    CHECK(flow_alpha({ .end = true }, 0.75f, 0.25f) == doctest::Approx(1.0f));
    CHECK(flow_alpha({ .end = true }, 0.875f, 0.25f) == doctest::Approx(0.5f));
    CHECK(flow_alpha({ .end = true }, 1.0f, 0.25f) == doctest::Approx(0.0f));
}
