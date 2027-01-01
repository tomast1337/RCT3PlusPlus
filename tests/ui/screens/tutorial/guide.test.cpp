// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/tutorial/guide.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/font/set.hpp"
#include "ui/game_style.hpp"
#include "ui/widgets/button.hpp"

#include <array>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::tutorial;
using namespace rct3::ui::font;

namespace
{
    constexpr Rect kView { 0, 0, 1024, 768 };

    save::model::TutorialScript lessons()
    {
        save::model::TutorialScript s;
        s.name = "Lessons";
        s.title = "Looking about";
        s.steps.push_back({ .title = "Step 1", .text = "Look around." });
        s.steps.push_back({ .title = "Step 2", .text = "Build.", .window_position = 1, .window_width = 400 });
        s.steps.push_back({ .title = "Step 3", .text = "Done.", .window_position = 2, .window_width = 281 });
        return s;
    }

    // Letters 10 wide, spaces 5, lines 20 apart.
    Font test_font()
    {
        ovl::Font f;
        f.metrics = { 0.1f, 1.5f, 0.5f };
        f.has_code_table = true;
        for (char16_t c = u'a'; c <= u'z'; ++c)
            f.glyphs.push_back({ c, 1, 0, { 0, 0, 0.1f, 0.1f }, { 0, 0 }, 0 });
        f.glyphs.push_back({ u' ', 0.5f, 0, { 0, 1, 0, 1 }, { 0, 0 }, 0 });
        const std::array<Font::Page, 1> pages = { { { 3, 100, 100 } } };
        return Font::from(&f, pages);
    }

    PointerState at(f32 x, f32 y, bool down = false)
    {
        return { { x, y }, down, true };
    }

    struct Fixture
    {
        StringTable strings;
        FontSet fonts;
        Desktop desktop;
        TutorialGuide* window = nullptr;

        explicit Fixture(save::model::TutorialScript script = lessons())
        {
            fonts.set(FontRole::Small, test_font());
            strings.add("TutorialText_Lessons_Step1_Text", u"Regardez.");
            strings.add("TutorialWindow_Continue", u"On");
            const auto guide_style = game_skins::tutorial_guide_style(&builtin_palette());
            window = &desktop.root().add<TutorialGuide>("tutorial", &guide_style, *build_tutorial_guide(&rct3::ui::builtin_layout(), &builtin_palette()), &strings, std::move(script));
            desktop.layout(kView);
            update();
        }

        void update(PointerState pointer = { })
        {
            desktop.update(pointer, { 0, &fonts });
        }
    };
} // namespace

TEST_CASE("a step's text is the language's where the strings have it, else the park's")
{
    StringTable strings;
    strings.add("TutorialText_Lessons_Step2_StepTitle", u"Deux");
    const save::model::TutorialScript s = lessons();
    const TutorialStepText first = tutorial_step_text(&strings, &s, 0);
    CHECK(first.title == u"Step 1");
    CHECK(first.text == u"Look around.");
    CHECK(tutorial_step_text(&strings, &s, 1).title == u"Deux");
    CHECK(tutorial_step_text(&strings, &s, 5).text.empty());
}

TEST_CASE("the tutorial's name is the language's where the strings have it, else the park's")
{
    StringTable strings;
    const save::model::TutorialScript s = lessons();
    CHECK(tutorial_title(&strings, &s) == u"Looking about");
    strings.add("TutorialText_Lessons_Title", u"Regarder");
    CHECK(tutorial_title(&strings, &s) == u"Regarder");
}

TEST_CASE("a step's stored place: the top-right or bottom-right corner, else the middle")
{
    CHECK(tutorial_guide_place(0) == TutorialGuidePlace::Centre);
    CHECK(tutorial_guide_place(1) == TutorialGuidePlace::TopRight);
    CHECK(tutorial_guide_place(2) == TutorialGuidePlace::BottomRight);
    CHECK(tutorial_guide_place(3) == TutorialGuidePlace::Centre);
    CHECK(tutorial_guide_place(-7) == TutorialGuidePlace::Centre);
}

