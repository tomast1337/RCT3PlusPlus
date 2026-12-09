// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/shape.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;

namespace
{
    constexpr Color kRed { 255, 0, 0, 255 };
    constexpr Color kBlue { 0, 0, 255, 255 };

    Shape square(f32 side, f32 radius)
    {
        Shape s;
        s.rect = { 0, 0, side, side };
        s.corners = round_corners(radius);
        return s;
    }
} // namespace

TEST_CASE("the distance to a shape's edge is negative inside, zero on it and positive outside")
{
    SUBCASE("a square")
    {
        const auto shape_2 = square(20, 0);
        const ShapeMetrics m = shape_metrics(&shape_2, 1);
        CHECK(shape_distance(&m, 0, 0) == doctest::Approx(-10));
        CHECK(shape_distance(&m, 10, 0) == doctest::Approx(0));
        CHECK(shape_distance(&m, 13, 0) == doctest::Approx(3));
        // Past a sharp corner, straight to the corner.
        CHECK(shape_distance(&m, 13, 14) == doctest::Approx(5));
    }
    SUBCASE("a disc: a square rounded by half its side")
    {
        const auto shape_3 = square(20, 10);
        const ShapeMetrics m = shape_metrics(&shape_3, 1);
        CHECK(shape_distance(&m, 0, 0) == doctest::Approx(-10));
        CHECK(shape_distance(&m, 6, 8) == doctest::Approx(0));
        CHECK(shape_distance(&m, 12, 16) == doctest::Approx(10));
    }
    SUBCASE("each corner keeps its own radius")
    {
        Shape s = square(20, 0);
        s.corners.top_right = 10;
        const ShapeMetrics m = shape_metrics(&s, 1);
        // Round at the top-right, square at the bottom-left.
        CHECK(shape_distance(&m, 9, -9) > 0);
        CHECK(shape_distance(&m, -9, 9) < 0);
    }
    SUBCASE("a ring is filled only within its width of the edge")
    {
        Shape s = square(20, 10);
        s.ring = 4;
        const ShapeMetrics m = shape_metrics(&s, 1);
        CHECK(shape_distance(&m, 0, 0) == doctest::Approx(6));
        CHECK(shape_distance(&m, 8, 0) == doctest::Approx(-2));
        CHECK(shape_distance(&m, 6, 0) == doctest::Approx(0));
    }
}

TEST_CASE("measures scale with the list and radii stop at half the shorter side")
{
    Shape s;
    s.rect = { 0, 0, 40, 10 };
    s.corners = { 3, 100, 0, -1 };
    s.softness = 2;
    const ShapeMetrics m = shape_metrics(&s, 2);
    CHECK(m.half_width == 40);
    CHECK(m.half_height == 10);
    CHECK(m.corners.top_left == 6);
    CHECK(m.corners.top_right == 10);
    CHECK(m.corners.bottom_left == 0);
    CHECK(m.softness == 4);
    CHECK(shape_margin(&m) == 3);
}

TEST_CASE("a crisp edge covers half a pixel on the edge, a soft one spreads wider")
{
    ShapeMetrics crisp;
    CHECK(shape_coverage(&crisp, 0) == doctest::Approx(0.5f));
    CHECK(shape_coverage(&crisp, -0.5f) == 1);
    CHECK(shape_coverage(&crisp, 0.5f) == 0);
    ShapeMetrics soft;
    soft.softness = 8;
    CHECK(shape_coverage(&soft, 0) == doctest::Approx(0.5f));
    CHECK(shape_coverage(&soft, 2) > 0);
    CHECK(shape_coverage(&soft, 2) < 0.5f);
    CHECK(shape_coverage(&soft, 4) == 0);
}

TEST_CASE("a shape's colour runs from top to bottom, under its outline and light")
{
    Shape s = square(20, 0);
    s.top = kRed;
    s.bottom = kBlue;

    SUBCASE("the fill")
    {
        const ShapeMetrics m = shape_metrics(&s, 1);
        CHECK(shade_shape(&s, &m, 0, -10 + 0.01f).r > 250);
        CHECK(shade_shape(&s, &m, 0, 0) == Color { 128, 0, 128, 255 });
        CHECK(shade_shape(&s, &m, 0, 9.99f).b > 250);
        CHECK(shade_shape(&s, &m, 30, 0).a == 0);
    }
    SUBCASE("the outline, along the inside of the edge")
    {
        s.outline = kWhite;
        s.outline_width = 2;
        const ShapeMetrics m = shape_metrics(&s, 1);
        CHECK(shade_shape(&s, &m, -9, 0) == Color { 255, 255, 255, 255 });
        CHECK(shade_shape(&s, &m, -5, 0) == Color { 128, 0, 128, 255 });
    }
    SUBCASE("the light, on edges that face up")
    {
        s.top = kBlue;
        s.light = kWhite;
        s.light_width = 4;
        const ShapeMetrics m = shape_metrics(&s, 1);
        CHECK(shade_shape(&s, &m, 0, -9.5f).r > 200);
        CHECK(shade_shape(&s, &m, 0, 9.5f).r == 0);
        CHECK(shade_shape(&s, &m, -9.5f, 0).r == 0);
    }
    SUBCASE("a soft edge fades the alpha")
    {
        s.softness = 6;
        const ShapeMetrics m = shape_metrics(&s, 1);
        const Color edge = shade_shape(&s, &m, 10, 0);
        CHECK(edge.a > 100);
        CHECK(edge.a < 155);
        CHECK(shade_shape(&s, &m, 0, 0).a == 255);
    }
}

TEST_CASE("a cut takes a disc out of a shape")
{
    Shape s = square(20, 0);
    s.cut_x = 0; // The top-left corner
    s.cut_y = 0;
    s.cut_radius = 8;
    const ShapeMetrics m = shape_metrics(&s, 1);
    // From the middle the cut's centre is at (-10, -10).
    CHECK(m.cut_x == doctest::Approx(-10));
    CHECK(m.cut_y == doctest::Approx(-10));
    CHECK(shape_distance(&m, -9, -9) > 0);
    CHECK(shape_distance(&m, -10, 0) == doctest::Approx(0));
    CHECK(shape_distance(&m, 5, 5) == doctest::Approx(-5));
    // No cut leaves the box whole.
    const auto shape_2 = square(20, 0);
    const auto shape_metrics_2 = shape_metrics(&shape_2, 1);
    CHECK(shape_distance(&shape_metrics_2, -9, -9) < 0);
}

TEST_CASE("the fill changes only between its two shares of the height")
{
    Shape s = square(20, 0);
    s.top = kRed;
    s.bottom = kBlue;
    s.fill_from = 0.25f;
    s.fill_to = 0.75f;
    const ShapeMetrics m = shape_metrics(&s, 1);
    CHECK(shade_shape(&s, &m, 0, -8) == kRed); // Above the first share
    CHECK(shade_shape(&s, &m, 0, 8) == kBlue); // Below the second
    const Color middle = shade_shape(&s, &m, 0, 0);
    CHECK(middle.r == doctest::Approx(128).epsilon(0.02));
    CHECK(middle.b == doctest::Approx(128).epsilon(0.02));
}
