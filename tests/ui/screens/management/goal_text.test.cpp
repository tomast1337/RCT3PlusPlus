// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/management/goal_text.hpp"

#include "core/types.hpp"
#include "ui/money_text.hpp"

#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::management;
using save::model::Condition;
using save::model::ConditionKind;

namespace
{
    const info::InfoUnits kUnits;
    const GoalNames kNoNames;

    StringTable test_strings()
    {
        StringTable s;
        s.add("ObjectiveCondition_ParkGuests", u"Guests");
        s.add("ObjectiveCondition_RideIncome", u"Ride money");
        s.add("ObjectiveCondition_RepayLoan", u"Pay off");
        s.add("ObjectiveCondition_RollerCoasters", u"Coasters");
        s.add("ObjectiveCondition_VIP", u"Guest of honour");
        s.add("ObjectiveCondition_NumSceneryItemsOfClassification", u"Plants");
        s.add("ObjectiveCondition_ItemsBought", u"Sold");
        s.add("ObjectiveCondition_AtAnyTime", u"Whenever.");
        s.add("ObjectiveCondition_For2Months", u"Two months running.");
        s.add("ObjectiveCondition_ForManyMonths0", u"Held");
        s.add("ObjectiveCondition_ForManyMonths1", u"months on end.");
        s.add("ObjectiveCondition_TestedFrom0", u"Looked at on ");
        s.add("ObjectiveCondition_TestedFrom1", u"!");
        s.add("ShortMonth2", u"Mon3");
        s.add("Month2", u"Third month");
        s.add("Year", u"Yr");
        s.add("CoasterCondition_AssessedExcitementGT", u"Thrill at least");
        s.add("CoasterCondition_RideTestLengthLT", u"Length at most");
        s.add("CoasterCondition_1Coasters", u"A coaster.");
        s.add("CoasterCondition_ManyCoasters0", u"");
        s.add("CoasterCondition_ManyCoasters1", u"coasters.");
        s.add("CoasterCondition_AllFlumes", u"Every slide.");
        s.add("CoasterCondition_ParkMustHaveAtLeast2Flumes", u"Two slides or more.");
        s.add("VIPCondition_Arrives", u"Comes:");
        s.add("VIPCondition_WantsToVisitXRollercoasters", u"Rides %d coasters,");
        s.add("VIPCondition_WithExcitementRatingOf", u"thrilling to");
        s.add("VIPCondition_WantsToVisitThemedArea", u"Sees a theme:");
        s.add("VIP_LitterTolerance", u"Litter");
        s.add("VIP_AutographTolerance", u"Fans:");
        s.add("VIPCondition_WantsToVisit1ViewingGallery", u"One gallery,");
        s.add("VIP_DungTolerance", u"Dung");
        s.add("VIP_SeeAnimals", u"Beasts");
        s.add("VIP_SeeAnimalsCurrent", u"(here: %LEVELCURRENT%)");
        s.add("Name_Beast", u"Made-up beast");
        s.add("NamePlural_Beast", u"Made-up beasts");
        s.add("RideRating0", u"Low");
        s.add("RideRating1", u"Medium");
        s.add("RideRating2", u"High");
        s.add("VIP_BreakdownTolerance", u"Breakdowns");
        s.add("RideRating3", u"Very high");
        s.add("PopStarName", u"A Singer");
        s.add("ObjectFilter_TT_Scenery_Flower", u"Blooms");
        return s;
    }
} // namespace

TEST_CASE("a goal reads as what is asked with its target, then when it is checked")
{
    const StringTable s = test_strings();
    Condition c { .kind = ConditionKind::ParkGuests, .value = 750 };
    GoalText t = goal_text(&c, &s, &kUnits, &kNoNames);
    CHECK(t.asked == u"Guests: 750");
    REQUIRE(t.details.size() == 1);
    CHECK(t.details[0] == u"Whenever.");

    SUBCASE("held for some months")
    {
        c.months_to_hold = 2;
        CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details[0] == u"Two months running.");
        c.months_to_hold = 7;
        CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details[0] == u"Held 7 months on end.");
    }
    SUBCASE("from a date")
    {
        c.months_to_hold = 2;
        c.consistency_flags = std::to_underlying(save::model::ConditionFlag::HasDeadline);
        c.next_check_time = save::model::GameClock::kUnitsPerYear + 2 * save::model::GameClock::kUnitsPerMonth;
        CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details[0] == u"Two months running. Looked at on 1 Mon3, Yr 2!");
        c.months_to_hold = 0;
        CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details[0] == u"1 Mon3, Yr 2");
    }
    SUBCASE("money, and a loan to repay without a target")
    {
        const Condition income { .kind = ConditionKind::RideIncome, .value = 12345 };
        CHECK(goal_text(&income, &s, &kUnits, &kNoNames).asked == u"Ride money: " + money_text(&kUnits.currency, units::Money { 12345 }));
        const Condition loan { .kind = ConditionKind::RepayLoan };
        CHECK(goal_text(&loan, &s, &kUnits, &kNoNames).asked == u"Pay off");
    }
    SUBCASE("a challenge's goal has no line on when")
    {
        c.challenge = 3;
        CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details.empty());
    }
}

