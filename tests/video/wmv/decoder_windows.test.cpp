// SPDX-License-Identifier: GPL-3.0-or-later
#include "video/wmv/decoder.hpp"

#include <doctest/doctest.h>

TEST_CASE("the Windows WMV decoder turns down a picture without a size")
{
    using rct3::video::wmv::Decoder;
    const rct3::video::wmv::Format no_width { .width = 0, .height = 480 };
    CHECK_FALSE(Decoder::open(&no_width).has_value());
    const rct3::video::wmv::Format no_height { .width = 640, .height = 0 };
    CHECK_FALSE(Decoder::open(&no_height).has_value());
}
