// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/paths.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/enclosures.hpp"
#include "ui/screens/build/land.hpp"
#include "ui/screens/build/pools.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::build;
using namespace rct3::ui::screens::info;

namespace
{
    struct Fixture
    {
        StringTable strings;
        Desktop desktop;
        FootpathPanel* panel = nullptr;

        Fixture()
        {
            strings.add("Path_Left", u"Turn left");
            panel = &desktop.root().add<FootpathPanel>("paths", game_skins::footpath_panel_style(&builtin_palette(), park_view::ToolRowEdge::Bottom, *read_build_panel(&rct3::ui::builtin_layout(), kFootpathPanelPart)), &strings);
            desktop.layout({ 0, 0, 1000, 700 });
            desktop.update({ });
        }

        void hover(Point p)
        {
            PointerState s;
            s.position = p;
            desktop.update(s);
            desktop.update(s);
        }

        void click(Point p)
        {
            PointerState s;
            s.position = p;
            desktop.update(s);
            s.down = true;
            desktop.update(s);
            s.down = false;
            desktop.update(s);
        }

        static Point middle(Rect r)
        {
            return { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
        }

        void open()
        {
            panel->show({ { "a", u"Gravel", u"$1" }, { "b", u"Bricks", u"$2" }, { "c", u"Sand", u"$3" } }, { { "q", u"Ropes", u"$4" } });
            desktop.update({ });
        }
    };
} // namespace

TEST_CASE("the tabs sit on the ring, the first up and to the left, then clockwise")
{
    const Point first = footpath_tab_offset(footpath_panel::kControlsSlot);
    CHECK(first.x < 0);
    CHECK(first.y < 0);
    const Point second = footpath_tab_offset(footpath_panel::kFollowSlot);
    CHECK(second.x > first.x);
    // A third of a turn on from the first: level with the disc's middle, on its right.
    const Point paths = footpath_tab_offset(footpath_panel::kPathsSlot);
    CHECK(paths.x > 0);
    CHECK(paths.y == 0);
    const Point queues = footpath_tab_offset(footpath_panel::kQueuesSlot);
    CHECK(queues.y > 0);
}

TEST_CASE("the panel sits in the bottom-left corner with its controls out")
{
    Fixture f;
    CHECK_FALSE(f.panel->showing());
    f.open();
    CHECK(f.panel->showing());
    CHECK(f.panel->page() == FootpathPage::Controls);
    const Rect disc = f.panel->disc();
    CHECK(disc.x0 == info_panel::kDiscMargin);
    CHECK(disc.y1 == 700 - game_skins::over_tool_row(park_view::ToolRowEdge::Bottom)); // Over the tool row, as the land panel stands
    const Rect strip = f.panel->strip();
    CHECK(strip.x0 < disc.x1);
    CHECK(strip.x1 > disc.x1);
    CHECK(f.panel->covers(Fixture::middle(disc)));
    CHECK(f.panel->covers({ strip.x1 - 20, strip.y1 - 20 }));
    CHECK_FALSE(f.panel->covers({ 900, 100 }));
    for (usize i = 0; i < kFootpathControls; ++i)
        CHECK(f.panel->control(i).visible);
    CHECK(f.panel->tab(FootpathPage::Controls).on);
}

TEST_CASE("a control pressed is heard once, and one that cannot be used is not")
{
    Fixture f;
    f.open();
    f.click(Fixture::middle(f.panel->control(1).rect()));
    CHECK(f.panel->take_control() == std::optional<usize> { 1 });
    CHECK_FALSE(f.panel->take_control());

    std::array<bool, kFootpathControls> usable { };
    usable.fill(true);
    usable[0] = false;
    f.panel->set_controls(usable, 5, false);
    f.desktop.update({ });
    f.click(Fixture::middle(f.panel->control(0).rect()));
    CHECK_FALSE(f.panel->take_control());
}

TEST_CASE("the line under the controls tells what the one under the pointer does")
{
    Fixture f;
    f.open();
    f.panel->set_status(u"Click somewhere");
    f.hover(Fixture::middle(f.panel->control(0).rect()));
    CHECK(f.panel->text_line().text == u"Turn left");
    CHECK(f.panel->status_line().text == u"Click somewhere");
    CHECK(f.panel->status_line().visible);
    f.hover({ 900, 100 });
    CHECK(f.panel->text_line().text.empty());
}

TEST_CASE("a style page lists the styles; choosing one marks it and goes back to the controls")
{
    Fixture f;
    f.open();
    f.click(Fixture::middle(f.panel->tab(FootpathPage::Paths).rect()));
    CHECK(f.panel->page() == FootpathPage::Paths);
    CHECK(f.panel->style_count() == 3);
    CHECK_FALSE(f.panel->control(0).visible);
    CHECK_FALSE(f.panel->status_line().visible);
    f.click(Fixture::middle(f.panel->style_button(2).rect()));
    const auto picked = f.panel->take_style();
    REQUIRE(picked);
    CHECK_FALSE(picked->queue);
    CHECK(picked->index == 2);
    CHECK(f.panel->page() == FootpathPage::Controls);
    REQUIRE(f.panel->chosen());
    CHECK(f.panel->chosen()->index == 2);

    f.click(Fixture::middle(f.panel->tab(FootpathPage::Queues).rect()));
    CHECK(f.panel->page() == FootpathPage::Queues);
    CHECK(f.panel->style_count() == 1);
    f.click(Fixture::middle(f.panel->style_button(0).rect()));
    const auto queue = f.panel->take_style();
    REQUIRE(queue);
    CHECK(queue->queue);
}

TEST_CASE("the open page's tab folds the strip away, and the close button hides the panel")
{
    Fixture f;
    f.open();
    f.click(Fixture::middle(f.panel->tab(FootpathPage::Controls).rect()));
    CHECK(f.panel->page() == FootpathPage::None);
    f.click(Fixture::middle(f.panel->tab(FootpathPage::Controls).rect()));
    CHECK(f.panel->page() == FootpathPage::Controls);

    CHECK(f.panel->following()); // The camera follows from the start
    f.click(Fixture::middle(f.panel->follow_tab().rect()));
    CHECK_FALSE(f.panel->following());
    CHECK_FALSE(f.panel->routing());
    f.click(Fixture::middle(f.panel->route_tab().rect()));
    CHECK(f.panel->routing());
    CHECK_FALSE(f.panel->following());
    // Removing and routing turn each other off.
    f.click(Fixture::middle(f.panel->remove_tab().rect()));
    CHECK(f.panel->removing());
    CHECK_FALSE(f.panel->routing());
    f.click(Fixture::middle(f.panel->route_tab().rect()));
    CHECK(f.panel->routing());
    CHECK_FALSE(f.panel->removing());

    f.click({ footpath_panel::kCloseLeft + info_panel::kCloseSize / 2, 700 - (game_skins::over_tool_row(park_view::ToolRowEdge::Bottom) - info_panel::kDiscMargin) - footpath_panel::kCloseBottom - info_panel::kCloseSize / 2 });
    CHECK_FALSE(f.panel->showing());
    CHECK(f.panel->take_closed());
    CHECK_FALSE(f.panel->take_closed());
}

TEST_CASE("the panel opens with its route, straight and remove tabs off again")
{
    Fixture f;
    f.open();
    f.click(Fixture::middle(f.panel->route_tab().rect()));
    f.click(Fixture::middle(f.panel->straight_tab().rect()));
    CHECK(f.panel->routing());
    CHECK(f.panel->straight());
    f.panel->hide();
    f.open();
    CHECK_FALSE(f.panel->routing());
    CHECK_FALSE(f.panel->straight());

    f.click(Fixture::middle(f.panel->remove_tab().rect()));
    CHECK(f.panel->removing());
    f.panel->hide();
    f.open();
    CHECK_FALSE(f.panel->removing());
}

TEST_CASE("the layout file's build panels stand where the panels stood on a 1280 by 720 screen: over a tool row along the bottom, in the corner beside one on the left")
{
    struct Want
    {
        park_view::ToolRowEdge edge = park_view::ToolRowEdge::Bottom;
        Rect disc;
        Rect close;
    };
    for (const Want& want : { Want { park_view::ToolRowEdge::Bottom, { 18, 500, 146, 628 }, { 9, 623, 23, 637 } }, Want { park_view::ToolRowEdge::Left, { 18, 574, 146, 702 }, { 9, 697, 23, 711 } } })
    {
        CAPTURE(static_cast<i32>(want.edge));
        const rct3::ui::InterfaceLayout& layout = rct3::ui::builtin_layout();
        StringTable strings;
        Desktop desktop;
        auto& paths = desktop.root().add<FootpathPanel>("paths", game_skins::footpath_panel_style(&builtin_palette(), want.edge, *read_build_panel(&layout, kFootpathPanelPart)), &strings);
        auto& land = desktop.root().add<LandPanel>("land", game_skins::land_panel_style(&builtin_palette(), want.edge, *read_build_panel(&layout, kLandPanelPart)), &strings);
        auto& pools = desktop.root().add<PoolPanel>("pools", game_skins::pool_panel_style(&builtin_palette(), want.edge, *read_build_panel(&layout, kPoolPanelPart)), &strings);
        auto& enclosures = desktop.root().add<EnclosurePanel>("enclosures", game_skins::enclosure_panel_style(&builtin_palette(), want.edge, *read_build_panel(&layout, kEnclosurePanelPart)), &strings);
        desktop.layout({ 0, 0, 1280, 720 });
        CHECK(paths.disc() == want.disc);
        CHECK(land.disc() == want.disc);
        CHECK(pools.disc() == want.disc);
        CHECK(enclosures.disc() == want.disc);
        for (const Widget* panel : { static_cast<const Widget*>(&paths), static_cast<const Widget*>(&land), static_cast<const Widget*>(&pools), static_cast<const Widget*>(&enclosures) })
        {
            CAPTURE(panel->name());
            CHECK(panel->find("close")->rect() == want.close);
        }
        CHECK(paths.find_as<widgets::Button>("hide")->icon == "WhiteArrow_Left");
        CHECK(land.find_as<widgets::Button>("hide")->icon == "WhiteArrow_Left");
        CHECK(enclosures.find_as<widgets::Button>("hide")->icon == "WhiteArrow_Left");
    }
}

TEST_CASE("a build panel part that names the other corner is an error")
{
    const auto other = rct3::ui::parse_layout(R"({ "build.land": { "kind": "round_panel", "place": { "anchor": "bottom_right", "offset": [18, 18] } } })", rct3::ui::builtin_layout());
    REQUIRE(other);
    const auto place = read_build_panel(&*other, kLandPanelPart);
    REQUIRE(!place);
    CHECK(place.error() == "build.land: this round_panel's anchor is bottom_left");
}
