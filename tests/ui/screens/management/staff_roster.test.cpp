// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/management/staff_roster.hpp"

#include "core/maybe.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/info/person.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::widgets;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::management;
using namespace rct3::ui::screens::info;

namespace
{
    struct Fixture
    {
        Desktop desktop;
        StringTable strings;
        save::model::PeopleModel people;
        StaffRoster* window = nullptr;

        Fixture()
        {
            for (const save::model::StaffKind kind : { save::model::StaffKind::Handyman, save::model::StaffKind::Mechanic, save::model::StaffKind::ParkInspector })
            {
                save::model::Staff s;
                s.kind = kind;
                people.staff.push_back(s);
            }
            const auto roster_style = game_skins::staff_roster_style(&builtin_palette());
            window = &desktop.root().add<StaffRoster>("Staff_Title", &roster_style, *build_staff_roster(&rct3::ui::builtin_layout(), &builtin_palette(), &strings), &strings, 520, 420);
            show();
        }

        void show(bool animal_houses = false)
        {
            const InfoUnits info_units;
            const ManagementFacts management_facts { .people = &people, .animal_houses = animal_houses };
            window->show(&management_facts, &strings, &info_units);
            desktop.layout({ 0, 0, 1024, 768 });
            desktop.update({ });
        }

        Button& button(std::string_view path)
        {
            auto b = window->content().find_as<Button>(path);
            REQUIRE(b);
            return *rct3::core::as_pointer(b);
        }
    };
} // namespace

TEST_CASE("a row unfolds and folds up on its box, and stays unfolded when the list is written again")
{
    Fixture f;
    CHECK(f.window->rows() == std::vector<StaffRoster::ShownRow> { { 0, false }, { 1, false }, { 2, false } });
    f.button("table/view/content/row1/Expand").click();
    f.desktop.update({ });
    CHECK(f.window->rows()[1].unfolded);
    // The mechanic's tasks show unfolded.
    CHECK(f.window->content().find("table/view/content/row1/Staff_TaskButtonRepair"));
    f.people.staff[0].happiness = 0.1f;
    f.show();
    CHECK(f.window->rows()[1].unfolded);
    f.button("table/view/content/row1/Expand").click();
    f.desktop.update({ });
    CHECK_FALSE(f.window->rows()[1].unfolded);
}

TEST_CASE("the window's plus and minus unfold and fold every row")
{
    Fixture f;
    f.button("ExpandAll").click();
    f.desktop.update({ });
    for (const auto& [index, open] : f.window->rows())
        CHECK(open);
    f.button("ContractAll").click();
    f.desktop.update({ });
    for (const auto& [index, open] : f.window->rows())
        CHECK_FALSE(open);
}

TEST_CASE("a job's switch hides its workers and the drop-down sorts the rows")
{
    Fixture f;
    f.button("Staff_ViewMaintenance").click();
    f.desktop.update({ });
    f.show();
    CHECK(f.window->rows().size() == 2);
    CHECK_FALSE(f.window->content().find("table/view/content/row0"));
    auto sort = f.window->content().find_as<Dropdown>("SortBy");
    REQUIRE(sort);
    CHECK(sort->items.size() == kRosterSorts);
}

TEST_CASE("hiring a keeper with no animal house says an enclosure is needed instead")
{
    Fixture f;
    f.button("Staff_HireAnimalKeeperIcon").click();
    f.desktop.update({ });
    CHECK_FALSE(f.window->take_asks().hire);
    CHECK(f.desktop.root().find("StaffQuestion"));
    f.show(true);
    f.button("Staff_HireAnimalKeeperIcon").click();
    f.desktop.update({ });
    CHECK(f.window->take_asks().hire == save::model::StaffKind::AnimalKeeper);
    f.button("Staff_HireMechanicIcon").click();
    f.desktop.update({ });
    CHECK(f.window->take_asks().hire == save::model::StaffKind::Mechanic);
}

TEST_CASE("an unfolded row's switches and arrows ask for the worker's tasks and wage")
{
    Fixture f;
    f.people.staff[0].wage_level = 1;
    f.show();
    f.button("table/view/content/row0/Expand").click();
    f.desktop.update({ });
    f.button("table/view/content/row0/Staff_TaskButtonBins").click();
    f.desktop.update({ });
    auto asks = f.window->take_asks();
    REQUIRE(asks.change);
    CHECK(asks.change->staff == 0);
    CHECK(asks.change->what.id == person_control(PersonControl::Task, 2));
    f.button("table/view/content/row0/WageUp").click();
    f.desktop.update({ });
    asks = f.window->take_asks();
    REQUIRE(asks.change);
    CHECK(asks.change->what.id == person_control(PersonControl::Wage));
    CHECK(asks.change->what.value == 2);
}

