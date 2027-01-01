// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/item_category.hpp"
#include "park/queue_lines.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    constexpr u64 kBench = 40; ///< A bench, saved under the highest id yet

    /// A park of 5 by 1 flat tiles, owned but for the last, with 10,000.00. A gravel path costs 10.00 a piece on
    /// the ground, a queue 8.00, and taking a bench away 20.00.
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
            state.cash = units::Money { 1'000'000 };
            grid.width = 5;
            grid.height = 1;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(5);
            for (usize col = 0; col < 4; ++col)
                grid.cells[col].flags = static_cast<u8>(save::model::TileFlag::Owned);
            path_styles.push_back({ .name = "Gravel", .piece_cost = units::Money { 1'000 } });
            path_styles.push_back({ .name = "Line", .piece_cost = units::Money { 800 }, .queue = true });
            rct3::park::object::ObjectModel bench;
            bench.category = std::to_underlying(rct3::park::ItemCategory::Bench);
            bench.removal_cost = 2'000;
            bench.positioning = std::to_underlying(rct3::park::object::Positioning::PathSide);
            const auto placed_object = bench_at(0);
            models.emplace(rct3::park::object::model_key(&placed_object), bench);
            simulation::import_paths(&sim, paths, &grid);
        }

        static save::model::PlacedObject bench_at(i32 col)
        {
            return { .id = kBench, .symbol = "bench", .col = col, .row = 0, .base_height = 0 };
        }

        /// A trail begun on `col`, its next piece there, going on towards higher columns.
        static rct3::park::FootpathBuilder trail_at(i32 col)
        {
            rct3::park::FootpathBuilder b { .heading = rct3::park::Side::kNextCol };
            rct3::park::start_at(&b, { col, 0 });
            return b;
        }

        /// The steps of a trail from `col` on, `count` pieces straight on, flat.
        [[nodiscard]] std::vector<rct3::park::path::RouteStep> straight_on(i32 col, usize count) const
        {
            rct3::park::FootpathBuilder b = trail_at(col);
            std::vector<save::model::PathTile> laid = paths;
            std::vector<rct3::park::path::RouteStep> out;
            for (usize i = 0; i < count; ++i)
            {
                const park::NextPiece piece = *rct3::park::next_piece(&b, &grid);
                out.push_back({ .heading = b.heading, .slope = b.slope, .piece = piece });
                (void)rct3::park::lay_path(&b, &laid, piece, "Gravel", 1'000 + i, 0);
            }
            return out;
        }
    };
} // namespace

TEST_CASE("a click lays the trail's next piece, paid at its style's price, and the trail goes on from it")
{
    Park p;
    const LayPath click { .trail = Park::trail_at(0), .style = "Gravel", .steps = p.straight_on(0, 1) };
    const Action action { click };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.cash == units::Money { 999'000 });
    REQUIRE(p.paths.size() == 1);
    CHECK(p.paths[0].surface_name == "Gravel");
    CHECK(p.paths[0].kind == save::model::PathKind::Ground);
    CHECK(p.sim.paths.nodes().size() == 1); // Guests walk it at once
    REQUIRE(p.changed.laid_paths.size() == 1);
    const LaidPaths& laid = p.changed.laid_paths[0];
    CHECK(laid.by == LaidPaths::By::Click);
    REQUIRE(laid.trail.trail.size() == 1);
    CHECK(laid.trail.trail[0].laid == p.paths[0].id);
    REQUIRE(laid.pieces.size() == 1);
    CHECK(laid.pieces[0].path == p.paths[0].id);
    CHECK(laid.pieces[0].cost == units::Money { 1'000 });

    SUBCASE("the same piece again is walked over, for nothing")
    {
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(p.paths.size() == 1);
        CHECK(p.state.cash == units::Money { 999'000 });
        REQUIRE(p.changed.laid_paths.size() == 2);
        CHECK_FALSE(p.changed.laid_paths[1].pieces[0].path.has_value());
    }
}

TEST_CASE("laying a piece is refused off the park's land, in a style it lacks, or when the park cannot pay")
{
    Park p;
    const LayPath lay_path { .trail = Park::trail_at(4), .style = "Gravel", .steps = p.straight_on(4, 1) };
    CHECK(check(&p.world, &lay_path).error() == Refusal::Forbidden);
    p.enclosures = { .cols = 5, .rows = 1, .tiles = { std::nullopt, 0, std::nullopt, std::nullopt, std::nullopt }, .fences = { "Wire" }, .wear = { } };
    const LayPath in_enclosure { .trail = Park::trail_at(1), .style = "Gravel", .steps = p.straight_on(1, 1) };
    CHECK(check(&p.world, &in_enclosure).error() == Refusal::Forbidden);
    p.enclosures = { };
    const LayPath marble_path { .trail = Park::trail_at(0), .style = "Marble", .steps = p.straight_on(0, 1) };
    CHECK(check(&p.world, &marble_path).error() == Refusal::Missing);
    p.state.cash = units::Money { 500 };
    ActionQueue queue;
    ask(&queue, &p.sim, LayPath { .trail = Park::trail_at(0), .style = "Gravel", .steps = p.straight_on(0, 1) });
    apply_due(&queue, &p.world);
    CHECK(p.paths.empty());
    CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
}

TEST_CASE("a raised piece is drawn by an object of its own, and a queue has the plain railing")
{
    Park p;
    SUBCASE("raised")
    {
        rct3::park::FootpathBuilder b = Park::trail_at(0);
        b.start_height = 2;
        const park::NextPiece piece = *rct3::park::next_piece(&b, &p.grid);
        REQUIRE_FALSE(piece.ground);
        const Action action { LayPath { .trail = b, .style = "Gravel", .steps = { { .heading = b.heading, .slope = b.slope, .piece = piece } } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        REQUIRE(p.paths.size() == 1);
        REQUIRE(p.paths[0].elevation);
        REQUIRE(p.objects.size() == 1);
        CHECK(p.objects[0].id == p.paths[0].elevation->scenery_ref);
        CHECK(p.objects[0].owner_ref == p.paths[0].id);
        CHECK(p.state.cash < units::Money { 999'000 }); // Dearer off the ground
    }
    SUBCASE("queue")
    {
        rct3::park::FootpathBuilder b = Park::trail_at(0);
        b.queue = true;
        const Action lay_line { LayPath { .trail = b, .style = "Line", .steps = p.straight_on(0, 1) } };
        REQUIRE(simulation::actions::apply(&p.world, &lay_line));
        REQUIRE(p.paths.size() == 1);
        REQUIRE(p.paths[0].queue);
        CHECK(p.paths[0].queue->fence_symbol == rct3::park::kPlainQueueRailing);
        CHECK(p.state.cash == units::Money { 999'200 });
        CHECK(p.changed.laid_paths[0].railed == std::vector<u64> { p.paths[0].id });
    }
}

TEST_CASE("a route is refused whole when the park cannot pay for all of it, and laid piece by piece till the money runs out")
{
    Park p;
    p.state.cash = units::Money { 2'500 };
    const LayPath route { .trail = Park::trail_at(0), .style = "Gravel", .steps = p.straight_on(0, 3) };
    CHECK(check(&p.world, &route).error() == Refusal::CannotAfford);
    simulation::actions::apply(&p.world, &route);
    CHECK(p.paths.size() == 2);
    CHECK(p.state.cash == units::Money { 500 });
    REQUIRE(p.changed.laid_paths.size() == 1);
    CHECK(p.changed.laid_paths[0].by == LaidPaths::By::Route);
    CHECK(p.changed.laid_paths[0].trail.trail.size() == 2);
}

TEST_CASE("a stroke lays paths on the ground of the tiles without one, paid for at once")
{
    Park p;
    p.paths.push_back(rct3::park::ground_path({ 1, 0 }, "Gravel", 7));
    const PaintPaths stroke { .area = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 4, 0 } }, .style = "Gravel" };
    const Action action { stroke };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.paths.size() == 3);
    CHECK(p.state.cash == units::Money { 998'000 });
    REQUIRE(p.changed.laid_paths.size() == 1);
    CHECK(p.changed.laid_paths[0].by == LaidPaths::By::Stroke);
    CHECK(p.changed.laid_paths[0].pieces.size() == 2);

    SUBCASE("refused where every tile has its path already")
    {
        const PaintPaths paint_paths { .area = { { 1, 0 } }, .style = "Gravel" };
        CHECK(check(&p.world, &paint_paths).error() == Refusal::NothingToDo);
    }
    SUBCASE("refused when the park cannot pay for the whole stroke")
    {
        p.state.cash = units::Money { 500 };
        const PaintPaths gravel { .area = { { 3, 0 } }, .style = "Gravel" };
        CHECK(check(&p.world, &gravel).error() == Refusal::CannotAfford);
    }
}

TEST_CASE("taking a path away pays it back, and takes what guests use on its tile when it leaves the tile bare")
{
    Park p;
    p.paths.push_back(rct3::park::ground_path({ 1, 0 }, "Gravel", 7));
    p.objects.push_back(Park::bench_at(1));
    const Action action { RemovePaths { .paths = { 7 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.paths.empty());
    CHECK(p.objects[0].hidden);
    CHECK(p.state.cash == units::Money { 999'000 });
    REQUIRE(p.changed.taken_paths.size() == 1);
    REQUIRE(p.changed.taken_paths[0].paths.size() == 1);
    CHECK(p.changed.taken_paths[0].paths[0].back == units::Money { 1'000 });
    CHECK(p.changed.taken_paths[0].items_paid == units::Money { 2'000 });
    REQUIRE(p.changed.taken_scenery.size() == 1);
    CHECK(p.changed.taken_scenery[0].by == TakenScenery::By::WithPaths);

    SUBCASE("a path gone already is refused")
    {
        const RemovePaths remove_paths { .paths = { 7 } };
        CHECK(check(&p.world, &remove_paths).error() == Refusal::Missing);
    }
}

TEST_CASE("taking a path away leaves what stands on its tile while another path is there, and is refused when the park cannot pay")
{
    Park p;
    p.paths.push_back(rct3::park::ground_path({ 1, 0 }, "Gravel", 7));
    p.objects.push_back(Park::bench_at(1));
    SUBCASE("another path on the tile")
    {
        save::model::PathTile bridge = rct3::park::ground_path({ 1, 0 }, "Gravel", 8);
        bridge.kind = save::model::PathKind::Flying;
        bridge.elevation = save::model::PathElevation { .quantised_height = 4 };
        p.paths.push_back(bridge);
        const Action action { RemovePaths { .paths = { 7 } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(p.paths.size() == 1);
        CHECK_FALSE(p.objects[0].hidden);
        CHECK(p.state.cash == units::Money { 1'001'000 });
    }
    SUBCASE("the bench costs more than the park has with the path paid back")
    {
        p.state.cash = units::Money { 500 };
        const RemovePaths remove_paths { .paths = { 7 } };
        const Outcome refused = check(&p.world, &remove_paths);
        REQUIRE_FALSE(refused);
        CHECK(refused.error() == Refusal::CannotAfford);
        CHECK(refused.error().told == simulation::park::kCannotPayKey);
    }
}

TEST_CASE("paths on land the park does not own are left where they are, and pay nothing back")
{
    Park p;
    p.paths.push_back(rct3::park::ground_path({ 1, 0 }, "Gravel", 7));
    p.paths.push_back(rct3::park::ground_path({ 4, 0 }, "Gravel", 9)); // Off the park's land
    const RemovePaths unowned { .paths = { 9 } };
    const Outcome refused = check(&p.world, &unowned);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Refusal::Forbidden);
    CHECK(refused.error().told == kPathNotOwnedKey);
    // Over an area, the park's own paths go and the others stay.
    const Action both { RemovePaths { .paths = { 7, 9 } } };
    REQUIRE(simulation::actions::apply(&p.world, &both));
    REQUIRE(p.paths.size() == 1);
    CHECK(p.paths[0].id == 9);
    CHECK(p.state.cash == units::Money { 1'001'000 });
}
