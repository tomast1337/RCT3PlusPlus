// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/ride_looks.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <format>
#include <vector>

using namespace rct3;
using namespace rct3::ui::screens::info;

TEST_CASE("the looks page lays the looks out in rows of round buttons, the ride's own held down")
{
    std::vector<LookTile> tiles;
    for (usize i = 0; i < kLooksPerRow + 2; ++i)
        tiles.push_back({ .icon = std::format("Look{}", i), .name = u"Picket" });
    const InfoPage page = looks_page(tiles, 3);
    CHECK(page.title.empty());
    REQUIRE(page.controls.size() == tiles.size());
    for (usize i = 0; i < tiles.size(); ++i)
    {
        const InfoControl& c = page.controls[i];
        CHECK(c.id == static_cast<i32>(i));
        CHECK(c.kind == InfoControlKind::Button);
        CHECK(c.icon == tiles[i].icon);
        CHECK(c.name == tiles[i].icon);
        CHECK(c.help == u"Picket");
        CHECK(c.width == kLookSize);
        CHECK(c.flat);
        CHECK(c.value == (i == 3 ? 1 : 0));
        // A new row every kLooksPerRow.
        CHECK(c.beside == (i % kLooksPerRow != 0));
    }
    CHECK(std::ranges::none_of(looks_page(tiles, std::nullopt).controls, [](const InfoControl& c) { return c.value != 0; }));
}
