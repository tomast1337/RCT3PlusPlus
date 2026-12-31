// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/tool_row.hpp"

#include "../../action_context.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/layout.hpp"
#include "ui/screens/park_view/tool_menus.hpp"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::park_view;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        ActionTable actions;
        ToolRow* row = nullptr;

        Fixture(f32 width, f32 height, ToolRowEdge edge = ToolRowEdge::Bottom)
        {
            for (const char* name : { "park.leave", "park.toggle_map", "park.toggle_paths" })
                actions.add(name, [](ActionCall* call) { ++call->context->runs; });
            // Down the left edge: the sample file players copy, the built-in row as a column from the top-left corner.
            InterfaceLayout layout = builtin_layout();
            if (edge == ToolRowEdge::Left)
            {
                const std::filesystem::path samples = "docs/layouts";
                auto read = read_layout_folder(&samples, std::move(layout));
                REQUIRE_MESSAGE(read, read.error());
                layout = std::move(*read);
            }
            const BuildContext with { .actions = &actions };
            auto built = build_part(&layout, kToolRowPart, &with);
            strings.add("MapHelp", u"Karten");
            strings.add("File_QuitHelp", u"Ende");
            strings.add("File_CareerMapHelp", u"Karriere");
            row = &desktop.root().add<ToolRow>("tools", game_skins::tool_row_style(&builtin_palette()), std::move(*built), *read_tool_menus(&layout), &strings);
            desktop.layout({ 0, 0, width, height });
            desktop.update({ });
        }

        void press(const Widget* w)
        {
            const Rect r = w->rect();
            const Point p { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
            desktop.update({ p, true });
            desktop.update({ p, false });
        }
    };
} // namespace

TEST_CASE("the row's step is fixed on wide screens and shrinks on narrow ones, never below two fifths")
{
    const auto step = [](f32 width) {
        Fixture f(width, 600);
        return f.row->button(ParkTool::Land).rect().x0 - f.row->button(ParkTool::Delete).rect().x0;
    };
    CHECK(step(1920) == tool_row::kButtonSize);
    CHECK(step(640) == tool_row::kButtonSize);
    CHECK(step(400) < tool_row::kButtonSize);
    CHECK(step(300) < step(350));
    CHECK(step(10) == doctest::Approx(16));
    Fixture narrow(300, 600);
    CHECK(narrow.row->button(ParkTool::Delete).icon_scale == doctest::Approx(step(300) / tool_row::kButtonSize));
}

TEST_CASE("the buttons sit in a row in the middle of the bottom edge, with a gap before the leave button")
{
    Fixture f(1000, 800);
    const Rect first = f.row->button(ParkTool::Delete).rect();
    const Rect last = f.row->button(ParkTool::Map).rect();
    CHECK(first.y1 == 800 - tool_row::kMargin);
    CHECK(last.y1 == first.y1);
    CHECK(first.width() == tool_row::kButtonSize);
    CHECK(first.x0 + last.x1 == doctest::Approx(1000).epsilon(0.002));
    const Rect management = f.row->button(ParkTool::Management).rect();
    const Rect rides = f.row->button(ParkTool::Rides).rect();
    const Rect leave = f.row->button(ParkTool::Leave).rect();
    CHECK(management.x0 - rides.x0 == tool_row::kButtonSize);
    CHECK(leave.x0 - management.x0 == tool_row::kButtonSize * 1.5f);
    CHECK(f.row->button(ParkTool::Map).tooltip == u"Karten");

    // On an odd width the half unit left over goes to the right, as the row always had it.
    Fixture odd(1001, 800);
    const Rect odd_first = odd.row->button(ParkTool::Delete).rect();
    const f32 run = odd.row->button(ParkTool::Map).rect().x1 - odd_first.x0;
    CHECK(odd_first.x0 == std::floor((1001 - run) / 2));

    // Still in the middle once the window is wider.
    f.desktop.layout({ 0, 0, 1600, 800 });
    f.desktop.update({ });
    CHECK(f.row->button(ParkTool::Delete).rect().x0 + f.row->button(ParkTool::Map).rect().x1 == doctest::Approx(1600).epsilon(0.002));
}