TEST_CASE("the page is at least the floor wide and tall, and grows with the text")
{
    TutorialGuideStyle style;
    style.window.content_inset = { 8, 70, 13, 13 };
    style.min_width = 282;
    style.min_page_width = 281;
    style.min_page_height = 220;
    style.text_top = 5;
    style.text_gap = 15;

    SUBCASE("no stored width, or a nonsense one, gives the floor")
    {
        for (const f32 stored : { 0.0f, -1000.0f, 100.0f })
        {
            const TutorialGuideSize s = tutorial_guide_size(&style, stored, 20, 30);
            CHECK(s.page.x == doctest::Approx(281));
            CHECK(s.page.y == doctest::Approx(220));
            CHECK(s.window.x == doctest::Approx(281 + 21));
            CHECK(s.window.y == doctest::Approx(220 + 83));
        }
    }
    SUBCASE("a wider page and longer text")
    {
        const TutorialGuideSize s = tutorial_guide_size(&style, 400, 300, 30);
        CHECK(s.page.x == doctest::Approx(400));
        CHECK(s.page.y == doctest::Approx(5 + 300 + 15 + 30));
        CHECK(s.window.x == doctest::Approx(421));
        CHECK(s.window.y == doctest::Approx(350 + 83));
    }
    SUBCASE("the window never gets narrower than its own floor")
    {
        style.min_page_width = 200;
        CHECK(tutorial_guide_size(&style, 0, 0, 30).window.x == doctest::Approx(282));
    }
    const TutorialGuideStyle tutorial_guide_style;
    CHECK(tutorial_guide_text_width(&tutorial_guide_style, 281) == doctest::Approx(275));
}

TEST_CASE("the corners keep the margin from the desktop's edges")
{
    TutorialGuideStyle style;
    style.screen_margin = 24;
    const Point size { 300, 400 };
    const auto placement = tutorial_guide_placement(&style, TutorialGuidePlace::Centre, size);
    CHECK(place(&placement, kView) == Rect { 362, 184, 662, 584 });
    const auto top_right = tutorial_guide_placement(&style, TutorialGuidePlace::TopRight, size);
    CHECK(place(&top_right, kView) == Rect { 700, 24, 1000, 424 });
    const auto bottom_right = tutorial_guide_placement(&style, TutorialGuidePlace::BottomRight, size);
    CHECK(place(&bottom_right, kView) == Rect { 700, 344, 1000, 744 });
}

TEST_CASE("the window shows the tutorial's name, the step line and the text, with no close button")
{
    Fixture f;
    CHECK(f.window->title == u"Looking about");
    CHECK(f.window->step_line().text == u"Step 1");
    CHECK(f.window->text().text == u"Regardez.");
    CHECK(f.window->continue_button().text == u"On");
    CHECK_FALSE(f.window->find("close")->visible);
    CHECK(f.window->icon == game_skins::kTutorialGuide);

    const TutorialGuideStyle style = game_skins::tutorial_guide_style(&builtin_palette());
    const Rect page = f.window->content().rect();
    const Rect quit = f.window->quit_button().rect();
    const Rect go = f.window->continue_button().rect();
    CHECK(quit == Rect { page.x0, page.y1 - 30, page.x0 + 90, page.y1 });
    CHECK(go == Rect { page.x1 - 90, page.y1 - 30, page.x1, page.y1 });
    CHECK(f.window->text().rect().y0 == doctest::Approx(page.y0 + style.text_top));
    // The step line sits between the title rule and the page.
    const Rect line = f.window->step_line().rect();
    CHECK(line.y0 == doctest::Approx(f.window->rect().y0 + style.step_line.y0));
    CHECK(line.y1 <= page.y0);
}

