// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/draw_list.hpp"

#include "core/types.hpp"
#include "ui/shape.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;

namespace
{
    constexpr Color kRed { 255, 0, 0, 255 };
    constexpr Color kBlue { 0, 0, 255, 255 };
} // namespace

TEST_CASE("a quad becomes four vertices and two triangles in screen order")
{
    DrawList list;
    list.image({ 10, 20, 30, 60 }, 7, { 0.25f, 0.5f, 0.75f, 1.0f }, kRed);
    REQUIRE(list.vertices().size() == 4);
    REQUIRE(list.indices().size() == 6);
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].texture == 7);
    CHECK(list.batches()[0].index_count == 6);

    const auto v = list.vertices();
    CHECK(v[0].x == 10);
    CHECK(v[0].y == 20);
    CHECK(v[0].u == 0.25f);
    CHECK(v[0].v == 0.5f);
    CHECK(v[2].x == 30);
    CHECK(v[2].y == 60);
    CHECK(v[2].u == 0.75f);
    CHECK(v[2].v == 1.0f);
    CHECK(v[1].color == std::array<u8, 4> { 255, 0, 0, 255 });
}

TEST_CASE("consecutive quads with the same texture share a batch, others start a new one")
{
    DrawList list;
    list.fill({ 0, 0, 1, 1 }, kRed);
    list.fill({ 1, 0, 2, 1 }, kBlue);
    list.image({ 0, 0, 1, 1 }, 3, { 0, 0, 1, 1 });
    list.image({ 0, 0, 1, 1 }, 3, { 0, 0, 1, 1 });
    list.fill({ 0, 0, 1, 1 }, kRed);

    const auto b = list.batches();
    REQUIRE(b.size() == 3);
    CHECK(b[0].texture == 0);
    CHECK(b[0].first_index == 0);
    CHECK(b[0].index_count == 12);
    CHECK(b[1].texture == 3);
    CHECK(b[1].first_index == 12);
    CHECK(b[2].texture == 0);
    CHECK(b[2].first_index == 24);
    CHECK(list.indices()[24] == 16);
}

TEST_CASE("edges are rounded to whole pixels and empty rectangles are dropped")
{
    DrawList list;
    list.fill({ 0.4f, 0.6f, 10.5f, 3.2f }, kRed);
    list.fill({ 5, 5, 5, 9 }, kRed);
    list.fill({ 2.2f, 0, 2.4f, 4 }, kRed);
    REQUIRE(list.vertices().size() == 4);
    CHECK(list.vertices()[0].x == 0);
    CHECK(list.vertices()[0].y == 1);
    CHECK(list.vertices()[2].x == 11);
    CHECK(list.vertices()[2].y == 3);
}

TEST_CASE("clipping cuts geometry, texture coordinates and colours at the same place")
{
    DrawList list;
    REQUIRE(list.push_clip({ 5, 0, 100, 100 }));
    list.quad({ 0, 0, 10, 10 }, 1, { 0, 0, 1, 1 }, { kRed, kBlue, kBlue, kRed });
    list.pop_clip();

    const auto v = list.vertices();
    REQUIRE(v.size() == 4);
    CHECK(v[0].x == 5);
    CHECK(v[0].u == doctest::Approx(0.5f));
    CHECK(v[1].u == doctest::Approx(1.0f));
    CHECK(v[0].color == std::array<u8, 4> { 128, 0, 128, 255 });
    CHECK(v[1].color == std::array<u8, 4> { 0, 0, 255, 255 });
}

TEST_CASE("nested clips intersect and fully clipped drawing produces nothing")
{
    DrawList list;
    CHECK(list.push_clip({ 0, 0, 50, 50 }));
    CHECK(list.push_clip({ 40, 40, 80, 80 }));
    REQUIRE(list.clip());
    CHECK(*list.clip() == Rect { 40, 40, 50, 50 });
    CHECK_FALSE(list.push_clip({ 60, 60, 70, 70 }));
    list.fill({ 0, 0, 100, 100 }, kRed);
    CHECK(list.vertices().empty());
    list.pop_clip();
    list.fill({ 0, 0, 100, 100 }, kRed);
    CHECK(list.vertices().size() == 4);
    list.pop_clip();
    list.pop_clip();
    CHECK(!list.clip());
}

TEST_CASE("clear starts the next frame empty")
{
    DrawList list;
    list.push_clip({ 0, 0, 1, 1 });
    list.fill({ 0, 0, 1, 1 }, kRed);
    list.clear();
    CHECK(list.vertices().empty());
    CHECK(list.indices().empty());
    CHECK(list.batches().empty());
    CHECK(!list.clip());
}

TEST_CASE("the scale turns logical units into pixels before rounding")
{
    DrawList list;
    list.set_scale(2.5f);
    REQUIRE(list.push_clip({ 0, 0, 10, 10 }));
    CHECK(*list.clip() == Rect { 0, 0, 25, 25 });
    list.fill({ 1, 1, 3, 20 }, kRed);
    list.pop_clip();
    REQUIRE(list.vertices().size() == 4);
    CHECK(list.vertices()[0].x == 3); // 2.5 rounds up
    CHECK(list.vertices()[0].y == 3);
    CHECK(list.vertices()[2].x == 8); // 7.5 rounds up
    CHECK(list.vertices()[2].y == 25);
    list.clear();
    CHECK(list.scale() == 2.5f);
}

