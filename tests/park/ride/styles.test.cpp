// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/ride/styles.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using park::BuildItem;
using park::BuildKind;

namespace
{
    BuildItem ride(std::string overlay, std::string title, std::string door_overlay)
    {
        return BuildItem {
            .kind = BuildKind::FlatRide,
            .overlay = std::move(overlay),
            .entrance = "Gate",
            .exit = "Arch",
            .door_overlay = std::move(door_overlay),
            .entrance_icon = "GateIcon",
            .exit_icon = "ArchIcon",
            .style_title = std::move(title),
        };
    }
} // namespace

TEST_CASE("each theme's doors are offered once, named after the theme whose own they are")
{
    const std::vector<BuildItem> items {
        // A garden ride borrowing the plain doors, listed before the plain ride that owns them.
        ride("Themes/Garden", "Garden", "Themes/Plain"), ride("Themes/Plain", "Plain", "Themes/Plain"), ride("Themes/Garden", "Garden", "Themes/Plain"), ride("Themes/Castle", "Castle", "Themes/Castle"), BuildItem { .kind = BuildKind::Scenery, .entrance = "Gate", .exit = "Arch", .door_overlay = "Themes/Shed" },
    };
    const std::vector<park::ride::DoorStyle> doors = park::ride::door_styles(items);
    REQUIRE(doors.size() == 2);
    CHECK(doors[0].title == "Plain");
    CHECK(doors[0].symbol == "Gate");
    CHECK(doors[0].exit_symbol == "Arch");
    CHECK(doors[0].icon == "GateIcon");
    CHECK(doors[0].exit_icon == "ArchIcon");
    CHECK(doors[1].overlay == "Themes/Castle");
}

TEST_CASE("a ride's door is found among the styles by its item, in any case and with either slash")
{
    const std::vector<park::ride::DoorStyle> doors { { .symbol = "Gate", .exit_symbol = "Arch", .overlay = "Themes/Plain" }, { .symbol = "Portcullis", .exit_symbol = "Drawbridge", .overlay = "Themes/Castle" } };
    CHECK(park::ride::style_of(doors, "portcullis", "themes\\castle") == 1);
    CHECK(park::ride::style_of(doors, "Drawbridge", "Themes/Castle", park::ride::DoorEnd::Exit) == 1);
    CHECK_FALSE(park::ride::style_of(doors, "Drawbridge", "Themes/Castle"));
    CHECK_FALSE(park::ride::style_of(doors, "Gate", "Themes/Castle"));
}