TEST_CASE("on the left edge the buttons stack from the top, and menus open in columns to the right")
{
    Fixture f(1000, 800, ToolRowEdge::Left);
    const Rect first = f.row->button(ParkTool::Delete).rect();
    const Rect management = f.row->button(ParkTool::Management).rect();
    const Rect leave = f.row->button(ParkTool::Leave).rect();
    CHECK(first.x0 == tool_row::kMargin);
    CHECK(first.y0 == tool_row::kMargin);
    CHECK(leave.x0 == first.x0);
    CHECK(leave.y0 - management.y0 == tool_row::kButtonSize * 1.5f);

    f.press(&f.row->button(ParkTool::Scenery));
    const Rect button = f.row->button(ParkTool::Scenery).rect();
    const Rect item = f.row->item(f.row->menu(ParkTool::Scenery).front().item).rect();
    const Rect last = f.row->item(f.row->menu(ParkTool::Scenery).back().item).rect();
    CHECK(item.x0 == button.x1 + tool_row::kItemGap);
    CHECK(last.x0 == item.x0);
    CHECK(last.y0 - item.y0 == tool_row::kItemStep * static_cast<f32>(f.row->menu(ParkTool::Scenery).size() - 1));
    CHECK(item.y0 >= tool_row::kMargin); // Kept on the screen, though the button is near the top
    // The smaller menu is a column too, a step further right, about its item.
    f.press(&f.row->item(ToolItem::SavedStructures));
    const Rect saved = f.row->item(ToolItem::SavedStructures).rect();
    const Rect grab = f.row->item(ToolItem::StructureGrab).rect();
    const Rect list = f.row->item(ToolItem::StructureList).rect();
    CHECK(grab.x0 == saved.x0 + tool_row::kItemStep);
    CHECK(list.x0 == grab.x0);
    CHECK((grab.y0 + list.y1) / 2 == doctest::Approx((saved.y0 + saved.y1) / 2).epsilon(0.02));

    // A short screen packs the column closer, and a menu too tall for it goes on in another column.
    Fixture low(1000, 300, ToolRowEdge::Left);
    CHECK(low.row->button(ParkTool::Map).rect().y1 <= 300);
    low.press(&low.row->button(ParkTool::Rides));
    const Rect ride_first = low.row->item(low.row->menu(ParkTool::Rides).front().item).rect();
    const Rect ride_last = low.row->item(ToolItem::Coasters).rect();
    CHECK(ride_last.x0 > ride_first.x1);
    CHECK(ride_last.y1 <= 300);
}

TEST_CASE("all buttons fit on a narrow screen")
{
    Fixture f(320, 600);
    CHECK(f.row->button(ParkTool::Delete).rect().x0 >= 0);
    CHECK(f.row->button(ParkTool::Map).rect().x1 <= 320);
    CHECK(f.row->button(ParkTool::Map).rect().width() < tool_row::kButtonSize);
}

TEST_CASE("a press of a button without a menu runs its action once, and the leave button follows the career")
{
    Fixture f(1000, 800);
    ActionContext heard;
    f.actions.context = &heard;
    f.press(&f.row->button(ParkTool::Map));
    f.actions.run_pressed();
    f.actions.run_pressed();
    CHECK(heard.runs == 1);
    CHECK_FALSE(f.row->open_menu());

    CHECK(f.row->button(ParkTool::Leave).icon == "File_Quit");
    CHECK(f.row->button(ParkTool::Leave).tooltip == u"Ende");
    f.row->set_career(true);
    CHECK(f.row->button(ParkTool::Leave).icon == "File_CareerMap");
    CHECK(f.row->button(ParkTool::Leave).tooltip == u"Karriere");
}

TEST_CASE("a tool's menu opens in a row above its button, one at a time, and closes when pressed again")
{
    Fixture f(1000, 800);
    CHECK_FALSE(f.row->item(ToolItem::Coasters).visible);
    f.press(&f.row->button(ParkTool::Rides));
    CHECK(f.row->open_menu() == ParkTool::Rides);
    CHECK(f.actions.pressed.empty()); // Opening a menu is the row's own doing
    const Rect button = f.row->button(ParkTool::Rides).rect();
    const Rect first = f.row->item(f.row->menu(ParkTool::Rides).front().item).rect();
    const Rect last = f.row->item(ToolItem::Coasters).rect();
    CHECK(first.y1 == button.y0 - tool_row::kItemGap);
    CHECK(last.y0 == first.y0);
    CHECK(last.x0 - first.x0 == tool_row::kItemStep * 11);
    CHECK((first.x0 + last.x1) / 2 == doctest::Approx((button.x0 + button.x1) / 2).epsilon(0.02));

    f.press(&f.row->button(ParkTool::View));
    CHECK(f.row->open_menu() == ParkTool::View);
    CHECK_FALSE(f.row->item(ToolItem::Coasters).visible);
    CHECK(f.row->item(ToolItem::Grid).visible);
    f.press(&f.row->button(ParkTool::View));
    CHECK_FALSE(f.row->open_menu());
    CHECK_FALSE(f.row->item(ToolItem::Grid).visible);
}

TEST_CASE("a menu stays on the screen, and one too wide for it goes on in another row above")
{
    Fixture f(1000, 800);
    f.press(&f.row->button(ParkTool::Delete));
    CHECK(f.row->item(ToolItem::DeleteOne).rect().x0 >= tool_row::kMargin);
    f.press(&f.row->button(ParkTool::View));
    CHECK(f.row->item(ToolItem::Grid).rect().x1 <= 1000 - tool_row::kMargin);

    Fixture narrow(320, 600);
    narrow.press(&narrow.row->button(ParkTool::Rides));
    const Rect first = narrow.row->item(narrow.row->menu(ParkTool::Rides).front().item).rect();
    const Rect last = narrow.row->item(ToolItem::Coasters).rect();
    CHECK(last.y1 < first.y0);
    CHECK(first.x0 >= 0);
    CHECK(last.x1 <= 320);
}

