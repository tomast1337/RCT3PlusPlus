// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/components.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/tuning.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    struct Park
    {
        simulation::SimWorld sim { };
        simulation::park::ParkState state { };
        save::model::ParkModel model { };
        save::model::RideModel rides { };
        simulation::Research research { };
        std::optional<std::vector<simulation::ResearchItem>> research_items { };
        std::optional<i64> ledger_month { };
        simulation::DayClock day_clock { };
        rct3::park::CarriedKinds carried { };
        std::vector<save::model::StallIndex> unjoined_stalls { };
        std::vector<rct3::park::track::TrackRules> track_rules { };
        std::vector<std::optional<rct3::park::track::TrackCourse>> courses { };
        rct3::park::pools::PoolMap pools { };
        std::optional<save::model::RideIndex> building { };
        std::vector<save::model::RideIndex> readying { };
        std::vector<save::model::RideShow> shows { };
        save::model::PeopleModel people { };
        std::vector<entt::entity> staff_walkers { };
        std::vector<rct3::park::person::Outfit> wardrobe { };
        usize costumes_given = 0;
        bool simulating = true;
        std::vector<save::model::PlacedObject> objects { };
        Changed changed { };
        save::model::TerrainGrid grid { };
        save::model::EnclosureMap enclosures { };
        std::map<save::model::RideIndex, simulation::TrainKind> train_kinds { };
        std::map<save::model::RideIndex, std::vector<rct3::park::object::CarFit>> car_fits { };
        rct3::park::object::ObjectModels models { };
        std::unordered_set<u64> placed { };
        std::vector<save::model::BinState> bins { };
        std::vector<save::model::SignState> signs { };
        save::model::AdvertList adverts { };
        bool sandbox = false;
        std::vector<save::model::PathTile> paths { };
        save::model::WaterLayer water { };
        std::vector<save::model::Waterfall> waterfalls { };
        simulation::actions::GroundStroke stroke { };
        std::vector<rct3::park::path::PathStyle> path_styles { };
        std::vector<rct3::park::pools::PoolExtra> pool_extras { };
        std::vector<rct3::park::BuildItem> build_items { };
        std::vector<std::string> show_tricks { };
        std::map<std::string, rct3::park::track::PieceCatalogue, std::less<>> track_catalogues { };
        std::map<std::string, std::vector<std::string>, std::less<>> platform_names { };
        World world { .sim = sim,
                      .park = state,
                      .model = model,
                      .rides = rides,
                      .research = research,
                      .research_items = research_items,
                      .ledger_month = ledger_month,
                      .day_clock = day_clock,
                      .carried = carried,
                      .unjoined_stalls = unjoined_stalls,
                      .track_rules = track_rules,
                      .courses = courses,
                      .pools = pools,
                      .building = building,
                      .readying = readying,
                      .shows = shows,
                      .people = people,
                      .staff_walkers = staff_walkers,
                      .wardrobe = wardrobe,
                      .costumes_given = costumes_given,
                      .simulating = simulating,
                      .objects = objects,
                      .changed = changed,
                      .grid = grid,
                      .enclosures = enclosures,
                      .train_kinds = train_kinds,
                      .car_fits = car_fits,
                      .models = models,
                      .placed = placed,
                      .bins = bins,
                      .signs = signs,
                      .adverts = adverts,
                      .sandbox = sandbox,
                      .paths = paths,
                      .water = water,
                      .waterfalls = waterfalls,
                      .stroke = stroke,
                      .path_styles = path_styles,
                      .pool_extras = pool_extras,
                      .build_items = build_items,
                      .show_tricks = show_tricks,
                      .track_catalogues = track_catalogues,
                      .platform_names = platform_names };

        /// A short path, unless `pathless`, and a uniform of each part for handymen and two entertainer costumes,
        /// 0 and 2.
        explicit Park(bool pathless = false)
        {
            for (i32 c = 0; c < (pathless ? 0 : 3); ++c)
                sim.paths.add({ c, 0, 0 });
            for (u8 section = 0; section < 3; ++section)
            {
                wardrobe.push_back({ .id = 10u + section, .type = save::model::PersonType::Handyman, .section = section });
                for (const u8 costume : { 0, 2 })
                    wardrobe.push_back({ .id = 20u + 10u * costume + section, .type = save::model::PersonType::Entertainer, .section = section, .costume = costume });
            }
        }

        save::model::PeopleObjectId hire(save::model::StaffKind kind)
        {
            const Action action { HireStaff { .kind = kind } };
            REQUIRE(simulation::actions::apply(&world, &action));
            return people.staff.back().person.id;
        }
    };
} // namespace