TEST_CASE("each step goes to its own place, and stays put within the step")
{
    Fixture f;
    const TutorialGuideStyle style = game_skins::tutorial_guide_style(&builtin_palette());

    // Step one goes in the middle at the floor size.
    const TutorialGuideSize first = tutorial_guide_size(&style, 0, 20, 30);
    Rect r = f.window->rect();
    CHECK(r.width() == doctest::Approx(first.window.x));
    CHECK(r.height() == doctest::Approx(first.window.y));
    CHECK(r.x0 + r.x1 == doctest::Approx(1024));
    CHECK(r.y0 + r.y1 == doctest::Approx(768));

    SUBCASE("updates do not move it")
    {
        f.update();
        f.update();
        CHECK(f.window->rect() == r);
    }
    SUBCASE("a drag holds within the step")
    {
        f.update(at(r.x0 + 100, r.y0 + 5, true));
        f.update(at(r.x0 + 60, r.y0 + 45, true));
        f.update(at(r.x0 + 60, r.y0 + 45, false));
        f.update();
        CHECK(f.window->rect().x0 == doctest::Approx(r.x0 - 40));
        CHECK(f.window->rect().y0 == doctest::Approx(r.y0 + 40));
    }

    // Step two asks for the top-right corner and a wider page.
    f.window->continue_button().click();
    f.update();
    CHECK(f.window->step() == 1);
    CHECK(f.window->step_line().text == u"Step 2");
    r = f.window->rect();
    CHECK(r.width() == doctest::Approx(400 + 21));
    CHECK(r.x1 == doctest::Approx(1024 - style.screen_margin));
    CHECK(r.y0 == doctest::Approx(style.screen_margin));

    // The last step, bottom-right, has no Continue.
    f.window->continue_button().click();
    f.update();
    CHECK(f.window->step() == 2);
    CHECK_FALSE(f.window->continue_button().visible);
    CHECK(f.window->rect().y1 == doctest::Approx(768 - style.screen_margin));
}

TEST_CASE("a long text makes the window taller, keeping it in its place")
{
    save::model::TutorialScript s = lessons();
    s.name = "Long"; // Not the name the fixture's strings replace step one's text under
    for (i32 i = 0; i < 40; ++i)
        s.steps[0].text += "word word word word ";
    Fixture f(std::move(s));
    const Rect r = f.window->rect();
    const auto guide_style = game_skins::tutorial_guide_style(&builtin_palette());
    CHECK(r.height() > tutorial_guide_size(&guide_style, 0, 0, 30).window.y);
    CHECK(r.y0 + r.y1 == doctest::Approx(768));
}

TEST_CASE("quit and Escape ask to leave, and the window stays")
{
    Fixture f;
    CHECK_FALSE(f.window->take_quit());
    f.window->quit_button().click();
    f.update();
    CHECK(f.window->take_quit());
    CHECK_FALSE(f.window->take_quit());
    CHECK(f.desktop.root().find("tutorial"));
    CHECK(f.window->cancel_button == &f.window->quit_button());
}

namespace
{
    using save::model::TutorialTriggerKind;

    // Park paths the controls table knows: a tool's panel that works in the view, and the park view alone.
    constexpr std::string_view kPathTool = "WindowArea:Editor:PathEditor";
    constexpr std::string_view kParkView = "WindowArea:Desktop:RCTDesktop";
    constexpr std::string_view kPathPanel = "footpaths";

    save::model::TutorialScript waiting_for(TutorialTriggerKind kind, std::string_view target, u32 repeats = 0)
    {
        save::model::TutorialScript s = lessons();
        s.steps[0].triggers.push_back({ .kind = kind, .target = std::string(target) });
        s.steps[0].allowed.push_back({ .target = std::string(target) });
        s.steps[0].repeats = repeats;
        return s;
    }
} // namespace

