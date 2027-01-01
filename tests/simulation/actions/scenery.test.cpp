// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/item_category.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/ride_events.hpp"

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

    /// A park of 4 by 1 tiles, owned but for the last, with a tree filling the first, the park's entrance on the
    /// next, a ride, and 1,000.00. A tree costs 15.00 and a bench, which goes on paths, 5.00.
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

        Park()
        {
            state.cash = units::Money { 100'000 };
            grid.width = 4;
            grid.height = 1;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(4);
            for (usize col = 0; col < 3; ++col)
                grid.cells[col].flags = static_cast<u8>(save::model::TileFlag::Owned);
            using enum rct3::park::ItemCategory;
            for (const auto [symbol, category, price, removal] : { std::tuple { "tree", Tree, 1'500, 2'000 }, std::tuple { "gate", ParkEntrance, 0, 0 }, std::tuple { "bench", Bench, 500, 0 } })
            {
                rct3::park::object::ObjectModel m;
                m.category = std::to_underlying(category);
                m.price = price;
                m.removal_cost = removal;
                m.ground_height = false;
                m.levels = { { 100, { }, { } } };
                if (category == Tree)
                    m.solid = { std::array<i32, 2> { 0, 4 } };
                if (category == Bench)
                    m.positioning = std::to_underlying(rct3::park::object::Positioning::PathSide);
                const auto placed_object = item(symbol, 0, 0);
                models.emplace(rct3::park::object::model_key(&placed_object), m);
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

TEST_CASE("placing scenery adds each item under a new id, paid for apiece at its item's price")
{
    Park p;
    const Action action { PlaceScenery { .objects = { item("tree", 1, 0), item("tree", 2, 0) } } };
    const Outcome done = simulation::actions::apply(&p.world, &action);
    REQUIRE(done);
    CHECK(p.state.cash == units::Money { 97'000 });
    REQUIRE(p.objects.size() == 4);
    CHECK(p.objects[2].id == kRideId + 1);
    CHECK(p.objects[2].owner_ref == kRideId + 1);
    CHECK(p.objects[3].id == kRideId + 2);
    CHECK(p.placed.contains(kRideId + 1));
    REQUIRE(p.changed.put_scenery.size() == 1);
    CHECK(p.changed.put_scenery[0].by == PutScenery::By::Item);
    CHECK(p.changed.put_scenery[0].objects == std::vector<u64> { kRideId + 1, kRideId + 2 });
    CHECK(p.changed.put_scenery[0].cost == units::Money { 3'000 });

    SUBCASE("off the park's land it is refused, unless in a sandbox")
    {
        const PlaceScenery place_scenery { .objects = { item("tree", 3, 0) } };
        CHECK(check(&p.world, &place_scenery).error() == Refusal::Forbidden);
        p.sandbox = true;
        const PlaceScenery tree_beside { .objects = { item("tree", 3, 0) } };
        CHECK(check(&p.world, &tree_beside));
    }
    SUBCASE("an item whose model is not read is refused")
    {
        const PlaceScenery bush { .objects = { item("bush", 0, 0) } };
        CHECK(check(&p.world, &bush).error() == Refusal::Missing);
    }
}

TEST_CASE("a billboard placed with a picture shows it, the picture added to the park's adverts once")
{
    Park p;
    const Action action { PlaceScenery { .objects = { item("tree", 1, 0), item("tree", 2, 0) }, .picture = "My Pictures\\logo.png" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    REQUIRE(p.objects.size() == 4);
    CHECK(p.objects[2].advert == save::model::kOwnAdvert);
    CHECK(p.objects[3].advert == save::model::kOwnAdvert);
    CHECK(p.adverts.pictures == std::vector<std::string> { "My Pictures\\logo.png" });
    const PlaceScenery too_long { .objects = { item("tree", 0, 0) }, .picture = std::string(save::model::kLongestPictureName + 1, 'a') };
    CHECK(check(&p.world, &too_long).error() == Refusal::Missing);
}

TEST_CASE("placing scenery with levelling on levels the ground under it first, paid for with it")
{
    Park p;
    rct3::park::object::ObjectModel rock;
    rock.category = std::to_underlying(rct3::park::ItemCategory::SmallScenery);
    rock.price = 1'000;
    rock.levels = { { 100, { }, { } } };
    const save::model::PlacedObject on_slope { .symbol = "rock", .col = 2, .row = 0, .base_height = 1 };
    p.models.emplace(rct3::park::object::model_key(&on_slope), rock);
    p.grid.cells[2].corners = { 0, 0, 2, 2 };
    const auto& corners = p.grid.cells[2].corners;

    SUBCASE("levelled to its height, the ground's cost beside its price")
    {
        const Action action { PlaceScenery { .objects = { on_slope }, .flatten = rct3::park::ride::Flatten::Sharp } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(std::ranges::all_of(corners, [](f32 h) { return h == 1; }));
        REQUIRE(p.changed.ground.size() == 1);
        CHECK(p.changed.ground[0].cost > units::Money { });
        CHECK(p.state.cash == units::Money { 99'000 } - p.changed.ground[0].cost);
    }
    SUBCASE("with levelling off, or under a tree, the ground stays")
    {
        save::model::PlacedObject tree = item("tree", 2, 0);
        tree.base_height = 1;
        for (const PlaceScenery& place : { PlaceScenery { .objects = { on_slope } }, PlaceScenery { .objects = { tree }, .flatten = rct3::park::ride::Flatten::Sharp } })
        {
            const Action action { place };
            REQUIRE(simulation::actions::apply(&p.world, &action));
            CHECK(corners == std::array<f32, 4> { 0, 0, 2, 2 });
            CHECK(p.changed.ground.empty());
            p.objects.pop_back();
        }
    }
}

TEST_CASE("scenery needs room where it goes")
{
    Park p;
    SUBCASE("where a solid item stands it is refused")
    {
        const PlaceScenery place_scenery { .objects = { item("tree", 0, 0) } };
        CHECK(check(&p.world, &place_scenery).error() == Refusal::Forbidden);
    }
    SUBCASE("on a path it is refused, unless in a sandbox")
    {
        p.paths.push_back({ .kind = save::model::PathKind::Ground, .col = 1, .row = 0 });
        const PlaceScenery tree_taken { .objects = { item("tree", 1, 0) } };
        CHECK(check(&p.world, &tree_taken).error() == Refusal::Forbidden);
        p.sandbox = true;
        const PlaceScenery tree_free { .objects = { item("tree", 1, 0) } };
        CHECK(check(&p.world, &tree_free));
    }
    SUBCASE("a path item goes only on a path, and not on a side one has already")
    {
        const PlaceScenery bench_taken { .objects = { item("bench", 1, 0) } };
        CHECK(check(&p.world, &bench_taken).error() == Refusal::Forbidden);
        p.paths.push_back({ .kind = save::model::PathKind::Ground, .col = 1, .row = 0 });
        const Action action { PlaceScenery { .objects = { item("bench", 1, 0) } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(p.state.cash == units::Money { 99'500 });
        CHECK(check(&p.world, &bench_taken).error() == Refusal::Forbidden);
    }
    SUBCASE("a run passes over the items with no room")
    {
        const Action two_trees { PlaceScenery { .objects = { item("tree", 0, 0), item("tree", 1, 0) } } };
        REQUIRE(simulation::actions::apply(&p.world, &two_trees));
        CHECK(p.objects.size() == 3);
        CHECK(p.objects.back().col == 1);
    }
}

TEST_CASE("a run is paid for item by item, stopping where the money does")
{
    Park p;
    p.state.cash = units::Money { 2'000 };
    SUBCASE("the park cannot pay for the first: refused, and the park says so")
    {
        p.state.cash = units::Money { 1'000 };
        ActionQueue queue;
        ask(&queue, &p.sim, PlaceScenery { .objects = { item("tree", 1, 0) } });
        apply_due(&queue, &p.world);
        CHECK(p.objects.size() == 2);
        CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
    }
    SUBCASE("those it can pay for are set down, and the park says it cannot pay for the rest")
    {
        const Action action { PlaceScenery { .objects = { item("tree", 1, 0), item("tree", 2, 0) } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(p.objects.size() == 3);
        CHECK(p.state.cash == units::Money { 500 });
        REQUIRE(p.changed.put_scenery.size() == 1);
        CHECK(p.changed.put_scenery[0].cost == units::Money { 1'500 });
        CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
    }
}

TEST_CASE("a structure is paid for as one, at its items' prices")
{
    Park p;
    const PlaceStructure built { .pieces = { item("tree", 1, 0), item("tree", 2, 0) } };
    const Action action { built };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.cash == units::Money { 97'000 });
    REQUIRE(p.changed.put_scenery.size() == 1);
    CHECK(p.changed.put_scenery[0].by == PutScenery::By::Structure);
    CHECK(p.changed.put_scenery[0].objects.size() == 2);
    CHECK(p.changed.put_scenery[0].cost == units::Money { 3'000 });

    SUBCASE("refused where it has no room")
    {
        CHECK(check(&p.world, &built).error() == Refusal::Forbidden);
    }
    SUBCASE("refused off the park's land, even in a sandbox")
    {
        p.sandbox = true;
        const PlaceStructure place_structure { .pieces = { item("bench", 3, 0) } };
        CHECK(check(&p.world, &place_structure).error() == Refusal::Forbidden);
    }
    SUBCASE("refused when the park cannot pay for the whole")
    {
        p.state.cash = units::Money { 2'000 };
        const PlaceStructure benches { .pieces = { item("bench", 1, 0), item("bench", 2, 0), item("bench", 1, 0), item("bench", 2, 0), item("bench", 1, 0) } };
        CHECK(check(&p.world, &benches).error() == Refusal::CannotAfford);
    }
}

TEST_CASE("a moved item is set down again under a new id, for nothing")
{
    Park p;
    save::model::PlacedObject to = item("tree", 1, 0);
    to.rotation = 2;
    const Action action { MoveScenery { .objects = { kTree }, .to = { to } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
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
    const MoveScenery move_scenery { .objects = { kTree }, .to = { to } };
    CHECK(check(&p.world, &move_scenery).error() == Refusal::Missing);
}

TEST_CASE("a moved item needs room where it goes, though not from itself")
{
    Park p;
    const MoveScenery move_scenery { .objects = { kTree }, .to = { item("tree", 0, 0) } };
    CHECK(check(&p.world, &move_scenery));
    const Action action { PlaceScenery { .objects = { item("tree", 2, 0) } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const MoveScenery move_tree { .objects = { kTree }, .to = { item("tree", 2, 0) } };
    CHECK(check(&p.world, &move_tree).error() == Refusal::Forbidden);
}

TEST_CASE("items moved together leave their room free for each other")
{
    Park p;
    const Action place { PlaceScenery { .objects = { item("tree", 2, 0) } } };
    REQUIRE(simulation::actions::apply(&p.world, &place));
    const u64 other = p.objects.back().id;
    // Swapped: either alone is refused, the other standing where it goes.
    const MoveScenery alone { .objects = { kTree }, .to = { item("tree", 2, 0) } };
    CHECK(check(&p.world, &alone).error() == Refusal::Forbidden);
    const Action swap { MoveScenery { .objects = { kTree, other }, .to = { item("tree", 2, 0), item("tree", 0, 0) } } };
    REQUIRE(simulation::actions::apply(&p.world, &swap));
    CHECK(p.object(kTree).hidden);
    CHECK(p.object(other).hidden);
    CHECK(p.objects[p.objects.size() - 2].col == 2);
    CHECK(p.objects.back().col == 0);
    REQUIRE(p.changed.put_scenery.size() == 2);
    CHECK(p.changed.put_scenery[1].objects.size() == 2);
    CHECK(p.changed.taken_scenery.back().objects == std::vector<u64> { kTree, other });
}

TEST_CASE("a move with a piece missing or one place too few is refused")
{
    Park p;
    const MoveScenery gone { .objects = { kTree, 999 }, .to = { item("tree", 2, 0), item("tree", 0, 0) } };
    CHECK(check(&p.world, &gone).error() == Refusal::Missing);
    const MoveScenery short_of { .objects = { kTree }, .to = { } };
    CHECK(check(&p.world, &short_of).error() == Refusal::Missing);
}

TEST_CASE("pulling scenery down pays what its item says, passing over what is gone")
{
    Park p;
    const Action action { RemoveScenery { .objects = { kTree, 999 } } };
    const Outcome done = simulation::actions::apply(&p.world, &action);
    REQUIRE(done);
    CHECK(done->cost == units::Money { 2'000 });
    CHECK(p.object(kTree).hidden);
    CHECK(p.state.cash == units::Money { 98'000 });
    REQUIRE(p.changed.taken_scenery.size() == 1);
    CHECK(p.changed.taken_scenery[0].by == TakenScenery::By::Deleted);
    CHECK(p.changed.taken_scenery[0].objects == std::vector<u64> { kTree });
    CHECK(p.changed.taken_scenery[0].paid == units::Money { 2'000 });

    const RemoveScenery remove_scenery { .objects = { kTree } };
    CHECK(check(&p.world, &remove_scenery).error() == Refusal::Missing);

    SUBCASE("the park's entrance stays, told in a box")
    {
        const RemoveScenery remove_entrance { .objects = { kEntrance } };
        const Outcome refused = check(&p.world, &remove_entrance);
        CHECK(refused.error() == Refusal::Forbidden);
        CHECK(refused.error().told == kParkEntranceStays);
        CHECK(refused.error().shown == Refusal::Shown::Box);
    }
    SUBCASE("what the park cannot pay to pull down stays, told in a box")
    {
        Park poor;
        poor.state.cash = units::Money { 1'000 };
        ActionQueue queue;
        ask(&queue, &poor.sim, RemoveScenery { .objects = { kTree } });
        apply_due(&queue, &poor.world);
        CHECK_FALSE(poor.object(kTree).hidden);
        CHECK(queue.boxed == std::vector<std::string> { std::string(simulation::park::kCannotPayKey) });
        CHECK(queue.told.empty());
    }
}

TEST_CASE("a ride event goes with the scenery it stands as")
{
    Park p;
    auto& r = p.sim.registry;
    r.emplace<simulation::RideEvent>(r.create(), simulation::RideEvent { .object = kTree });
    const auto other = r.create();
    r.emplace<simulation::RideEvent>(other, simulation::RideEvent { .object = 999 });
    const Action action { RemoveScenery { .objects = { kTree } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const auto left = r.view<const simulation::RideEvent>();
    REQUIRE(left.size() == 1);
    CHECK(*left.begin() == other);
}

TEST_CASE("taking back what was just placed gives back its price for each still standing")
{
    Park p;
    const Action action { PlaceScenery { .objects = { item("tree", 1, 0), item("tree", 2, 0) } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const Action remove_part { RemoveScenery { .objects = { kRideId + 2 } } };
    REQUIRE(simulation::actions::apply(&p.world, &remove_part));
    const units::Money before = *p.state.cash;
    const Action take_back { TakeBackScenery { .objects = { kRideId + 1, kRideId + 2 } } };
    const Outcome done = simulation::actions::apply(&p.world, &take_back);
    REQUIRE(done);
    CHECK(*p.state.cash == before + units::Money { 1'500 });
    CHECK(p.object(kRideId + 1).hidden);
    CHECK(p.changed.taken_scenery.back().by == TakenScenery::By::TakenBack);
    CHECK(p.changed.taken_scenery.back().objects == std::vector<u64> { kRideId + 1 });

    // With none of it left, there is nothing to take back.
    const TakeBackScenery take_back_scenery { .objects = { kRideId + 1, kRideId + 2 } };
    CHECK(check(&p.world, &take_back_scenery).error() == Refusal::Missing);
}

TEST_CASE("a loudspeaker's setup is changed whole, keeping its name when none is given and its volume in range")
{
    Park p;
    auto& r = p.sim.registry;
    const entt::entity speaker = r.create();
    r.emplace<simulation::PathItem>(speaker, simulation::PathItem { .kind = simulation::PathItemKind::Speaker, .object = kTree });
    r.emplace<simulation::ItemSetup>(speaker, simulation::ItemSetup { .name = "%ME% 1" });

    const Action action { SetUpItem { .object = kTree, .setup = { .name = "", .music = "Tea Party.wma", .volume = 9, .playing = false } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const auto& setup = r.get<simulation::ItemSetup>(speaker);
    CHECK(setup.name == "%ME% 1");
    CHECK(setup.music == "Tea Party.wma");
    CHECK(setup.volume == simulation::kLoudestSpeaker);
    CHECK_FALSE(setup.playing);

    // Only what stands as a photo spot or a loudspeaker has a setup.
    const SetUpItem gate { .object = kEntrance };
    CHECK(check(&p.world, &gate).error() == Refusal::Missing);
}
