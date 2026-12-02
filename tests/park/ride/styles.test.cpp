// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/ride/styles.hpp"

#include "park/item_category.hpp"

#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using park::BuildItem;
using park::BuildKind;

namespace
{
    BuildItem door(std::string overlay, std::string symbol, park::ItemCategory end)
    {
        return BuildItem { .symbol = symbol, .overlay = std::move(overlay), .name_text = symbol + "Name", .icon = symbol + "Icon", .style_title = "Castle", .type = std::to_underlying(end), .list = park::BuildList::RideDoors, .kind = BuildKind::Scenery };
    }
} // namespace

TEST_CASE("each overlay's entrances take its exits in turn, the first with the first")
{
    using enum park::ItemCategory;
    const std::vector<BuildItem> items {
        door("Themes/Plain", "Arch", RideExit),                                                                                                                                                                                                                                                                                                                                                                          // An exit listed before its entrance
        door("Themes/Plain", "Gate", RideEntrance), door("Themes/Castle", "Portcullis", RideEntrance), BuildItem { .symbol = "Wall", .overlay = "Themes/Castle", .list = park::BuildList::Fences, .kind = BuildKind::Scenery }, door("Themes/Castle", "Drawbridge", RideExit), door("Themes/Castle", "Postern", RideEntrance), door("Themes/Castle", "SallyPort", RideExit), door("Themes/Shed", "Hatch", RideEntrance), // No exit: no set
    };
    const std::vector<park::ride::DoorStyle> doors = park::ride::door_styles(items);
    REQUIRE(doors.size() == 3);
    CHECK(doors[0].symbol == "Gate");
    CHECK(doors[0].exit_symbol == "Arch");
    CHECK(doors[0].icon == "GateIcon");
    CHECK(doors[0].exit_icon == "ArchIcon");
    CHECK(doors[0].overlay == "Themes/Plain");
    CHECK(doors[1].symbol == "Portcullis");
    CHECK(doors[1].exit_symbol == "Drawbridge");
    CHECK(doors[1].name_text == "PortcullisName");
    CHECK(doors[1].title == "Castle");
    CHECK(doors[2].symbol == "Postern");
    CHECK(doors[2].exit_symbol == "SallyPort");
    CHECK(doors[2].exit_name_text == "SallyPortName");
}

TEST_CASE("a ride's door is found among the styles by its item, in any case and with either slash")
{
    const std::vector<park::ride::DoorStyle> doors { { .symbol = "Gate", .exit_symbol = "Arch", .overlay = "Themes/Plain" }, { .symbol = "Portcullis", .exit_symbol = "Drawbridge", .overlay = "Themes/Castle" } };
    CHECK(park::ride::style_of(doors, "portcullis", "themes\\castle") == 1);
    CHECK(park::ride::style_of(doors, "Drawbridge", "Themes/Castle", park::ride::DoorEnd::Exit) == 1);
    CHECK_FALSE(park::ride::style_of(doors, "Drawbridge", "Themes/Castle"));
    CHECK_FALSE(park::ride::style_of(doors, "Gate", "Themes/Castle"));
}
