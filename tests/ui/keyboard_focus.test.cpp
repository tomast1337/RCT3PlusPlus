// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/keyboard_focus.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::skin;
using namespace rct3::ui::font;

namespace
{
    class Focusable : public Widget
    {
    public:
        using Widget::Widget;
        [[nodiscard]] bool takes_focus() const override
        {
            return true;
        }
    };

    struct Tree
    {
        Widget root { "root" };
        Focusable& a = root.add<Focusable>("a");
        Widget& group = root.add<Widget>("group");
        Focusable& b = group.add<Focusable>("b");
        Focusable& c = group.add<Focusable>("c");
        Focusable& d = root.add<Focusable>("d");
    };

    KeyboardState tab(bool shift = false)
    {
        KeyboardState k;
        k.presses.push_back({ Key::Tab, shift });
        return k;
    }
} // namespace

TEST_CASE("the focus order is tree order, wrapping both ways")
{
    Tree t;
    CHECK(rct3::core::as_pointer(next_focus(&t.root, std::nullopt, false)) == &t.a);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, std::nullopt, true)) == &t.d);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, t.a, false)) == &t.b);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, t.c, false)) == &t.d);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, t.d, false)) == &t.a);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, t.a, true)) == &t.d);
    CHECK(rct3::core::as_pointer(next_focus(&t.root, t.b, true)) == &t.a);

    SUBCASE("hidden and disabled widgets are skipped, with what is inside them")
    {
        t.group.visible = false;
        CHECK(rct3::core::as_pointer(next_focus(&t.root, t.a, false)) == &t.d);
        t.group.visible = true;
        t.d.enabled = false;
        CHECK(rct3::core::as_pointer(next_focus(&t.root, t.c, false)) == &t.a);
    }
    SUBCASE("nothing when nothing takes it")
    {
        Widget empty;
        CHECK(!next_focus(&empty, std::nullopt, false));
    }
}

TEST_CASE("tab moves the focus within the top-most window and shows it")
{
    Desktop desktop;
    Widget& back = desktop.root().add<Widget>("back");
    back.add<Focusable>("x");
    Widget& top = desktop.root().add<Widget>("top");
    Focusable& first = top.add<Focusable>("first");
    Focusable& second = top.add<Focusable>("second");
    desktop.layout({ 0, 0, 100, 100 });

    const auto keyboard_state = tab();
    desktop.update({ }, &keyboard_state);
    CHECK(rct3::core::as_pointer(desktop.keyboard_focus()) == &first);
    CHECK(desktop.keyboard_focus_shown());
    const auto keyboard_state_2 = tab();
    desktop.update({ }, &keyboard_state_2);
    CHECK(rct3::core::as_pointer(desktop.keyboard_focus()) == &second);
    const auto keyboard_state_3 = tab();
    desktop.update({ }, &keyboard_state_3);
    CHECK(rct3::core::as_pointer(desktop.keyboard_focus()) == &first);
    const auto keyboard_state_4 = tab(true);
    desktop.update({ }, &keyboard_state_4);
    CHECK(rct3::core::as_pointer(desktop.keyboard_focus()) == &second);

    SUBCASE("a press hides the mark")
    {
        desktop.update({ { 50, 50 }, true, true });
        CHECK_FALSE(desktop.keyboard_focus_shown());
    }
    SUBCASE("the mark is drawn around the focused widget")
    {
        second.placement = top_left(10, 10, 20, 20);
        desktop.layout({ 0, 0, 100, 100 });
        DrawList list;
        const SkinLibrary skins;
        const FontSet fonts;
        DrawContext context { list, skins, fonts };
        desktop.draw(&context);
        const f32 o = desktop.focus_mark_style.outset;
        f32 x0 = 1e9f;
        f32 x1 = -1e9f;
        for (const Vertex& v : list.vertices())
        {
            x0 = std::min(x0, v.x);
            x1 = std::max(x1, v.x);
        }
        CHECK(x0 == 10 - o);
        CHECK(x1 == 30 + o);
    }
}

TEST_CASE("the mark is cut by clipping ancestors")
{
    Widget root;
    Widget& view = root.add<Widget>("view");
    view.clip_children = true;
    Focusable& f = view.add<Focusable>("f");
    // Not laid out: every rectangle is empty, so the clip hides everything.
    DrawList list;
    draw_focus_mark(&list, &f, { });
    CHECK(list.vertices().empty());
    CHECK(!list.clip());
}