TEST_CASE("a round image is a fan of triangles inside its square, left out when clipped")
{
    DrawList list;
    list.disc_image({ 10, 20, 50, 60 }, 7, { 0, 0, 1, 1 });
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].texture == 7);
    CHECK(list.indices().size() % 3 == 0);
    for (const Vertex& v : list.vertices())
    {
        CHECK(v.x >= 10);
        CHECK(v.x <= 50);
        CHECK(v.y >= 20);
        CHECK(v.y <= 60);
        // The picture is cut the same way: its middle at the middle.
        CHECK(v.u == doctest::Approx((v.x - 10) / 40));
        CHECK(v.v == doctest::Approx((v.y - 20) / 40));
    }
    list.clear();
    REQUIRE(list.push_clip({ 0, 0, 30, 100 }));
    list.disc_image({ 10, 20, 50, 60 }, 7, { 0, 0, 1, 1 });
    CHECK(list.vertices().empty());
    list.pop_clip();
}

TEST_CASE("a shape becomes a quad of its own vertices, wide enough for its soft edge")
{
    DrawList list;
    Shape s;
    s.rect = { 10, 20, 30, 40 };
    s.corners = round_corners(4);
    s.softness = 2;
    s.top = kRed;
    list.shape(&s);
    CHECK(list.vertices().empty());
    REQUIRE(list.shape_vertices().size() == 4);
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].kind == BatchKind::Shapes);
    CHECK(list.batches()[0].index_count == 6);
    const auto v = list.shape_vertices();
    // Two units of softness and one pixel of smoothing round the 20 x 20 box.
    CHECK(v[0].x == 8);
    CHECK(v[0].y == 18);
    CHECK(v[2].x == 32);
    CHECK(v[2].y == 42);
    CHECK(v[0].local == std::array<f32, 4> { -12, -12, 10, 10 });
    CHECK(v[0].radii == std::array<f32, 4> { 4, 4, 4, 4 });
    CHECK(v[0].edge[0] == 2);
    CHECK(v[3].top == std::array<u8, 4> { 255, 0, 0, 255 });
}

TEST_CASE("shapes are measured in pixels and cut by the clip like quads")
{
    DrawList list;
    list.set_scale(2);
    REQUIRE(list.push_clip({ 0, 0, 15, 100 }));
    Shape s;
    s.rect = { 10, 10, 20, 20 };
    list.shape(&s);
    list.pop_clip();
    const auto v = list.shape_vertices();
    REQUIRE(v.size() == 4);
    CHECK(v[1].x == 30);
    // The point still knows where it lies on the whole shape.
    CHECK(v[1].local[0] == 0);
    CHECK(v[1].local[2] == 10);
}

TEST_CASE("quads and shapes keep painter's order in separate batches")
{
    DrawList list;
    Shape s;
    s.rect = { 0, 0, 4, 4 };
    list.fill({ 0, 0, 1, 1 }, kRed);
    list.shape(&s);
    list.shape(&s);
    list.fill({ 0, 0, 1, 1 }, kBlue);
    REQUIRE(list.batches().size() == 3);
    CHECK(list.batches()[0].kind == BatchKind::Quads);
    CHECK(list.batches()[1].kind == BatchKind::Shapes);
    CHECK(list.batches()[1].index_count == 12);
    CHECK(list.indices()[list.batches()[1].first_index + 6] == 4);
    CHECK(list.batches()[2].kind == BatchKind::Quads);
    // A shape too small to see, or one cut away, adds nothing.
    list.clear();
    const Shape empty_shape;
    list.shape(&empty_shape);
    CHECK(list.batches().empty());
    CHECK(list.shape_vertices().empty());
}

TEST_CASE("a polygon is a fan of triangles in its colour, cut to the clip")
{
    DrawList list;
    const std::array<std::array<f32, 2>, 4> square { { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } } };
    list.polygon(square, kRed);
    REQUIRE(list.vertices().size() == 4);
    REQUIRE(list.indices().size() == 6);
    CHECK(list.batches()[0].texture == 0);
    CHECK(list.vertices()[2].color[0] == 255);

    DrawList clipped;
    clipped.push_clip({ 5, -5, 20, 20 });
    clipped.polygon(square, kBlue);
    clipped.pop_clip();
    // The left half is cut away: what is left still has four corners, all inside the clip.
    REQUIRE(clipped.vertices().size() == 4);
    for (const Vertex& v : clipped.vertices())
        CHECK(v.x >= 5);

    DrawList outside;
    outside.push_clip({ 50, 50, 60, 60 });
    outside.polygon(square, kBlue);
    CHECK(outside.vertices().empty());
}

TEST_CASE("squeezing shrinks what was drawn since the mark about the middle of a rectangle, in pixels")
{
    DrawList list;
    list.set_scale(2);
    list.fill({ 0, 0, 5, 5 }, kRed);
    const DrawList::Mark from = list.mark();
    list.fill({ 10, 10, 30, 20 }, kBlue);
    const Shape box { .rect = { 10, 10, 30, 20 }, .top = kBlue, .bottom = kBlue };
    list.shape(&box);
    const f32 shape_x = list.shape_vertices()[0].x;
    const auto local = list.shape_vertices()[0].local;
    list.squeeze_since(from, { 10, 10, 30, 20 }, 0.5f);
    // Its middle is (40, 30) in pixels; the first fill is left as it was.
    CHECK(list.vertices()[0].x == 0);
    CHECK(list.vertices()[4].x == 30);
    CHECK(list.vertices()[4].y == 25);
    CHECK(list.vertices()[6].x == 50);
    CHECK(list.vertices()[6].y == 35);
    CHECK(list.shape_vertices()[0].x == doctest::Approx(40 + (shape_x - 40) * 0.5f));
    CHECK(list.shape_vertices()[0].local == local); // Measured as before, so it comes out smaller
}