TEST_CASE("the inspector's row unfolds into the kinds of things they look at, with no wage")
{
    Fixture f;
    f.button("table/view/content/row2/Expand").click();
    f.desktop.update({ });
    CHECK(f.window->content().find("table/view/content/row2/Staff_TaskButtonEvalCoasters"));
    CHECK_FALSE(f.window->content().find("table/view/content/row2/WageUp"));
    CHECK_FALSE(f.window->content().find("table/view/content/row2/Patrol"));
    CHECK_FALSE(f.window->content().find("table/view/content/row2/Mood"));
}

TEST_CASE("a handyman's row has the mend switch, lit while they mend")
{
    Fixture f;
    f.people.staff[0].task_flags = 0;
    f.show();
    f.button("table/view/content/row0/Expand").click();
    f.desktop.update({ });
    Button& mend = f.button("table/view/content/row0/Staff_TaskButtonRepair");
    CHECK(mend.on); // The bit set means they leave broken things be
    f.people.staff[0].task_flags = 1 << 3;
    f.show();
    CHECK_FALSE(f.button("table/view/content/row0/Staff_TaskButtonRepair").on);
    f.button("table/view/content/row0/Staff_TaskButtonRepair").click();
    f.desktop.update({ });
    const auto asks = f.window->take_asks();
    REQUIRE(asks.change);
    CHECK(asks.change->what.id == person_control(PersonControl::Task, 3));
}

TEST_CASE("a row's patrol button is held down while their area is painted")
{
    Fixture f;
    CHECK_FALSE(f.button("table/view/content/row0/Patrol").kept_down);
    const std::array<StaffLook, 1> looks { StaffLook { .painting_patrol = true } };
    const InfoUnits info_units;
    const ManagementFacts management_facts { .people = &f.people, .staff_looks = looks };
    f.window->show(&management_facts, &f.strings, &info_units);
    f.desktop.update({ });
    CHECK(f.button("table/view/content/row0/Patrol").kept_down);
}

TEST_CASE("the layout file's staff window puts the sort, the list and the bottom lines where the window has them on a 1280 by 720 screen")
{
    Fixture f;
    f.desktop.layout({ 0, 0, 1280, 720 });
    CHECK(f.window->rect() == Rect { 380, 150, 900, 570 });
    struct Want
    {
        std::string_view name;
        Rect rect;
    };
    for (const Want& want : { Want { "Sort", { 447, 199, 505, 217 } }, Want { "SortBy", { 505, 199, 887, 217 } }, Want { "ListBack", { 388, 221, 887, 511 } }, Want { "table", { 388, 221, 887, 511 } }, Want { "Staff_HireLabel", { 388, 513, 428, 533 } }, Want { "Staff_HireMaintenanceIcon", { 428, 513, 451, 533 } }, Want { "Staff_HireAnimalKeeperIcon", { 528, 513, 551, 533 } }, Want { "Staff_Filter", { 388, 537, 428, 557 } }, Want { "Staff_ViewMaintenance", { 428, 537, 452, 557 } },
                              Want { "Staff_ViewAnimalKeeper", { 572, 537, 596, 557 } }, Want { "Staff_Panel_All", { 844, 537, 874, 557 } }, Want { "ExpandAll", { 878, 538, 887, 547 } }, Want { "ContractAll", { 878, 548, 887, 557 } } })
    {
        CAPTURE(want.name);
        const auto found = f.window->content().find(want.name);
        REQUIRE(found);
        CHECK(found->rect() == want.rect);
    }
    // The vendors' switch is off at first, the others on.
    CHECK_FALSE(f.button("Staff_ViewVendor").on);
    CHECK(f.button("Staff_ViewMechanic").on);
}

TEST_CASE("a staff window part without a hire button is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "management.staff": { "kind": "group", "children": [ { "kind": "label", "name": "Sort" }, { "kind": "label", "name": "Staff_HireLabel" }, { "kind": "label", "name": "Staff_Filter" }, { "kind": "label", "name": "Staff_Panel_All" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_staff_roster(&*without, &builtin_palette(), nullptr);
    REQUIRE(!held);
    CHECK(held.error() == "management.staff needs a button named Staff_HireMaintenanceIcon");
}
