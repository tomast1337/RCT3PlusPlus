// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/display.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::particles;

TEST_CASE("a shot added to a display goes in time order, after those at the same moment")
{
    Display d { .shots = { { .effect = "a", .seconds = 1 }, { .effect = "b", .seconds = 3 } } };
    CHECK(add_shot(&d, { .effect = "c", .seconds = 2 }) == 1);
    CHECK(add_shot(&d, { .effect = "d", .seconds = 3 }) == 3);
    CHECK(add_shot(&d, { .effect = "e", .seconds = 0 }) == 0);
    REQUIRE(d.shots.size() == 5);
    CHECK(d.shots[0].effect == "e");
    CHECK(d.shots[1].effect == "a");
    CHECK(d.shots[2].effect == "c");
    CHECK(d.shots[3].effect == "b");
    CHECK(d.shots[4].effect == "d");
}

TEST_CASE("a shot moved along the timeline keeps the display in time order and stays on it")
{
    Display d { .shots = { { .effect = "a", .seconds = 1 }, { .effect = "b", .seconds = 2 }, { .effect = "c", .seconds = 3 } } };
    CHECK(move_shot(&d, 0, 2.5f, 4) == 1);
    CHECK(d.shots[1].effect == "a");
    CHECK(d.shots[1].seconds == doctest::Approx(2.5f));
    CHECK(d.shots[1].lane == 4);
    // Not before the start, nor above the first lane.
    CHECK(move_shot(&d, 2, -5, -1) == 0);
    CHECK(d.shots[0].effect == "c");
    CHECK(d.shots[0].seconds == 0);
    CHECK(d.shots[0].lane == 0);
    // Played, the display fires them in their new order.
    DisplayRun run;
    CHECK(advance_display(&run, &d, 2.6f).size() == 3);
}

TEST_CASE("a shot is tied to a placed launcher once, however many shots fire from it")
{
    Display d { .launchers = { { .item = "Mortar", .placed = 7 } } };
    CHECK(launcher_for(&d, 7, "Mortar") == 0);
    CHECK(launcher_for(&d, 9, "Cannon") == 1);
    CHECK(launcher_for(&d, 9, "Cannon") == 1);
    REQUIRE(d.launchers.size() == 2);
    CHECK(d.launchers[1].item == "Cannon");
    CHECK(d.launchers[1].placed == 9u);
}