TEST_CASE("a step moves on once what it waits for happens")
{
    SUBCASE("a window opening, as often as the step asks")
    {
        Fixture f(waiting_for(TutorialTriggerKind::Opened, kPathTool, 1));
        Widget& panel = f.desktop.root().add<Widget>(std::string(kPathPanel));
        panel.visible = false;
        f.window->lead(&f.desktop, 0);
        for (const bool open : { true, false, true })
        {
            CHECK(f.window->step() == 0);
            panel.visible = open;
            f.window->lead(&f.desktop, 0);
        }
        CHECK(f.window->step() == 1);
        CHECK(f.window->continue_button().visible);
    }
    SUBCASE("a window closing")
    {
        Fixture f(waiting_for(TutorialTriggerKind::Closed, kPathTool));
        Widget& panel = f.desktop.root().add<Widget>(std::string(kPathPanel));
        f.window->lead(&f.desktop, 0);
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 0);
        panel.close();
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 1);
    }
    SUBCASE("anything placed")
    {
        Fixture f(waiting_for(TutorialTriggerKind::Placed, "Anything"));
        f.window->lead(&f.desktop, 4);
        f.window->lead(&f.desktop, 4);
        CHECK(f.window->step() == 0);
        f.window->lead(&f.desktop, 5);
        CHECK(f.window->step() == 1);
    }
    SUBCASE("a control shown already, once pressed")
    {
        struct Pad : Widget
        {
            using Widget::Widget;
            bool takes_pointer() const override
            {
                return true;
            }
        };
        Fixture f(waiting_for(TutorialTriggerKind::Opened, kPathTool));
        Widget& panel = f.desktop.root().add<Pad>(std::string(kPathPanel));
        panel.placement = top_left(0, 600, 100, 100);
        f.desktop.layout(kView);
        f.window->lead(&f.desktop, 0);
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 0);
        f.update(at(50, 650, true));
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 1);
    }
    SUBCASE("one of the widgets a key names opening as another closes")
    {
        Fixture f(waiting_for(TutorialTriggerKind::Opened, "WindowArea:Editor:SceneryItemPlacementEditor:AttractionPlacementEditor:Editor.GUI2_PlaceAttractionDetails"));
        Widget& placing = f.desktop.root().add<Widget>("placing");
        placing.add<Widget>("IconAttractionEditorRotate");
        Widget& design = f.desktop.root().add<Widget>("design_placing");
        design.add<Widget>("IconAttractionEditorRotate");
        design.visible = false;
        f.window->lead(&f.desktop, 0);
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 0);
        design.visible = true;
        placing.visible = false;
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 1);
    }
    SUBCASE("a window already open as the step starts")
    {
        Fixture f(waiting_for(TutorialTriggerKind::AlreadyShown, kPathTool));
        f.desktop.root().add<Widget>(std::string(kPathPanel));
        f.window->lead(&f.desktop, 0);
        CHECK(f.window->step() == 1);
    }
}

TEST_CASE("a step waiting on a control we lack offers Continue instead")
{
    Fixture f(waiting_for(TutorialTriggerKind::Opened, "WindowArea:Nothing.LikeThis"));
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);
}

TEST_CASE("a step in the middle goes to the top-right corner when it would hide what it leaves usable")
{
    constexpr std::string_view kBuildList = "WindowArea:MinimisableWindow:ObjectSelectionWindow";
    const TutorialGuideStyle style = game_skins::tutorial_guide_style(&builtin_palette());
    save::model::TutorialScript s = lessons();
    s.steps[0].allowed.push_back({ .target = std::string(kBuildList) });
    Fixture f(std::move(s));
    const Rect middle = f.window->rect();
    Widget& list = f.desktop.root().add<Widget>("build_list");

    SUBCASE("a window beside it leaves it in the middle")
    {
        list.placement = top_left(0, 0, 100, 100);
        f.desktop.layout(kView);
        f.window->lead(&f.desktop, 0);
        f.update();
        CHECK(f.window->rect() == middle);
    }
    SUBCASE("a window under it moves it")
    {
        list.placement = centred(300, 400);
        f.desktop.layout(kView);
        f.window->lead(&f.desktop, 0);
        f.update();
        CHECK(f.window->rect().x1 == doctest::Approx(1024 - style.screen_margin));
        CHECK(f.window->rect().y0 == doctest::Approx(style.screen_margin));
    }
}

