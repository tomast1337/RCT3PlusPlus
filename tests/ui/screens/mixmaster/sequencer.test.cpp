// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/mixmaster/sequencer.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"

#include <doctest/doctest.h>
#include <vector>

using namespace rct3::ui;
using namespace rct3::ui::screens::mixmaster;

namespace
{
    PointerState at(f32 x, f32 y, bool down)
    {
        return { { x, y }, down, true };
    }
} // namespace

TEST_CASE("timeline seconds and places on screen convert both ways, scrolled and zoomed")
{
    const Rect lanes { 100, 20, 500, 200 };
    const timeline::View view { .seconds_per_unit = 0.5f, .first = 10 };
    CHECK(timeline::x_at(lanes, view, 10) == doctest::Approx(100));
    CHECK(timeline::x_at(lanes, view, 20) == doctest::Approx(120));
    CHECK(timeline::seconds_at(lanes, view, 120) == doctest::Approx(20));
    CHECK(timeline::lane_at(lanes, 18, 8, 20) == 0);
    CHECK(timeline::lane_at(lanes, 18, 8, 57) == 2);
    CHECK_FALSE(timeline::lane_at(lanes, 18, 8, 19).has_value());
    CHECK_FALSE(timeline::lane_at(lanes, 18, 8, 20 + 18 * 8).has_value());
    // Zooming keeps within its limits and the same first second.
    CHECK(timeline::zoomed(view, 1000).seconds_per_unit == timeline::kMostSecondsPerUnit);
    CHECK(timeline::zoomed(view, 0.0001f).seconds_per_unit == timeline::kLeastSecondsPerUnit);
    CHECK(timeline::zoomed(view, 0.5f).first == 10);
}

TEST_CASE("the timeline shows a free lane below the lowest used")
{
    const std::vector<TimelineShot> shots { { .lane = 2 }, { .lane = 11 } };
    CHECK(timeline::lanes_for(shots, 8) == 13);
    CHECK(timeline::lanes_for({ }, 8) == 8);
}

TEST_CASE("clicking an empty lane asks for an effect there; dragging a bar moves it; the ruler moves the marker")
{
    SequencerStyle style;
    style.ruler = 20;
    style.lane_height = 20;
    Desktop desktop;
    Timeline& t = desktop.root().add<Timeline>("timeline", &style);
    t.view = { .seconds_per_unit = 0.1f, .first = 0 };
    t.shots = { { .seconds = 1, .length = 2, .lane = 1 } };
    desktop.layout({ 0, 0, 400, 200 });

    SUBCASE("an empty lane")
    {
        desktop.update(at(50, 65, true));
        desktop.update(at(50, 65, false));
        const auto add = t.take_add();
        REQUIRE(add);
        CHECK(add->seconds == doctest::Approx(5));
        CHECK(add->lane == 2);
        CHECK_FALSE(t.picked);
    }
    SUBCASE("a bar dragged later and a lane down")
    {
        // The bar runs from 10 to 30 across, on the second lane (40 to 60 down).
        desktop.update(at(15, 50, true));
        CHECK(t.picked == 0u);
        CHECK_FALSE(t.take_add());
        desktop.update(at(35, 70, true));
        desktop.update(at(35, 70, false));
        const auto move = t.take_move();
        REQUIRE(move);
        CHECK(move->shot == 0);
        CHECK(move->seconds == doctest::Approx(3));
        CHECK(move->lane == 2);
    }
    SUBCASE("a bar pressed and let go where it was stays")
    {
        desktop.update(at(15, 50, true));
        desktop.update(at(15, 50, false));
        CHECK_FALSE(t.take_move());
        CHECK(t.picked == 0u);
    }
    SUBCASE("the ruler")
    {
        desktop.update(at(120, 5, true));
        desktop.update(at(120, 5, false));
        const auto seek = t.take_seek();
        REQUIRE(seek);
        CHECK(*seek == doctest::Approx(12));
        CHECK_FALSE(t.take_add());
    }
}
