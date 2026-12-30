// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/front/screen.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"

#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::front;
namespace units = rct3::units;

namespace
{
    StringTable strings()
    {
        StringTable t;
        t.add("FrontScreen_Play_TT", u"Ride");
        t.add("FrontScreen_Play_Help", u"Go riding");
        t.add("FrontScreen_Options_TT", u"Settings");
        t.add("FrontScreen_Exit_TT", u"Leave");
        return t;
    }

    // Updates until everything has arrived.
    void settle(Desktop* desktop)
    {
        for (i32 i = 0; i < 300; ++i)
            desktop->update({ }, { units::Seconds { 1.0f / 30 }, nullptr });
    }

    struct Fixture
    {
        StringTable table = strings();
        Desktop desktop;
        FrontScreen* screen = nullptr;

        explicit Fixture(std::array<bool, kExpansionCount> expansions = { true, true })
        {
            screen = &desktop.root().add<FrontScreen>("front", *read_front_menus(&rct3::ui::builtin_layout()), &table, expansions, "English");
            desktop.layout({ 0, 0, 1024, 768 });
        }
        void click(std::optional<FrontButton&> b)
        {
            REQUIRE(b);
            b->click();
            desktop.update({ }, { units::Seconds { 1.0f / 30 }, nullptr });
        }
    };
} // namespace

TEST_CASE("every menu entry is reachable and every sub-menu returns to its parent")
{
    const FrontMenus menus = *read_front_menus(&rct3::ui::builtin_layout());
    const auto front_menu = [&](FrontMenu menu) -> const FrontMenuInfo& { return menus.of_menu[static_cast<usize>(menu)]; };
    for (usize m = 0; m < kFrontMenuCount; ++m)
    {
        const FrontMenuInfo& info = front_menu(static_cast<FrontMenu>(m));
        CHECK_FALSE(info.entries.empty());
        CHECK(info.entries.size() <= front_screen::kMaxMenuEntries);
        for (const FrontEntry& e : info.entries)
        {
            CHECK_FALSE(e.label_key.empty());
            CHECK_FALSE(e.icon.empty());
            if (e.action == FrontAction::OpenMenu)
                CHECK(front_menu(e.menu).parent == static_cast<FrontMenu>(m));
        }
    }
}

TEST_CASE("buttons open menus, back returns, other buttons are requests")
{
    Fixture f;
    CHECK(f.screen->current() == FrontMenu::Main);
    CHECK_FALSE(f.screen->back_button().visible);

    f.click(f.screen->button(FrontMenu::Main, 0)); // Play
    CHECK(f.screen->current() == FrontMenu::Play);
    CHECK(f.screen->back_button().visible);
    CHECK_FALSE(f.screen->take_request());

    f.click(f.screen->button(FrontMenu::Play, 2)); // Sandbox
    CHECK(f.screen->current() == FrontMenu::Sandbox);
    f.click(f.screen->button(FrontMenu::Sandbox, 0));
    CHECK(f.screen->take_request() == FrontRequest { FrontAction::NewSandbox, 0 });

    f.click(f.screen->back_button());
    CHECK(f.screen->current() == FrontMenu::Play);
    CHECK(f.screen->on_key({ Key::Escape }));
    CHECK(f.screen->current() == FrontMenu::Main);
    CHECK(f.screen->on_key({ Key::Escape })); // Nothing further back: it asks to quit
    CHECK(f.screen->take_request() == FrontRequest { FrontAction::Quit, 0 });

    f.click(f.screen->button(FrontMenu::Main, 2));
    CHECK(f.screen->take_request() == FrontRequest { FrontAction::Options, 0 });
    f.click(f.screen->quit_button());
    CHECK(f.screen->take_request() == FrontRequest { FrontAction::Quit, 0 });
    CHECK_FALSE(f.screen->take_request());
}

TEST_CASE("only the open menu's buttons count, and only those of installed packs work")
{
    Fixture f({ true, false });
    f.click(f.screen->button(FrontMenu::Tools, 0)); // Not open: ignored
    CHECK_FALSE(f.screen->take_request());

    f.screen->open(FrontMenu::Campaigns);
    CHECK(f.screen->button(FrontMenu::Campaigns, 1)->enabled);
    CHECK_FALSE(f.screen->button(FrontMenu::Campaigns, 2)->enabled);
    f.click(f.screen->button(FrontMenu::Campaigns, 1));
    CHECK(f.screen->take_request() == FrontRequest { FrontAction::Campaign, 1 });
    // One badge, for the installed pack.
    CHECK(f.screen->find("badge0"));
    CHECK(!f.screen->find("badge1"));
}

TEST_CASE("the last pack's badge comes first round the circle")
{
    Fixture f;
    f.desktop.update({ }, { units::Seconds { 1.0f / 30 }, nullptr });
    auto first = f.screen->find("badge0");
    auto last = f.screen->find("badge1");
    REQUIRE(first);
    REQUIRE(last);
    CHECK(last->rect().x0 > first->rect().x0);
    CHECK(last->rect().width() == doctest::Approx(front_screen::kBadgeSize));
}

TEST_CASE("names show beside the buttons once they arrive, and go with the menu")
{
    Fixture f;
    f.desktop.update({ }, { units::Seconds { 1.0f / 30 }, nullptr });
    CHECK(f.screen->label(0).empty());
    settle(&f.desktop);
    CHECK(f.screen->label(0) == u"Ride");
    CHECK(f.screen->label(2) == u"Settings");
    CHECK(f.screen->label_alpha(0) == doctest::Approx(1));

    // The buttons have flown to the left edge.
    const Rect r = f.screen->button(FrontMenu::Main, 0)->rect();
    CHECK(r.x1 < 200);

    f.screen->open(FrontMenu::Tools);
    CHECK(f.screen->label(0).empty());
    CHECK(f.screen->label_alpha(0) == 0);
    settle(&f.desktop);
    // The main menu has moved out of the way and is no longer shown.
    CHECK(f.screen->button(FrontMenu::Main, 0)->rect().x1 < 0);
}