TEST_CASE("a step limits the desktop to what it leaves usable")
{
    save::model::TutorialScript s = lessons();

    SUBCASE("nothing listed shuts all but the guide, the park included")
    {
        Fixture f(s);
        f.window->lead(&f.desktop, 0);
        REQUIRE(f.desktop.limit);
        CHECK_FALSE(f.desktop.limit->park_view);
    }
    SUBCASE("a listed tool leaves its panel usable and the park too")
    {
        s.steps[0].allowed.push_back({ .target = std::string(kPathTool), .marked = true });
        s.steps[0].flashing = kPathTool;
        Fixture f(s);
        Widget& panel = f.desktop.root().add<Widget>(std::string(kPathPanel));
        f.window->lead(&f.desktop, 0);
        REQUIRE(f.desktop.limit);
        CHECK(f.desktop.limit->park_view);
        CHECK(panel.guidance.usable);
        CHECK(panel.guidance.marked);
        CHECK(panel.guidance.flashing);
    }
    SUBCASE("the park view alone")
    {
        s.allowed.push_back({ .target = std::string(kParkView) });
        Fixture f(s);
        f.window->lead(&f.desktop, 0);
        REQUIRE(f.desktop.limit);
        CHECK(f.desktop.limit->park_view);
    }
    SUBCASE("the info panel's round view leaves the panel's tabs shut")
    {
        s.steps[0].allowed.push_back({ .target = "WindowArea:GUI2_AttractionCircularViewport", .marked = true });
        Fixture f(s);
        Widget& info = f.desktop.root().add<Widget>("info");
        const Widget& tab = info.add<Widget>("tab");
        f.window->lead(&f.desktop, 0);
        REQUIRE(f.desktop.limit);
        CHECK_FALSE(info.guidance.usable);
        CHECK_FALSE(tab.guidance.usable);
    }
    SUBCASE("a listed control we lack lifts the limit")
    {
        s.steps[0].allowed.push_back({ .target = "WindowArea:Nothing.LikeThis" });
        Fixture f(s);
        f.window->lead(&f.desktop, 0);
        CHECK_FALSE(f.desktop.limit);
    }
}

TEST_CASE("a step may keep the guide on top and put the camera back")
{
    save::model::TutorialScript s = lessons();
    s.steps[0].on_top = true;
    s.steps[0].normal_camera = true;
    Fixture f(s);
    Widget& other = f.desktop.root().add<Widget>("other");
    f.window->lead(&f.desktop, 0);
    CHECK(f.desktop.root().children().back().get() == f.window);
    CHECK(f.window->take_normal_camera());
    CHECK_FALSE(f.window->take_normal_camera());

    SUBCASE("not above a question")
    {
        other.modal = true;
        f.desktop.root().raise(&other);
        f.window->lead(&f.desktop, 0);
        CHECK(f.desktop.root().children().back().get() == &other);
    }
}

TEST_CASE("a step that shuts all the player could act on offers Continue")
{
    constexpr std::string_view kRaise = "WindowArea:Button:PopUpButton:RaiseButton.GUI2_TerrainMaster";
    save::model::TutorialScript s = waiting_for(TutorialTriggerKind::Pressed, kRaise);
    Fixture f(s);
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);

    Widget& raise = f.desktop.root().add<Widget>("land_panel").add<Widget>("Land_Brush_Height_Raise");
    f.window->lead(&f.desktop, 0);
    CHECK_FALSE(f.window->continue_button().visible);

    raise.enabled = false;
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);
}

TEST_CASE("a step leaving the park usable offers Continue while what works in it is put away")
{
    constexpr std::string_view kTrack = "WindowArea:Editor:AttractionEditor:Editor.PlaceTrackArea";
    Fixture f(waiting_for(TutorialTriggerKind::Pressed, kTrack));
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);

    f.desktop.root().add<Widget>("placing").add<Widget>("body").add<Widget>("construction");
    f.window->lead(&f.desktop, 0);
    CHECK_FALSE(f.window->continue_button().visible);
}

