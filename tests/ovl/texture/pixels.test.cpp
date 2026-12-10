// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/texture/pixels.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::ovl;
using namespace rct3::ovl::texture;

TEST_CASE("flipping reverses the row order and keeps each row intact")
{
    RgbaImage image { 2, 3, { } };
    for (u8 row = 0; row < 3; ++row)
        image.pixels.insert(image.pixels.end(), { row, 1, 2, 3, row, 5, 6, 7 });
    const RgbaImage flipped = flipped_vertically(image);
    REQUIRE(flipped.pixels.size() == image.pixels.size());
    for (u8 row = 0; row < 3; ++row)
    {
        CHECK(flipped.pixels[row * 8] == 2 - row);
        CHECK(flipped.pixels[row * 8 + 5] == 5);
    }
    CHECK(flipped_vertically(flipped).pixels == image.pixels);
}

TEST_CASE("textures without a node have no pixels")
{
    const TexturePixels empty;
    const Texture texture;
    CHECK_FALSE(empty.first_frame(&texture).has_value());
    const Texture no_texture;
    CHECK(empty.frame_count(&no_texture) == 0);
    CHECK_FALSE(empty.frame(&no_texture, 3).has_value());
}