TEST_CASE("a worker hired walks the paths in their job's uniform, saved under an id of their own")
{
    Park p;
    const save::model::PeopleObjectId first = p.hire(save::model::StaffKind::Handyman);
    const save::model::PeopleObjectId second = p.hire(save::model::StaffKind::Handyman);
    CHECK(first != 0);
    CHECK(second != first);
    REQUIRE(p.people.staff.size() == 2);
    REQUIRE(p.staff_walkers.size() == 2);
    const save::model::Staff& kept = p.people.staff[0];
    CHECK(kept.type_id == 1);
    CHECK(p.people.staff[1].type_id == 2);
    CHECK(kept.person.type == save::model::PersonType::Handyman);
    CHECK(kept.person.appearance.head.id == 10);
    CHECK(kept.person.appearance.legs.id == 12);
    CHECK(kept.person.appearance.palettes[0] < rct3::park::person::kColourCells);
    CHECK(std::holds_alternative<save::model::HandymanWork>(kept.work));
    CHECK(p.sim.registry.get<simulation::Staff>(p.staff_walkers[0]).role == simulation::StaffRole::Handyman);
    CHECK(p.changed.hired_staff == p.staff_walkers);
}

TEST_CASE("entertainers hired wear the costumes in turn")
{
    Park p;
    for (const u8 costume : { 0, 2, 0 })
    {
        p.hire(save::model::StaffKind::Entertainer);
        CHECK(p.people.staff.back().person.sub_type == costume);
        CHECK(p.people.staff.back().person.appearance.body.id == 21u + 10u * costume);
    }
}

TEST_CASE("nobody is hired where there is no path, no simulation or no such job to hire for")
{
    Park p;
    const Action action { HireStaff { .kind = save::model::StaffKind::Vendor } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Forbidden);
    const Action hire_keeper { HireStaff { .kind = save::model::StaffKind::AnimalKeeper } };
    CHECK(simulation::actions::apply(&p.world, &hire_keeper).error() == Refusal::NothingToDo);
    const Action hire_mechanic { HireStaff { .kind = save::model::StaffKind::Mechanic } };
    CHECK(simulation::actions::apply(&p.world, &hire_mechanic).error() == Refusal::NothingToDo); // No uniform
    p.simulating = false;
    const Action hire_handyman { HireStaff { .kind = save::model::StaffKind::Handyman } };
    CHECK(simulation::actions::apply(&p.world, &hire_handyman).error() == Refusal::Forbidden);
    Park pathless { true };
    CHECK(simulation::actions::apply(&pathless.world, &hire_handyman).error() == Refusal::NothingToDo);
    CHECK(p.people.staff.empty());
    CHECK(pathless.people.staff.empty());
}