TEST_CASE("a coaster goal names its figure and how many rides of which kind must reach it")
{
    const StringTable s = test_strings();
    using save::model::CoasterTarget;
    Condition c { .kind = ConditionKind::Coaster, .coaster = CoasterTarget { .value = 6.5f, .flags = 0, .rides = 1 } };
    GoalText t = goal_text(&c, &s, &kUnits, &kNoNames);
    CHECK(t.asked == u"Thrill at least: 6.5");
    c.coaster->value = 3;
    CHECK(goal_text(&c, &s, &kUnits, &kNoNames).asked == u"Thrill at least: 3");
    c.coaster->value = 3.9999983f; // A whole rating stored a hair under
    CHECK(goal_text(&c, &s, &kUnits, &kNoNames).asked == u"Thrill at least: 4");
    c.coaster->value = 6.4567f;
    CHECK(goal_text(&c, &s, &kUnits, &kNoNames).asked == u"Thrill at least: 6.46");
    CHECK(t.details == std::vector<std::u16string> { u"A coaster." });

    c.coaster->rides = 4;
    CHECK(goal_text(&c, &s, &kUnits, &kNoNames).details == std::vector<std::u16string> { u"4 coasters." });

    c.coaster = CoasterTarget { .value = 300, .flags = 3 | CoasterTarget::kAtMost | CoasterTarget::kEveryRide | CoasterTarget::kPoolSlides, .rides = 2 };
    t = goal_text(&c, &s, &kUnits, &kNoNames);
    CHECK(t.asked == u"Length at most: 300 m");
    CHECK(t.details == std::vector<std::u16string> { u"Every slide.", u"Two slides or more." });
}

TEST_CASE("a VIP goal names who comes, when, what they want and what they put up with")
{
    const StringTable s = test_strings();
    using save::model::VipTarget;
    Condition c { .kind = ConditionKind::Vip, .vip = VipTarget { .wishes = VipTarget::kCoasters | VipTarget::kThemedArea | VipTarget::kLitter | VipTarget::kAutographs, .who = 2, .next_visit = save::model::GameClock::kUnitsPerYear + 2 * save::model::GameClock::kUnitsPerMonth, .coasters_needed = 4, .min_excitement = 5.5f, .theme = 7, .litter_tolerance = 2, .autograph_tolerance = 900 } };
    const GoalNames names { .theme = [](i32 theme) { return theme == 7 ? std::u16string(u"Spooky") : std::u16string { }; } };
    GoalText t = goal_text(&c, &s, &kUnits, &names);
    CHECK(t.asked == u"Guest of honour (A Singer)");
    CHECK(t.details == std::vector<std::u16string> { u"Comes: 1 Third month", u"Sees a theme: Spooky", u"Rides 4 coasters,", u"thrilling to 5.50", u"Litter: Low", u"Fans: Very high" });

    c.vip->met = true;
    CHECK(goal_text(&c, &s, &kUnits, &names).details.front() == u"Sees a theme: Spooky");

    SUBCASE("tolerances read as the game words the campaign's VIPs")
    {
        c.vip = VipTarget { .wishes = VipTarget::kLitter | VipTarget::kBreakdowns, .litter_tolerance = 11.4f, .breakdown_tolerance = 5.5f, .met = true };
        CHECK(goal_text(&c, &s, &kUnits, &names).details == std::vector<std::u16string> { u"Litter: Low", u"Breakdowns: Medium" });
        c.vip->litter_tolerance = 31.8f;
        c.vip->breakdown_tolerance = 7.7f;
        CHECK(goal_text(&c, &s, &kUnits, &names).details == std::vector<std::u16string> { u"Litter: High", u"Breakdowns: High" });
    }

    SUBCASE("a zoo's VIP: dung, how many of a species, and galleries with no excitement line")
    {
        c.vip = VipTarget { .wishes = VipTarget::kDung | VipTarget::kAnimals | VipTarget::kGalleries, .who = 2, .met = true, .galleries_needed = 1, .min_gallery_excitement = 2, .dung_tolerance = 15, .species = "beast", .animals_needed = 5 };
        const GoalNames zoo { .species = [](std::string_view species) { return species == "beast" ? std::string_view("Name_Beast") : std::string_view { }; } };
        CHECK(goal_text(&c, &s, &kUnits, &zoo).details == std::vector<std::u16string> { u"Dung: Medium", u"Beasts: 5 Made-up beasts", u"One gallery," });
        // With the park's animals known, how many of the species it has.
        const GoalNames counted { .species = zoo.species, .animals_in_park = [](std::string_view species) { return species == "beast" ? i64 { 3 } : i64 { 0 }; } };
        CHECK(goal_text(&c, &s, &kUnits, &counted).details.at(1) == u"Beasts: 5 Made-up beasts (here: 3)");
        // One reads in the singular; no count known names the species alone.
        c.vip->animals_needed = 1;
        CHECK(goal_text(&c, &s, &kUnits, &zoo).details.at(1) == u"Beasts: 1 Made-up beast");
        c.vip->animals_needed = 0;
        CHECK(goal_text(&c, &s, &kUnits, &zoo).details.at(1) == u"Beasts: Made-up beast");
    }
}

TEST_CASE("a goal on things of one kind names the kind")
{
    const StringTable s = test_strings();
    const Condition flowers { .kind = ConditionKind::SceneryItems, .value = 40, .classification = 2 };
    CHECK(goal_text(&flowers, &s, &kUnits, &kNoNames).asked == u"Plants (Blooms): 40");
    const Condition unknown { .kind = ConditionKind::SceneryItems, .value = 40, .classification = 9 };
    CHECK(goal_text(&unknown, &s, &kUnits, &kNoNames).asked == u"Plants: 40");
}
