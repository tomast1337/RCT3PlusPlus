// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/components.hpp"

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
    };
} // namespace

TEST_CASE("closing the park shuts its gates, and opening it lets guests in again")
{
    Park p;
    const entt::entity gate = p.sim.registry.create();
    p.sim.registry.emplace<simulation::ParkGate>(gate);
    const Action action { OpenPark { .open = false } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.sim.registry.get<simulation::ParkGate>(gate).closed);
    CHECK((p.model.park.flags.raw & std::to_underlying(save::model::ParkFlag::Open)) == 0);
    const Action open_park { OpenPark { .open = true } };
    REQUIRE(simulation::actions::apply(&p.world, &open_park));
    CHECK_FALSE(p.sim.registry.get<simulation::ParkGate>(gate).closed);
    CHECK((p.model.park.flags.raw & std::to_underlying(save::model::ParkFlag::Open)) != 0);
}

TEST_CASE("a research area's priority is set, the areas before it weighing the most")
{
    Park p;
    const Action action { SetResearchPriority { .area = 2, .weight = 0.25f } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.research.priorities == std::vector { 1.0f, 1.0f, 0.25f });
    const Action research_missing { SetResearchPriority { .area = simulation::kResearchAreas, .weight = 0.5f } };
    CHECK(simulation::actions::apply(&p.world, &research_missing).error() == Refusal::Missing);
    CHECK(p.research.priorities.size() == 3);
}

TEST_CASE("research is not focused before the park knows what it can research")
{
    Park p;
    const Action action { FocusResearch { .item = 4 } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    CHECK_FALSE(p.research.focus);
}

TEST_CASE("the entrance fee is set between nought and its most, but not where the scenario fixes it or the park keeps no money")
{
    Park p;
    const Action no_money { SetEntranceFee { .fee = units::Money { 500 } } };
    CHECK(simulation::actions::apply(&p.world, &no_money).error() == Refusal::Forbidden);
    p.model.has_finance = true;
    REQUIRE(simulation::actions::apply(&p.world, &no_money));
    CHECK(p.model.finance.entrance_fee == 500);
    CHECK(simulation::actions::apply(&p.world, &no_money).error() == Refusal::NothingToDo);
    const Action too_dear { SetEntranceFee { .fee = units::Money { 1'000'000 } } };
    REQUIRE(simulation::actions::apply(&p.world, &too_dear));
    CHECK(p.model.finance.entrance_fee == simulation::park::kMostEntranceFee.value);
    const Action below_nought { SetEntranceFee { .fee = units::Money { -100 } } };
    REQUIRE(simulation::actions::apply(&p.world, &below_nought));
    CHECK(p.model.finance.entrance_fee == 0);
    p.model.finance.flags = save::model::Finance::kEntranceFeeFixed;
    CHECK(simulation::actions::apply(&p.world, &no_money).error() == Refusal::Forbidden);
    CHECK(p.model.finance.entrance_fee == 0);
}