TEST_CASE("a worker sacked leaves the park, and their place goes on the record")
{
    Park p;
    const save::model::PeopleObjectId first = p.hire(save::model::StaffKind::Handyman);
    const save::model::PeopleObjectId second = p.hire(save::model::StaffKind::Handyman);
    const entt::entity walker = p.staff_walkers[0];
    const Action action { FireStaff { .worker = first } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK_FALSE(p.sim.registry.valid(walker));
    REQUIRE(p.people.staff.size() == 1);
    CHECK(p.people.staff[0].person.id == second);
    CHECK(p.staff_walkers.size() == 1);
    CHECK(p.changed.sacked_staff == std::vector<usize> { 0 });
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
}

TEST_CASE("a worker's page changes them: name, switches, tasks and patrol")
{
    Park p;
    const save::model::PeopleObjectId id = p.hire(save::model::StaffKind::Handyman);
    const save::model::Staff& kept = p.people.staff[0];
    const Action action { ChangeStaff { .worker = id, .setting = StaffSetting::Name, .text = "Sam" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(kept.person.name == "Sam");
    const Action no_name { ChangeStaff { .worker = id, .setting = StaffSetting::Name } };
    CHECK(simulation::actions::apply(&p.world, &no_name).error() == Refusal::NothingToDo);
    CHECK(kept.person.name == "Sam");
    const Action highlight { ChangeStaff { .worker = id, .setting = StaffSetting::Highlight } };
    REQUIRE(simulation::actions::apply(&p.world, &highlight));
    CHECK(kept.person.highlight);
    const Action to_console { ChangeStaff { .worker = id, .setting = StaffSetting::ToConsole } };
    REQUIRE(simulation::actions::apply(&p.world, &to_console));
    CHECK(kept.person.thoughts_to_console);
    const i32 tasks = kept.task_flags;
    const Action set_task { ChangeStaff { .worker = id, .setting = StaffSetting::Task, .value = 1 } };
    REQUIRE(simulation::actions::apply(&p.world, &set_task));
    CHECK(kept.task_flags == (tasks ^ 2));
    CHECK(p.sim.registry.get<simulation::Staff>(p.staff_walkers[0]).tasks == kept.task_flags);
    const Action set_zone { ChangeStaff { .worker = id, .setting = StaffSetting::PatrolZone, .value = 3 } };
    REQUIRE(simulation::actions::apply(&p.world, &set_zone));
    const Action highlight_missing { ChangeStaff { .worker = 12345, .setting = StaffSetting::Highlight } };
    CHECK(simulation::actions::apply(&p.world, &highlight_missing).error() == Refusal::Missing);
}

TEST_CASE("pay, training and warnings change the walker, and the saved worker shows it")
{
    Park p;
    const save::model::PeopleObjectId id = p.hire(save::model::StaffKind::Handyman);
    const save::model::Staff& kept = p.people.staff[0];
    const simulation::Staff& walker = p.sim.registry.get<simulation::Staff>(p.staff_walkers[0]);
    const Action action { ChangeStaff { .worker = id, .setting = StaffSetting::Wage, .value = 2 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(walker.wage_level == 2);
    CHECK(kept.wage_level == 2);
    const Action warn { ChangeStaff { .worker = id, .setting = StaffSetting::Warn } };
    for (i32 n = 0; n < simulation::staff::kMostWarnings; ++n)
        REQUIRE(simulation::actions::apply(&p.world, &warn));
    CHECK(kept.warnings == simulation::staff::kMostWarnings);
    CHECK(simulation::actions::apply(&p.world, &warn).error() == Refusal::NothingToDo);

    SUBCASE("training is paid for, and not given where the park cannot pay")
    {
        p.state.cash = units::Money { 0 };
        p.sim.registry.get<simulation::Staff>(p.staff_walkers[0]).training = 0;
        const Action train { ChangeStaff { .worker = id, .setting = StaffSetting::Train } };
        REQUIRE(simulation::actions::apply(&p.world, &train));
        CHECK(walker.training == 0);
        p.state.cash = units::Money { 1'000'000 };
        REQUIRE(simulation::actions::apply(&p.world, &train));
        CHECK(walker.training == 1);
        CHECK(kept.training == 1);
        CHECK(*p.state.cash < units::Money { 1'000'000 });
    }
    SUBCASE("a worker with no walker is changed as saved")
    {
        p.staff_walkers[0] = entt::null;
        const Action zero_wage { ChangeStaff { .worker = id, .setting = StaffSetting::Wage, .value = 0 } };
        REQUIRE(simulation::actions::apply(&p.world, &zero_wage));
        CHECK(kept.wage_level == 0);
        CHECK(walker.wage_level == 2);
        const Action clear_patrol { ChangeStaff { .worker = id, .setting = StaffSetting::ClearPatrol } };
        CHECK(simulation::actions::apply(&p.world, &clear_patrol).error() == Refusal::Missing);
    }
}

TEST_CASE("a worker's colours and costume change their clothes, and go on the record")
{
    Park p;
    const save::model::PeopleObjectId id = p.hire(save::model::StaffKind::Entertainer);
    const save::model::Person& kept = p.people.staff[0].person;
    const Action action { ChangeStaff { .worker = id, .setting = StaffSetting::Colour, .value = 7, .pot = 2 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(kept.appearance.palettes[2] == 7);
    const Action colour_missing { ChangeStaff { .worker = id, .setting = StaffSetting::Colour, .value = 7, .pot = kept.appearance.palettes.size() } };
    CHECK(simulation::actions::apply(&p.world, &colour_missing).error() == Refusal::Missing);
    const Action costume { ChangeStaff { .worker = id, .setting = StaffSetting::Costume, .value = 2 } };
    REQUIRE(simulation::actions::apply(&p.world, &costume));
    CHECK(kept.sub_type == 2);
    CHECK(kept.appearance.head.id == 40);
    CHECK(p.changed.dressed_staff == std::vector<save::model::PeopleObjectId> { id, id });
}

TEST_CASE("a stroke's step paints a worker's patrol area, and a copy gives it to their job")
{
    Park p;
    p.grid.width = 8;
    p.grid.height = 8;
    const save::model::PeopleObjectId first = p.hire(save::model::StaffKind::Handyman);
    (void)p.hire(save::model::StaffKind::Handyman);
    const auto& r = p.sim.registry;
    const Action action { PaintPatrol { .worker = first, .tile = { 2, 2 }, .across = 3 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    REQUIRE(r.all_of<simulation::staff::Patrol>(p.staff_walkers[0]));
    CHECK(r.get<simulation::staff::Patrol>(p.staff_walkers[0]).tiles.size() == 9);
    const Action unpaint { PaintPatrol { .worker = first, .tile = { 2, 2 }, .across = 1, .add = false } };
    REQUIRE(simulation::actions::apply(&p.world, &unpaint));
    CHECK(r.get<simulation::staff::Patrol>(p.staff_walkers[0]).tiles.size() == 8);
    CHECK_FALSE(r.all_of<simulation::staff::Patrol>(p.staff_walkers[1]));
    const Action copy_patrol { CopyPatrol { .worker = first } };
    REQUIRE(simulation::actions::apply(&p.world, &copy_patrol));
    CHECK(r.get<simulation::staff::Patrol>(p.staff_walkers[1]).tiles == r.get<simulation::staff::Patrol>(p.staff_walkers[0]).tiles);
    const Action paint_off_map { PaintPatrol { .worker = first, .tile = { 9, 2 } } };
    CHECK(simulation::actions::apply(&p.world, &paint_off_map).error() == Refusal::Missing);
    const Action copy_missing { CopyPatrol { .worker = 12345 } };
    CHECK(simulation::actions::apply(&p.world, &copy_missing).error() == Refusal::Missing);
}

TEST_CASE("the trained staff cheat trains every worker fully, those hired after too, and charges for it")
{
    Park p;
    p.state.cash = units::Money { 1'000'000 };
    p.hire(save::model::StaffKind::Handyman);
    p.hire(save::model::StaffKind::Handyman);
    p.staff_walkers[1] = entt::null; // Saved only, with no walker
    const Action cheat { UseNameCheat { .cheat = simulation::NameCheat::TrainedStaff } };
    REQUIRE(simulation::actions::apply(&p.world, &cheat));
    CHECK(p.sim.registry.get<simulation::Staff>(p.staff_walkers[0]).training == simulation::staff::kMostTraining);
    CHECK(p.people.staff[0].training == simulation::staff::kMostTraining);
    CHECK(p.people.staff[1].training == simulation::staff::kMostTraining);
    const units::Money paid = units::Money { 1'000'000 } - *p.state.cash;
    units::Money full { };
    for (const units::Money level : simulation::kTuning.staff.training_cost)
        full += level;
    CHECK(paid == units::Money { 2 * full.value });
    // A hire comes trained, and paid for, even past the park's money.
    p.state.cash = units::Money { 0 };
    p.hire(save::model::StaffKind::Handyman);
    CHECK(p.people.staff[2].training == simulation::staff::kMostTraining);
    CHECK(*p.state.cash < units::Money { 0 });
}
