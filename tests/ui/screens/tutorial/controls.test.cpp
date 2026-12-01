// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/tutorial/controls.hpp"

#include "ui/widget.hpp"

#include <doctest/doctest.h>
#include <string_view>
#include <vector>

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

TEST_CASE("a key may stand for a row of widgets or a kind anywhere")
{
    CHECK(name_fits("special*", "special3"));
    CHECK(name_fits("*_tick", "guests_tick"));
    CHECK(name_fits("row*", "row"));
    CHECK_FALSE(name_fits("special*", "split"));
    CHECK_FALSE(name_fits("close", "closed"));

    rct3::ui::Widget root("desktop");
    rct3::ui::Widget& window = root.add<rct3::ui::Widget>("window");
    window.add<rct3::ui::Widget>("special1");
    window.add<rct3::ui::Widget>("special2");
    window.add<rct3::ui::Widget>("split");
    rct3::ui::Widget& list = window.add<rct3::ui::Widget>("list");
    list.add<rct3::ui::Widget>("vertical");
    root.add<rct3::ui::Widget>("vertical");

    std::vector<std::string_view> found;
    const auto names = [&](std::string_view key) {
        found.clear();
        each_control(root, key, [&](const rct3::ui::Widget& w) { found.push_back(w.name()); });
        return found;
    };
    CHECK(names("window/special*") == std::vector<std::string_view> { "special1", "special2" });
    CHECK(names("**/vertical").size() == 2);
    CHECK(names("*/split") == std::vector<std::string_view> { "split" });
    CHECK(names("window/missing").empty());
    CHECK(names("window/split|vertical") == std::vector<std::string_view> { "split", "vertical" });
}
