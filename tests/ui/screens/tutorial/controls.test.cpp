// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/tutorial/controls.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui::screens::tutorial;

TEST_CASE("a control the park names is found by its whole name only")
{
    const auto desktop = control_place("WindowArea:Desktop:RCTDesktop");
    REQUIRE(desktop);
    CHECK(desktop->key.empty());
    CHECK(desktop->park_view);

    const auto path_tool = control_place("WindowArea:Editor:PathEditor");
    REQUIRE(path_tool);
    CHECK_FALSE(path_tool->key.empty());
    CHECK(path_tool->park_view);

    CHECK_FALSE(control_place("WindowArea:Editor:PathEdito"));
    CHECK_FALSE(control_place(""));
    CHECK_FALSE(control_place("Nothing:Like.This"));
}
