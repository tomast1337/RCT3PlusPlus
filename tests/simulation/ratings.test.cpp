// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ratings.hpp"

#include <algorithm>
#include <doctest/doctest.h>

using namespace rct3::simulation;

namespace
{
    // An invented model: speed thrills, sideways force shakes and sickens; capped at 30 m/s.
    constexpr std::string_view kModel = R"({
        "features": { "max_speed": 30, "side_force": 10 },
        "intensity_penalty": { "bounds": [5, 6], "keep": 0.5 },
        "broken_down": { "nausea": 10 },
        "families": {
            "fast": { "types": ["Zoom:trr"], "excitement": { "one": 1, "max_speed": 0.2 }, "intensity": { "side_force": 2 }, "nausea": { "side_force": 1 } },
            "default": { "excitement": { "one": 2 } }
        }
    })";

    RatingModel model()
    {
        auto parsed = parse_rating_model(kModel);
        REQUIRE(parsed);
        return *parsed;
    }
} // namespace

TEST_CASE("a ride's ratings are its family's weights over its test run, each feature capped")
{
    const RatingModel m = model();
    rct3::save::model::TestResults t;
    t.max_speed = 20;
    t.max_lateral = 2 * 9.81f;
    const Ratings r = rate(&m, "zoom:TRR", &t);
    CHECK(r.excitement == doctest::Approx(5));
    CHECK(r.intensity == doctest::Approx(4));
    CHECK(r.nausea == doctest::Approx(2));
    t.max_speed = 50; // Past the cap
    CHECK(rate(&m, "Zoom:trr", &t).excitement == doctest::Approx(7));

    SUBCASE("a type in no family is rated by the default one")
    {
        CHECK(rate(&m, "Other:trr", &t).excitement == doctest::Approx(2));
    }
}

TEST_CASE("very intense rides lose excitement at each bound passed")
{
    const RatingModel m = model();
    rct3::save::model::TestResults t;
    t.max_speed = 20;
    t.max_lateral = 2.5f * 9.81f; // Intensity 5: one bound
    CHECK(rate(&m, "Zoom:trr", &t).excitement == doctest::Approx(2.5));
    t.max_lateral = 4 * 9.81f; // Intensity 8: both
    CHECK(rate(&m, "Zoom:trr", &t).excitement == doctest::Approx(1.25));
}

TEST_CASE("a flat ride's ratings are its item's amounts, with more for each circuit and second and its scenery")
{
    const RatingModel m = model();
    // An invented ride: a little intense, more so each circuit; scenery can add up to 0.6 excitement.
    const FlatRideRatings items { .fixed = { 1.5f, 0.5f, 0.75f }, .per_circuit = { 0.25f, 0.25f, 0.25f }, .per_second = { 0.01f, 0, 0 }, .scenery = { 0.6f, 0, 0 } };
    const Ratings one = rate_flat(&m, &items, 1, { 0 }, { 0 }, RideWorking::Working);
    CHECK(one.excitement == doctest::Approx(1.75));
    CHECK(one.intensity == doctest::Approx(0.75));
    CHECK(one.nausea == doctest::Approx(1));
    const Ratings four = rate_flat(&m, &items, 4, { 0 }, { 0 }, RideWorking::Working);
    CHECK(four.excitement == doctest::Approx(2.5));
    CHECK(four.intensity == doctest::Approx(1.5));
    CHECK(rate_flat(&m, &items, 1, { 50 }, { 0 }, RideWorking::Working).excitement == doctest::Approx(2.25));
    const Ratings themed = rate_flat(&m, &items, 1, { 0 }, { 0.5f }, RideWorking::Working);
    CHECK(themed.excitement == doctest::Approx(2.05));
    CHECK(themed.intensity == doctest::Approx(0.75));                                                        // Scenery adds excitement only
    CHECK(rate_flat(&m, &items, 1, { 0 }, { 3 }, RideWorking::Working).excitement == doctest::Approx(2.35)); // At most its limit

    SUBCASE("broken down, its nausea is ten times as high")
    {
        const Ratings broken = rate_flat(&m, &items, 1, { 0 }, { 0 }, RideWorking::BrokenDown);
        CHECK(broken.nausea == doctest::Approx(10));
        CHECK(broken.excitement == doctest::Approx(1.75));
    }
    SUBCASE("a very intense one loses excitement, as tracked rides do")
    {
        CHECK(rate_flat(&m, &items, 18, { 0 }, { 0 }, RideWorking::Working).excitement == doctest::Approx((1.5 + 18 * 0.25) * 0.5)); // Intensity 5
    }
}

TEST_CASE("a flat ride's saved excitement over its item's amounts is its share of scenery bonus")
{
    const FlatRideRatings items { .fixed = { 1.5f, 0, 0 }, .per_circuit = { 0.25f, 0, 0 }, .scenery = { 0.5f, 0, 0 } };
    CHECK(scenery_share(&items, 2, { 0 }, 2.25f).value == doctest::Approx(0.5));
    CHECK(scenery_share(&items, 2, { 0 }, 1).value == doctest::Approx(0)); // Under its amounts: none
    CHECK(scenery_share(&items, 2, { 0 }, 9).value == doctest::Approx(1));
    const FlatRideRatings bare { .fixed = { 1.5f, 0, 0 } };
    CHECK(scenery_share(&bare, 1, { 0 }, 3).value == doctest::Approx(0)); // No scenery bonus to have
}

TEST_CASE("a model with an unknown feature or no families is refused")
{
    CHECK_FALSE(parse_rating_model("[]"));
    CHECK_FALSE(parse_rating_model(R"({ "features": {} })"));
    CHECK_FALSE(parse_rating_model(R"({ "features": { "wings": 1 }, "families": {} })"));
    CHECK_FALSE(parse_rating_model(R"({ "features": {}, "families": { "a": { "nausea": { "wings": 1 } } } })"));
}

TEST_CASE("the built-in model has a default family")
{
    const RatingModel& m = builtin_rating_model();
    CHECK(std::ranges::any_of(m.families, [](const RatingModel::Family& f) { return f.name == "default"; }));
}
