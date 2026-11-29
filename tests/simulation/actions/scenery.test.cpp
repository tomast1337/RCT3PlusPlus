// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/item_category.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    constexpr u64 kTree = 50;     ///< A tree standing in the park
    constexpr u64 kEntrance = 60; ///< The park's entrance
    constexpr u64 kRideId = 70;   ///< Saved under the highest id yet

    save::model::PlacedObject item(const char* symbol, i32 col, i32 row)
    {
        return { .symbol = symbol, .col = col, .row = row, .base_height = 0 };
    }

    /// A park of 3 by 1 tiles, owned but for the last, with a tree, the park's entrance and a ride, and 1,000.00.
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
        bool sandbox = false;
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
                      .sandbox = sandbox };

        Park()
        {
            state.cash = units::Money { 100'000 };
            grid.width = 3;
            grid.height = 1;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(3);
            for (usize col = 0; col < 2; ++col)
                grid.cells[col].flags = static_cast<u8>(save::model::TileFlag::Owned);
            for (const auto [symbol, category, removal] : { std::tuple { "tree", rct3::park::ItemCategory::Tree, 2'000 }, std::tuple { "gate", rct3::park::ItemCategory::ParkEntrance, 0 } })
            {
                rct3::park::object::ObjectModel m;
                m.category = std::to_underlying(category);
                m.removal_cost = removal;
                models.emplace(rct3::park::object::model_key(item(symbol, 0, 0)), m);
            }
            objects.push_back(item("tree", 0, 0));
            objects.back().id = objects.back().owner_ref = kTree;
            objects.push_back(item("gate", 1, 0));
            objects.back().id = objects.back().owner_ref = kEntrance;
            rides.rides.emplace_back().base.id = kRideId;
        }

        [[nodiscard]] const save::model::PlacedObject& object(u64 id) const
        {
            return *std::ranges::find(objects, id, &save::model::PlacedObject::id);
        }
    };
} // namespace

TEST_CASE("placing scenery adds each item under a new id, paid for apiece")
{
    Park p;
    const Outcome done = simulation::actions::apply(p.world, Action { PlaceScenery { .objects = { item("tree", 0, 0), item("tree", 1, 0) }, .each = units::Money { 1'500 } } });
    REQUIRE(done);
    CHECK(done->cost == units::Money { 3'000 });
    CHECK(p.state.cash == units::Money { 97'000 });
    REQUIRE(p.objects.size() == 4);
    CHECK(p.objects[2].id == kRideId + 1);
    CHECK(p.objects[2].owner_ref == kRideId + 1);
    CHECK(p.objects[3].id == kRideId + 2);
    CHECK(p.placed.contains(kRideId + 1));
    REQUIRE(p.changed.put_scenery.size() == 1);
    CHECK(p.changed.put_scenery[0].by == PutScenery::By::Item);
    CHECK(p.changed.put_scenery[0].objects == std::vector<u64> { kRideId + 1, kRideId + 2 });

    SUBCASE("off the park's land it is refused, unless in a sandbox")
    {
        CHECK(check(p.world, PlaceScenery { .objects = { item("tree", 2, 0) } }).error() == Refusal::Forbidden);
        p.sandbox = true;
        CHECK(check(p.world, PlaceScenery { .objects = { item("tree", 2, 0) } }));
    }
    SUBCASE("an item whose model is not read is refused")
    {
        CHECK(check(p.world, PlaceScenery { .objects = { item("bush", 0, 0) } }).error() == Refusal::Missing);
    }
    SUBCASE("one the park cannot pay for is refused, and the park says so")
    {
        ActionQueue queue;
        ask(queue, p.sim, PlaceScenery { .objects = { item("tree", 0, 0) }, .each = units::Money { 200'000 } });
        apply_due(queue, p.world);
        CHECK(p.objects.size() == 4);
        CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
    }
}

TEST_CASE("a structure is paid for as one")
{
    Park p;
    const PlaceStructure built { .pieces = { item("tree", 0, 0), item("tree", 1, 0) }, .cost = units::Money { 5'000 } };
    REQUIRE(simulation::actions::apply(p.world, Action { built }));
    CHECK(p.state.cash == units::Money { 95'000 });
    REQUIRE(p.changed.put_scenery.size() == 1);
    CHECK(p.changed.put_scenery[0].by == PutScenery::By::Structure);
    CHECK(p.changed.put_scenery[0].objects.size() == 2);

    p.state.cash = units::Money { 4'000 };
    CHECK(check(p.world, built).error() == Refusal::CannotAfford);
}

TEST_CASE("a moved item is set down again under a new id, for nothing")
{
    Park p;
    save::model::PlacedObject to = item("tree", 1, 0);
    to.rotation = 2;
    REQUIRE(simulation::actions::apply(p.world, Action { MoveScenery { .object = kTree, .to = to } }));
    CHECK(p.object(kTree).hidden);
    CHECK(p.objects.back().id == kRideId + 1);
    CHECK(p.objects.back().col == 1);
    CHECK(p.objects.back().rotation == 2);
    CHECK(p.state.cash == units::Money { 100'000 });
    REQUIRE(p.changed.taken_scenery.size() == 1);
    CHECK(p.changed.taken_scenery[0].by == TakenScenery::By::Moved);
    REQUIRE(p.changed.put_scenery.size() == 1);
    CHECK(p.changed.put_scenery[0].by == PutScenery::By::Move);

    // Gone already, it cannot be moved again.
    CHECK(check(p.world, MoveScenery { .object = kTree, .to = to }).error() == Refusal::Missing);
}

TEST_CASE("pulling scenery down pays what its item says, passing over what is gone")
{
    Park p;
    const Outcome done = simulation::actions::apply(p.world, Action { RemoveScenery { .objects = { kTree, 999 } } });
    REQUIRE(done);
    CHECK(done->cost == units::Money { 2'000 });
    CHECK(p.object(kTree).hidden);
    CHECK(p.state.cash == units::Money { 98'000 });
    REQUIRE(p.changed.taken_scenery.size() == 1);
    CHECK(p.changed.taken_scenery[0].by == TakenScenery::By::Deleted);
    CHECK(p.changed.taken_scenery[0].objects == std::vector<u64> { kTree });
    CHECK(p.changed.taken_scenery[0].paid == units::Money { 2'000 });

    CHECK(check(p.world, RemoveScenery { .objects = { kTree } }).error() == Refusal::Missing);

    SUBCASE("the park's entrance stays, told in a box")
    {
        const Outcome refused = check(p.world, RemoveScenery { .objects = { kEntrance } });
        CHECK(refused.error() == Refusal::Forbidden);
        CHECK(refused.error().told == kParkEntranceStays);
        CHECK(refused.error().shown == Refusal::Shown::Box);
    }
    SUBCASE("what the park cannot pay to pull down stays, told in a box")
    {
        Park poor;
        poor.state.cash = units::Money { 1'000 };
        ActionQueue queue;
        ask(queue, poor.sim, RemoveScenery { .objects = { kTree } });
        apply_due(queue, poor.world);
        CHECK_FALSE(poor.object(kTree).hidden);
        CHECK(queue.boxed == std::vector<std::string> { std::string(simulation::park::kCannotPayKey) });
        CHECK(queue.told.empty());
    }
}

TEST_CASE("taking back what was just placed gives back its price for each still standing")
{
    Park p;
    REQUIRE(simulation::actions::apply(p.world, Action { PlaceScenery { .objects = { item("tree", 0, 0), item("tree", 1, 0) }, .each = units::Money { 1'500 } } }));
    REQUIRE(simulation::actions::apply(p.world, Action { RemoveScenery { .objects = { kRideId + 2 } } }));
    const units::Money before = *p.state.cash;
    const Outcome done = simulation::actions::apply(p.world, Action { TakeBackScenery { .objects = { kRideId + 1, kRideId + 2 }, .each = units::Money { 1'500 } } });
    REQUIRE(done);
    CHECK(*p.state.cash == before + units::Money { 1'500 });
    CHECK(p.object(kRideId + 1).hidden);
    CHECK(p.changed.taken_scenery.back().by == TakenScenery::By::TakenBack);
    CHECK(p.changed.taken_scenery.back().objects == std::vector<u64> { kRideId + 1 });

    // With none of it left, there is nothing to take back.
    CHECK(check(p.world, TakeBackScenery { .objects = { kRideId + 1, kRideId + 2 }, .each = units::Money { 1'500 } }).error() == Refusal::Missing);
}