TEST_CASE("a step whose only usable control is a tab already open, while what it waits on is missing, offers Continue")
{
    save::model::TutorialScript s = waiting_for(TutorialTriggerKind::Opened, "WindowArea:Button:SegmentTypeButton");
    s.steps[0].allowed.push_back({ .target = "WindowArea:Button:PopUpButton:Paths.GUI2_PoolMaster" });
    Fixture f(s);
    widgets::Button& tab = f.desktop.root().add<Widget>("pool_panel").add<widgets::Button>("Pool_PathPanel", std::string { }, std::string { });
    tab.toggle = true;
    f.window->lead(&f.desktop, 0);
    CHECK_FALSE(f.window->continue_button().visible);

    tab.on = true;
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);
}

TEST_CASE("a step leaving usable a control we lack shuts nothing and offers Continue")
{
    save::model::TutorialScript s = waiting_for(TutorialTriggerKind::Pressed, "WindowArea:Button:PopUpButton:RaiseButton.GUI2_TerrainMaster");
    s.steps[0].allowed.push_back({ .target = "WindowArea:Nothing.LikeThis" });
    Fixture f(s);
    f.desktop.root().add<Widget>("land_panel").add<Widget>("Land_Brush_Height_Raise");
    f.window->lead(&f.desktop, 0);
    CHECK_FALSE(f.desktop.limit.has_value());
    CHECK(f.window->continue_button().visible);
}

TEST_CASE("a step whose awaited control shows only greyed out offers Continue, though others stay usable")
{
    constexpr std::string_view kRaise = "WindowArea:Button:PopUpButton:RaiseButton.GUI2_TerrainMaster";
    constexpr std::string_view kPaint = "WindowArea:Button:PopUpButton:BaseButton.GUI2_PaintMaster";
    save::model::TutorialScript s = waiting_for(TutorialTriggerKind::Pressed, kRaise);
    s.steps[0].allowed.push_back({ .target = std::string(kPaint) });
    Fixture f(s);
    Widget& panel = f.desktop.root().add<Widget>("land_panel");
    panel.add<Widget>("Land_Brush_Paint_Base");
    f.window->lead(&f.desktop, 0);
    CHECK_FALSE(f.window->continue_button().visible); // The awaited control may show yet

    Widget& raise = panel.add<Widget>("Land_Brush_Height_Raise");
    raise.enabled = false;
    f.window->lead(&f.desktop, 0);
    CHECK(f.window->continue_button().visible);
}

TEST_CASE("the layout file's tutorial guide puts the text and the buttons where the window has them on a 1280 by 720 screen")
{
    Fixture f;
    f.desktop.layout({ 0, 0, 1280, 720 });
    const TutorialGuideStyle style = game_skins::tutorial_guide_style(&builtin_palette());
    const Rect in = style.window.content_inset;
    const Rect window = f.window->rect();
    CHECK(window.x0 + window.x1 == doctest::Approx(1280));
    CHECK(window.y0 + window.y1 == doctest::Approx(720));
    const Rect page = f.window->content().rect();
    CHECK(page == Rect { window.x0 + in.x0, window.y0 + in.y0, window.x1 - in.x1, window.y1 - in.y1 });
    CHECK(page.width() == doctest::Approx(281));
    CHECK(f.window->content().find("quit")->rect() == Rect { page.x0, page.y1 - 30, page.x0 + 90, page.y1 });
    CHECK(f.window->content().find("continue")->rect() == Rect { page.x1 - 90, page.y1 - 30, page.x1, page.y1 });
    CHECK(f.window->content().find("text")->rect() == Rect { page.x0 + 3, page.y0 + 5, page.x0 + 278, page.y1 - 30 });
}

TEST_CASE("a tutorial guide part without a button is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "tutorial.guide": { "kind": "group", "children": [ { "kind": "label", "name": "text" }, { "kind": "button", "name": "quit" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_tutorial_guide(&*without, &builtin_palette());
    REQUIRE(!held);
    CHECK(held.error() == "tutorial.guide needs a button named continue");
}