TEST_CASE("the help lines show what the pointer is on")
{
    Fixture f;
    settle(&f.desktop);
    const Rect r = f.screen->button(FrontMenu::Main, 0)->rect();
    const Point centre { (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2 };
    f.desktop.update({ centre, false, true }, { units::Seconds { 1.0f / 30 }, nullptr });
    CHECK(f.screen->help_title() == u"Ride");
    CHECK(f.screen->help_text() == u"Go riding");
    f.desktop.update({ { 900, 100 }, false, true }, { units::Seconds { 1.0f / 30 }, nullptr });
    CHECK(f.screen->help_title().empty());
}

TEST_CASE("expansions count as installed when the strings name them")
{
    StringTable strings;
    strings.add("AOP_Name_1", u"Second pack");
    CHECK(named_expansions(&strings) == std::array { false, true });
}

TEST_CASE("a settled screen shows its buttons and labels at once")
{
    StringTable strings;
    strings.add("FrontScreen_Play_TT", u"Play");
    Desktop desktop;
    auto& screen = desktop.root().add<FrontScreen>("front", *read_front_menus(&rct3::ui::builtin_layout()), &strings, std::array { false, false }, "English");
    desktop.layout({ 0, 0, 1024, 768 });
    screen.settle();
    desktop.update({ });
    CHECK(screen.label_alpha(0) == 1);
}

TEST_CASE("the layout file's front screen puts each menu's buttons on the ring, top first, on a 1280 by 720 screen")
{
    StringTable table = strings();
    Desktop desktop;
    auto& screen = desktop.root().add<FrontScreen>("front", *read_front_menus(&rct3::ui::builtin_layout()), &table, std::array { true, true }, "English");
    desktop.layout({ 0, 0, 1280, 720 });
    settle(&desktop);
    desktop.layout({ 0, 0, 1280, 720 });
    const front_screen::Frame frame = front_screen::frame_for({ 0, 0, 1280, 720 });
    const std::array<std::string_view, 3> icons = { "FrontScreen_Icon_Play", "FrontScreen_Icon_Designers", "FrontScreen_Icon_Options" };
    for (usize i = 0; i < icons.size(); ++i)
    {
        const auto button = screen.button(FrontMenu::Main, i);
        REQUIRE(button);
        CHECK(button->name() == icons[i]);
        const Rect want = front_screen::button_rect(&frame, front_screen::on_ring(front_screen::menu_angle(i), front_screen::kMenuRadius), front_screen::kMenuButtonSize);
        CHECK(button->rect().x0 == doctest::Approx(want.x0).epsilon(0.01));
        CHECK(button->rect().y0 == doctest::Approx(want.y0).epsilon(0.01));
        CHECK(button->rect().width() == doctest::Approx(want.width()));
    }
    CHECK(screen.find("FrontScreen_MainMenu/FrontScreen_Icon_Play"));
    CHECK(screen.find("FrontScreen_SelectCampaign/FrontScreen_Icon_AOP1"));
}

TEST_CASE("a front screen in a layout file must hold every menu once, with buttons that do what a front screen can")
{
    const auto read_with = [](auto change) {
        rct3::ui::InterfaceLayout layout = rct3::ui::builtin_layout();
        change(&layout.parts[std::string(kFrontPart)]);
        const auto read = read_front_menus(&layout);
        return read ? std::string { } : read.error();
    };
    using rct3::config::Json;
    CHECK(read_with([](Json*) { }).empty());
    CHECK(read_with([](Json* front) { (*front)["menus"].erase(2); }) == "front leaves out the menu Tools");
    CHECK(read_with([](Json* front) { (*front)["menus"].push_back((*front)["menus"][0]); }) == "front/Main: there twice");
    CHECK(read_with([](Json* front) { (*front)["menus"][0]["name"] = "Cheats"; }) == "front/Cheats: no menu of that name");
    CHECK(read_with([](Json* front) { (*front)["menus"][0]["children"][2]["on"]["press"]["do"] = "front.fly"; }) == "front/Main/FrontScreen_Icon_Options: on.press: no action named \"front.fly\"");
    CHECK(read_with([](Json* front) { (*front)["menus"][0]["children"][0]["on"]["press"]["with"] = "Sandbox"; }) == "front/Main/FrontScreen_Icon_Play: opens Sandbox, whose parent is another menu");
    CHECK(read_with([](Json* front) { (*front)["menus"][5]["children"][1]["on"]["press"]["with"] = "7"; }) == "front/Campaigns/FrontScreen_Icon_AOP0: on.press: with is a game, 0 to 2");
    CHECK(read_with([](Json* front) { (*front)["menus"][0]["children"][0].erase("icon"); }) == "front/Main: a button needs an icon and a label");
    // Another order and another button: the screen follows the file.
    rct3::ui::InterfaceLayout layout = rct3::ui::builtin_layout();
    Json& main = layout.parts[std::string(kFrontPart)]["menus"][0]["children"];
    std::swap(main[0], main[2]);
    const auto menus = read_front_menus(&layout);
    REQUIRE(menus);
    CHECK(menus->of_menu[0].entries[0].action == FrontAction::Options);
    CHECK(menus->of_menu[0].entries[2].menu == FrontMenu::Play);
}