TEST_CASE("picking an item reports it and leaves the menu open; switches turn over and change their icon")
{
    Fixture f(1000, 800);
    f.press(&f.row->button(ParkTool::View));
    CHECK(f.row->switched_on(ToolItem::People));
    const std::string shown = f.row->item(ToolItem::People).icon;
    f.press(&f.row->item(ToolItem::People));
    CHECK(f.row->take_item() == ToolItem::People);
    CHECK_FALSE(f.row->take_item());
    CHECK(f.row->open_menu() == ParkTool::View);
    CHECK_FALSE(f.row->switched_on(ToolItem::People));
    CHECK(f.row->item(ToolItem::People).icon != shown);
    f.row->set_switch(ToolItem::People, true);
    CHECK(f.row->item(ToolItem::People).icon == shown);

    // An item that cannot be used yet is not reported.
    f.row->set_available(ToolItem::Grid, false);
    f.press(&f.row->item(ToolItem::Grid));
    CHECK_FALSE(f.row->take_item());
}

TEST_CASE("a menu's menu holds no menu")
{
    rct3::ui::InterfaceLayout layout = builtin_layout();
    // Give the first sub-menu item a menu of its own, holding an item taken from its neighbour.
    rct3::config::Json* sub = nullptr;
    for (rct3::config::Json& child : layout.parts["park.tool_row"]["children"])
    {
        if (!child.contains("menu"))
            continue;
        for (rct3::config::Json& item : child["menu"])
        {
            if (item.contains("menu") && item["menu"].size() >= 2)
                sub = &item["menu"];
        }
    }
    REQUIRE(sub != nullptr);
    rct3::config::Json moved = (*sub)[1];
    sub->erase(1);
    (*sub)[0]["menu"] = rct3::config::Json::array({ moved });
    const auto menus = read_tool_menus(&layout);
    REQUIRE_FALSE(menus);
    CHECK(menus.error().contains("which holds no menu"));
}

TEST_CASE("every tool but paths, the map and leaving has a menu, and no item is in two")
{
    const ToolMenus menus = *read_tool_menus(&builtin_layout());
    const auto tool_menu = [&](ParkTool tool) -> const std::vector<ToolMenuItem>& { return menus.of_tool[static_cast<usize>(tool)]; };
    std::vector<ToolItem> all;
    for (usize t = 0; t < kParkToolCount; ++t)
    {
        const auto tool = static_cast<ParkTool>(t);
        const bool acts_at_once = tool == ParkTool::Paths || tool == ParkTool::Map || tool == ParkTool::Leave;
        CHECK(tool_menu(tool).empty() == acts_at_once);
        for (const ToolMenuItem& i : tool_menu(tool))
        {
            CHECK_FALSE(std::ranges::contains(all, i.item));
            all.push_back(i.item);
            CHECK(is_switch(i.item) == !i.shown_icon.empty());
        }
    }
}

TEST_CASE("each tool holds its button and its menu's items, named by their icons")
{
    Fixture f(1000, 800);
    const Widget& view = *rct3::core::as_pointer(f.desktop.root().find("tools/View"));
    CHECK(f.row->button(ParkTool::View).parent() == &view);
    CHECK(f.row->item(ToolItem::People).parent() == &view);
    CHECK(rct3::core::as_pointer(f.desktop.root().find("tools/View/Land_PeopleOff")) == &f.row->item(ToolItem::People));
    CHECK(f.row->item(ToolItem::DeleteOne).parent()->name() == "Delete");
}

TEST_CASE("an item with a smaller menu opens it a step above itself instead of being picked, and closes it again")
{
    Fixture f(1000, 800);
    f.press(&f.row->button(ParkTool::Scenery));
    const Button& grab = f.row->item(ToolItem::StructureGrab);
    CHECK_FALSE(grab.visible);
    f.press(&f.row->item(ToolItem::SavedStructures));
    CHECK_FALSE(f.row->take_item());
    CHECK(grab.visible);
    CHECK(f.row->item(ToolItem::StructureList).visible);
    CHECK(grab.rect().y1 == doctest::Approx(f.row->item(ToolItem::SavedStructures).rect().y1 - tool_row::kItemStep));
    f.press(&grab);
    CHECK(f.row->take_item() == ToolItem::StructureGrab);
    CHECK(rct3::core::as_pointer(f.desktop.root().find("tools/Scenery/SavedSelection_Grab")) == &grab);
    f.press(&f.row->item(ToolItem::SavedStructures));
    CHECK_FALSE(grab.visible);
    f.press(&f.row->item(ToolItem::SavedStructures));
    f.press(&f.row->button(ParkTool::Scenery));
    CHECK_FALSE(grab.visible); // Closing the menu closes the smaller one too
}
