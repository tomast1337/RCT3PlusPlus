// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/park/graphs.hpp"

#include "core/types.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;
using namespace rct3::simulation::park;

TEST_CASE("a week's end puts its figures in the week's slot and starts the next")
{
    save::model::ParkModel park;
    park.has_park = true;
    park.has_finance = true;
    park.park.guests_in_park = { .samples = { 90, 80, 70 }, .capacity = 3 };
    park.park.guest_intake = { .samples = { 12, 40 }, .capacity = 3 };
    park.finance.share_price = { .samples = { 5000 }, .capacity = 3 };
    const WeekFigures week_figures { .guests = 100, .intake = 30, .income = units::Money { 700 }, .profit = units::Money { 500 } };
    close_week(&park, &week_figures);
    // A level starts the new week where it is. A park file's series keeps its oldest, growing to the weeks a graph
    // keeps.
    CHECK(park.park.guests_in_park.samples == std::vector<f32> { 100, 100, 80, 70 });
    CHECK(park.park.guests_in_park.capacity == kGraphWeeks);
    // A total over the week starts at nought.
    CHECK(park.park.guest_intake.samples == std::vector<f32> { 0, 30, 40 });
    // What the simulation does not work out carries on.
    CHECK(park.finance.share_price.samples == std::vector<f32> { 5000, 5000 });
    // Spent: what came in less what was made.
    CHECK(park.finance.expenditure.samples == std::vector<f32> { 0, 200 });
    // A series the park file did not keep keeps our number of weeks.
    CHECK(park.finance.expenditure.capacity == kGraphWeeks);
}

TEST_CASE("a park without its records starts its graphs as a week ends")
{
    save::model::ParkModel park;
    const WeekFigures week_figures { .guests = 100, .income = units::Money { 50 } };
    close_week(&park, &week_figures);
    CHECK(park.park.guests_in_park.samples == std::vector<f32> { 100, 100 });
    CHECK(park.park.guests_in_park.capacity == kGraphWeeks);
    CHECK(park.finance.income.samples == std::vector<f32> { 0, 50 });
    // Nothing to carry on from.
    CHECK(park.finance.share_price.empty());
}

TEST_CASE("the company is worth its cash less its loan and the park's value")
{
    save::model::ParkModel park;
    const WeekFigures week_figures { .cash_less_loan = units::Money { -2000 }, .park_value = units::Money { 9000 } };
    close_week(&park, &week_figures);
    CHECK(park.finance.park_value.samples == std::vector<f32> { 9000, 9000 });
    CHECK(park.finance.company_value.samples == std::vector<f32> { 7000, 7000 });
}
