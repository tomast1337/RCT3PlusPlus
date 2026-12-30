// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/inspect.hpp"

#include "ui/desktop.hpp"
#include "ui/widgets/button.hpp"

#include <doctest/doctest.h>

using namespace rct3::ui;
using namespace rct3::ui::widgets;

namespace
{
    /// Takes the pointer only on its left part, as a panel spanning the screen does by its corner.
    struct LeftPart : Widget
    {
        using Widget::Widget;
        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool covers(Point p) const override
        {
            return p.x < 20;
        }
    };
} // namespace

TEST_CASE("a widget is named by its class and found again by its path")
{
    Desktop desktop;
    Widget& window = desktop.root().add<Widget>("options");
    Button& ok = window.add<Button>("ok", "Btn");
    CHECK(type_name(&ok) == "Button");
    CHECK(type_name(&window) == "Widget");
    CHECK(widget_path(&ok) == "options/ok");
    CHECK(rct3::core::as_pointer(desktop.root().find(widget_path(&ok))) == &ok);
    CHECK(widget_path(&desktop.root()).empty());

    // The window lets the pointer through where it has nothing, and the desktop is never picked.
    window.placement = fill();
    ok.placement = top_left(10, 10, 20, 20);
    desktop.layout({ 0, 0, 100, 100 });
    CHECK(rct3::core::as_pointer(widget_at(&desktop.root(), { 15, 15 })) == &ok);
    CHECK(rct3::core::as_pointer(widget_at(&desktop.root(), { 60, 60 })) == nullptr);
    // Nor is an overlay over the whole screen, drawing here and there.
    Widget& overlay = desktop.root().add<Widget>("floaters");
    desktop.layout({ 0, 0, 100, 100 });
    CHECK(rct3::core::as_pointer(widget_at(&desktop.root(), { 60, 60 })) == nullptr);
    overlay.visible = false;
    ok.visible = false;
    CHECK(rct3::core::as_pointer(widget_at(&desktop.root(), { 15, 15 })) == nullptr);
    ok.visible = true;

    // A button covers all of its rectangle; a frame letting the pointer through has its own.
    const Rect b = covered_bounds(&ok);
    CHECK(b.x0 == 10);
    CHECK(b.x1 == 30);
    CHECK(covered_bounds(&window).x1 == 100);
    LeftPart& panel = desktop.root().add<LeftPart>("panel");
    desktop.layout({ 0, 0, 100, 100 });
    CHECK(panel.rect().x1 == 100);
    CHECK(covered_bounds(&panel).x1 == 20);
    CHECK(covered_bounds(&panel).y1 == 100);
    panel.visible = false;

    CHECK(in_tree(&desktop.root(), &ok));
    const Button loose("loose", "Btn");
    CHECK_FALSE(in_tree(&desktop.root(), &loose));
}

TEST_CASE("a layout is looked at by the deepest widget laid out at a point, frames and labels included")
{
    Desktop desktop;
    Widget& frame = desktop.root().add<Widget>("frame");
    frame.placement = top_left(10, 10, 60, 60);
    Widget& under = frame.add<Widget>("under");
    under.placement = top_left(0, 0, 30, 30);
    Widget& over = frame.add<Widget>("over");
    over.placement = top_left(20, 20, 30, 30);
    Widget& beyond = frame.add<Widget>("beyond");
    beyond.placement = top_left(70, 0, 10, 10);
    desktop.layout({ 0, 0, 100, 100 });
    const auto at = [&](Point p) { return rct3::core::as_pointer(laid_out_at(&frame, p)); };

    CHECK(at({ 15, 15 }) == &under);
    // Where two overlap, the one drawn last.
    CHECK(at({ 35, 35 }) == &over);
    // A frame that only holds others is found where nothing it holds is.
    CHECK(at({ 15, 65 }) == &frame);
    CHECK(at({ 5, 5 }) == nullptr);
    // A child may lie outside its parent, unless the parent cuts what it holds.
    CHECK(at({ 85, 15 }) == &beyond);
    frame.clip_children = true;
    CHECK(at({ 85, 15 }) == nullptr);
    // What a hidden widget holds is not there.
    over.visible = false;
    CHECK(at({ 35, 35 }) == &under);
    frame.visible = false;
    CHECK(at({ 15, 15 }) == nullptr);
}
