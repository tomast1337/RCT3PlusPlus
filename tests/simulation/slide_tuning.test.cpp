// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/slide_tuning.hpp"

#include <doctest/doctest.h>
#include <string>

using namespace rct3;
using namespace rct3::simulation;

TEST_CASE("the pool slides' data file built in gives every number")
{
    SlideTuning built = slide_tuning();
    for (const auto& [group, name, value] : slide_tuning_fields(&built))
        CHECK_MESSAGE(*value > 0, std::string(group), " ", std::string(name));
}

TEST_CASE("a player's pool slides file changes only the numbers it sets, and names none the game lacks")
{
    const SlideTuning base = slide_tuning();
    const auto changed = parse_slide_tuning(R"({ "setting_off": { "leave": { "value": 2.5, "note": "faster" } }, "jets": { "pull": 20 } })", &base);
    REQUIRE(changed.has_value());
    CHECK(changed->leave.value == 2.5f);
    CHECK(changed->jet_pull.value == 20);
    CHECK(changed->wade.value == base.wade.value);
    CHECK_FALSE(parse_slide_tuning(R"({ "setting_off": { "launch": 3 } })", &base).has_value());
    CHECK_FALSE(parse_slide_tuning(R"({ "jets": { "pull": "hard" } })", &base).has_value());
}
