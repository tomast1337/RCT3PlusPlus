// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/scale.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;

TEST_CASE("automatic scale grows in whole steps with the window height")
{
    CHECK(auto_scale(0) == 1);
    CHECK(auto_scale(600) == 1);
    CHECK(auto_scale(1080) == 1);
    CHECK(auto_scale(1440) == 2);
    CHECK(auto_scale(2160) == 3);
}

TEST_CASE("a chosen scale replaces the automatic one")
{
    CHECK(interface_scale(2160, std::nullopt) == 3);
    CHECK(interface_scale(2160, 1.0f) == 1);
    CHECK(interface_scale(600, 4.0f) == 4);
}

TEST_CASE("the interface keeps its size in the window whatever the render scale")
{
    // A 1440-pixel window drawn at half its pixels, or half again more.
    CHECK(interface_scale(720, std::nullopt, 0.5f) == 1);
    CHECK(interface_scale(2160, std::nullopt, 1.5f) == 3);
    CHECK(interface_scale(720, 2.0f, 0.5f) == 1);
}

TEST_CASE("a 3D render scale below 1 shrinks the 3D view alone, above 1 the whole screen grows")
{
    CHECK(split_render_scale(0.5f).screen == 1);
    CHECK(split_render_scale(0.5f).world == 0.5f);
    CHECK(split_render_scale(1).screen == 1);
    CHECK(split_render_scale(1).world == 1);
    CHECK(split_render_scale(2).screen == 2);
    CHECK(split_render_scale(2).world == 1);
}

TEST_CASE("scaled sides round and keep at least a pixel")
{
    CHECK(scaled_pixels(1280, 0.5f) == 640);
    CHECK(scaled_pixels(721, 0.5f) == 361);
    CHECK(scaled_pixels(1, 0.5f) == 1);
    CHECK(scaled_pixels(0, 0.75f) == 1);
}

TEST_CASE("an upscaling preset sets the 3D view's share over the render scale, off leaves the render scale")
{
    CHECK(render_scales(0, 2).screen == 2);
    CHECK(render_scales(0, 0.5f).world == 0.5f);
    CHECK(render_scales(1, 2).screen == 1);
    CHECK(render_scales(1, 2).world == 1);
    CHECK(render_scales(4, 2).world == 0.5f);
}
