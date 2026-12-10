// SPDX-License-Identifier: GPL-3.0-or-later
#include "career/career.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3::career;

namespace
{
    std::vector<std::string> ids(usize n, std::string_view prefix = "S")
    {
        std::vector<std::string> out;
        for (usize i = 0; i < n; ++i)
            out.push_back(std::string(prefix) + std::to_string(i));
        return out;
    }

    usize open_count(const Career* c)
    {
        usize n = 0;
        for (const auto& s : c->scenarios)
            n += is_open(s.status) ? 1 : 0;
        return n;
    }
} // namespace

TEST_CASE("a new career opens six scenarios of the original game, three of an expansion")
{
    const auto eighteen_parks = new_career("A", 0, ids(18));
    CHECK(open_count(&eighteen_parks) == 6);
    const auto nine_parks = new_career("B", 1, ids(9));
    CHECK(open_count(&nine_parks) == 3);
    const auto four_parks = new_career("C", 2, ids(4));
    CHECK(open_count(&four_parks) == 2); // Never the last two
    CHECK(new_career("D", 0, ids(3)).scenarios[2].id == "S2");
}

TEST_CASE("each completed scenario opens one more, short of the last two")
{
    Career c = new_career("A", 1, ids(9));
    complete(&c, 0, ScenarioStatus::Apprentice, 1);
    CHECK(open_count(&c) == 4);
    complete(&c, 1, ScenarioStatus::Tycoon, 1);
    for (usize i = 2; i < 6; ++i)
        complete(&c, i, ScenarioStatus::Apprentice, 1);
    CHECK(open_count(&c) == 7);
    complete(&c, 6, ScenarioStatus::Apprentice, 1);
    CHECK(open_count(&c) == 7); // The second to last waits for entrepreneur on all seven

    for (usize i = 0; i < 7; ++i)
        complete(&c, i, ScenarioStatus::Entrepreneur, 1);
    CHECK(open_count(&c) == 8);
    CHECK(c.scenarios[8].status == ScenarioStatus::Locked);
    for (usize i = 0; i < 8; ++i)
        complete(&c, i, ScenarioStatus::Tycoon, 1);
    CHECK(open_count(&c) == 9);
}

TEST_CASE("completing never lowers a level, and dates each level first reached")
{
    Career c = new_career("A", 0, ids(18));
    complete(&c, 2, ScenarioStatus::Entrepreneur, 100);
    CHECK(c.scenarios[2].reached == std::array<i64, 3> { 100, 100, 0 });
    complete(&c, 2, ScenarioStatus::Tycoon, 200);
    complete(&c, 2, ScenarioStatus::Apprentice, 300);
    CHECK(c.scenarios[2].status == ScenarioStatus::Tycoon);
    CHECK(c.scenarios[2].reached == std::array<i64, 3> { 100, 100, 200 });
    complete(&c, 40, ScenarioStatus::Tycoon, 1); // Out of the list: nothing
}

TEST_CASE("the score counts levels, out of three a scenario")
{
    Career c = new_career("A", 1, ids(4));
    c.scenarios[0].status = ScenarioStatus::Apprentice;
    c.scenarios[1].status = ScenarioStatus::Entrepreneur;
    c.scenarios[2].status = ScenarioStatus::Tycoon;
    const CareerScore s = score(&c);
    CHECK(s.completed == 3);
    CHECK(s.entrepreneur == 2);
    CHECK(s.tycoon == 1);
    const Career career;
    CHECK(s.percent == doctest::Approx(50)); // 6 of 12
    CHECK(score(&career).percent == doctest::Approx(0));
}

TEST_CASE("fitting to a changed list keeps progress by id, and keeps what is no longer listed")
{
    Career c = new_career("A", 1, std::vector<std::string> { "Hill", "Lake", "Mine" });
    c.scenarios[1].status = ScenarioStatus::Tycoon;
    c.current = 2;
    fit(&c, std::vector<std::string> { "Mine", "New", "Lake" });
    REQUIRE(c.scenarios.size() == 3);
    CHECK(c.scenarios[2].id == "Lake");
    CHECK(c.scenarios[2].status == ScenarioStatus::Tycoon);
    CHECK(c.current == 0); // Still on Mine
    REQUIRE(c.unlisted.size() == 1);
    CHECK(c.unlisted[0].id == "Hill");

    fit(&c, std::vector<std::string> { "Hill", "Lake" }); // Back again
    CHECK(c.unlisted.size() == 2);
    CHECK(c.scenarios[0].id == "Hill");
    CHECK(c.current == 0);
}

TEST_CASE("a locked scenario says what it waits for")
{
    Career c = new_career("A", 1, ids(9));
    CHECK(lock(&c, 0).kind == Lock::Kind::Open);
    CHECK(lock(&c, 3).kind == Lock::Kind::Levels);
    CHECK(lock(&c, 3).levels == 1);
    CHECK(lock(&c, 5).levels == 3);
    CHECK(lock(&c, 7).kind == Lock::Kind::Entrepreneur);
    CHECK(lock(&c, 8).kind == Lock::Kind::Tycoon);
    complete(&c, 0, ScenarioStatus::Apprentice, 1);
    CHECK(lock(&c, 5).levels == 2);
}

TEST_CASE("a design asking for a scenario opens once a career completes it at its level")
{
    Career c = new_career("A", 0, ids(9));
    const std::vector<Career> none;
    CHECK_FALSE(design_locked(std::nullopt, 2, none));
    CHECK(design_locked(2, 0, none));
    CHECK(design_locked(2, 2, std::span(&c, 1)));
    c.scenarios[2].status = ScenarioStatus::Entrepreneur;
    CHECK(design_locked(2, 2, std::span(&c, 1)));
    CHECK_FALSE(design_locked(2, 1, std::span(&c, 1)));
    c.scenarios[2].status = ScenarioStatus::Tycoon;
    CHECK_FALSE(design_locked(2, 2, std::span(&c, 1)));
    CHECK(design_locked(20, 0, std::span(&c, 1))); // A scenario the career does not have
}
