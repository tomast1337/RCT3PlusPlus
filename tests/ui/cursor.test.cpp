// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/cursor.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>
#include <initializer_list>
#include <set>
#include <string_view>
#include <vector>

using namespace rct3::ui;

namespace
{
    StandardCursorSet with(std::initializer_list<StandardCursor> shapes)
    {
        StandardCursorSet set = required_cursors();
        for (const StandardCursor s : shapes)
            set.set(static_cast<usize>(s));
        return set;
    }

    StandardCursorSet everything()
    {
        StandardCursorSet set;
        set.set();
        return set;
    }

    // Records what it was asked to show, as a platform would.
    struct FakeBackend
    {
        StandardCursorSet shapes = everything();
        std::vector<StandardCursor> shown;

        [[nodiscard]] StandardCursorSet available() const
        {
            return shapes;
        }
        void show(StandardCursor shape)
        {
            shown.push_back(shape);
        }
    };
    static_assert(CursorBackend<FakeBackend>);
} // namespace

TEST_CASE("with every shape each kind takes its best one")
{
    const auto standard_cursor_set = everything();
    CHECK(resolve_cursor(CursorKind::Arrow, &standard_cursor_set) == StandardCursor::Arrow);
    const auto standard_cursor_set_2 = everything();
    CHECK(resolve_cursor(CursorKind::Hand, &standard_cursor_set_2) == StandardCursor::PointingHand);
    const auto standard_cursor_set_3 = everything();
    CHECK(resolve_cursor(CursorKind::Text, &standard_cursor_set_3) == StandardCursor::IBeam);
    const auto standard_cursor_set_4 = everything();
    CHECK(resolve_cursor(CursorKind::NotAllowed, &standard_cursor_set_4) == StandardCursor::NotAllowed);
    const auto standard_cursor_set_5 = everything();
    CHECK(resolve_cursor(CursorKind::Move, &standard_cursor_set_5) == StandardCursor::ResizeAll);
    const auto standard_cursor_set_6 = everything();
    CHECK(resolve_cursor(CursorKind::ResizeHorizontal, &standard_cursor_set_6) == StandardCursor::ResizeEW);
    const auto standard_cursor_set_7 = everything();
    CHECK(resolve_cursor(CursorKind::ResizeVertical, &standard_cursor_set_7) == StandardCursor::ResizeNS);
    const auto standard_cursor_set_8 = everything();
    CHECK(resolve_cursor(CursorKind::ResizeDiagonalDown, &standard_cursor_set_8) == StandardCursor::ResizeNWSE);
    const auto standard_cursor_set_9 = everything();
    CHECK(resolve_cursor(CursorKind::ResizeDiagonalUp, &standard_cursor_set_9) == StandardCursor::ResizeNESW);
    const auto standard_cursor_set_10 = everything();
    CHECK(resolve_cursor(CursorKind::Grabbing, &standard_cursor_set_10) == StandardCursor::ResizeAll);
    const auto standard_cursor_set_11 = everything();
    CHECK(resolve_cursor(CursorKind::Hidden, &standard_cursor_set_11) == StandardCursor::Hidden);
}

TEST_CASE("kinds without a shape of their own fall back to the closest one")
{
    const auto standard_cursor_set = everything();
    CHECK(resolve_cursor(CursorKind::Grab, &standard_cursor_set) == StandardCursor::PointingHand);
    const auto standard_cursor_set_2 = everything();
    CHECK(resolve_cursor(CursorKind::ZoomIn, &standard_cursor_set_2) == StandardCursor::Crosshair);
    const auto standard_cursor_set_3 = everything();
    CHECK(resolve_cursor(CursorKind::ZoomOut, &standard_cursor_set_3) == StandardCursor::Crosshair);
}

TEST_CASE("a backend with only the older shapes falls back further")
{
    // What a platform without the four-way, diagonal and not-allowed shapes has.
    const StandardCursorSet older = with({ StandardCursor::PointingHand, StandardCursor::IBeam, StandardCursor::Crosshair, StandardCursor::ResizeEW, StandardCursor::ResizeNS });
    CHECK(resolve_cursor(CursorKind::NotAllowed, &older) == StandardCursor::Arrow);
    CHECK(resolve_cursor(CursorKind::Move, &older) == StandardCursor::PointingHand);
    CHECK(resolve_cursor(CursorKind::Grabbing, &older) == StandardCursor::PointingHand);
    CHECK(resolve_cursor(CursorKind::ResizeDiagonalDown, &older) == StandardCursor::Arrow);
    CHECK(resolve_cursor(CursorKind::ResizeHorizontal, &older) == StandardCursor::ResizeEW);

    SUBCASE("a diagonal takes the four-way arrow when only that is there")
    {
        const auto standard_cursor_set = with({ StandardCursor::ResizeAll });
        CHECK(resolve_cursor(CursorKind::ResizeDiagonalUp, &standard_cursor_set) == StandardCursor::ResizeAll);
    }
}

TEST_CASE("every kind ends on a shape every backend has, and has a name")
{
    std::set<std::string_view> names;
    for (usize i = 0; i < kCursorKinds; ++i)
    {
        const auto kind = static_cast<CursorKind>(i);
        CHECK(required_cursors().test(static_cast<usize>(cursor_shapes(kind).back())));
        const auto standard_cursor_set = required_cursors();
        CHECK(resolve_cursor(kind, &standard_cursor_set) == cursor_shapes(kind).back());
        names.insert(cursor_name(kind));
    }
    CHECK(names.size() == kCursorKinds);
}

TEST_CASE("the switch tells the backend only when the shape changes")
{
    FakeBackend backend;
    CursorSwitch cursor;
    CHECK_FALSE(cursor.shown());
    CHECK(cursor.set(backend, CursorKind::Hand) == StandardCursor::PointingHand);
    CHECK_FALSE(cursor.set(backend, CursorKind::Hand));
    CHECK(cursor.set(backend, CursorKind::Text) == StandardCursor::IBeam);
    CHECK(backend.shown == std::vector { StandardCursor::PointingHand, StandardCursor::IBeam });

    SUBCASE("two kinds with the same shape are one shape")
    {
        // Grab falls back to the pointing hand, as Hand shows.
        CHECK(cursor.set(backend, CursorKind::Hand));
        CHECK_FALSE(cursor.set(backend, CursorKind::Grab));
        CHECK(backend.shown.size() == 3);
    }
}
