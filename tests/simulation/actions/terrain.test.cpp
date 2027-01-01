// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/boundary_fence.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/messages.hpp"

#include <algorithm>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    /// A park of 3 by 3 flat tiles, owned but for the last row, whose middle is on sale, and 1,000.00. The middle
    /// tile is dug 2 units deep.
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
            grid.width = 3;
            grid.height = 3;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(9);
            for (usize i = 0; i < 6; ++i)
                grid.cells[i].flags = static_cast<u8>(save::model::TileFlag::Owned);
            grid.cells[7].flags = static_cast<u8>(save::model::TileFlag::ForSale);
            grid.at(1, 1).corners = { -2, -2, -2, -2 };
            model.finance.land_buy_cost = 2'000;
        }
    };

    bool told(const Park* p, std::string_view key)
    {
        return std::ranges::contains(p->state.messages.list, key, &simulation::park::ParkMessage::text_key);
    }
} // namespace

TEST_CASE("the ground is shaped where the park owns it, paid by how far its corners move")
{
    Park p;
    SUBCASE("a tile raised a unit at each corner")
    {
        const Action action { ShapeGround { .cuts = { { .tile = { 0, 0 }, .corners = { 1, 1, 1, 1 } } } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(p.grid.at(0, 0).corners == std::array { 1.0f, 1.0f, 1.0f, 1.0f });
        CHECK(p.state.cash == units::Money { 99'900 });
        REQUIRE(p.changed.ground.size() == 1);
        CHECK(p.changed.ground[0].by == GroundChanged::By::Shaped);
        CHECK(p.changed.ground[0].cost == units::Money { 100 });
    }
    SUBCASE("a step however small is never free")
    {
        const Action nudge_corner { ShapeGround { .cuts = { { .tile = { 0, 0 }, .corners = { 0.01f, 0, 0, 0 } } } } };
        REQUIRE(simulation::actions::apply(&p.world, &nudge_corner));
        CHECK(p.state.cash == units::Money { 99'999 });
    }
    SUBCASE("land the park does not own stays")
    {
        const Action raise_two { ShapeGround { .cuts = { { .tile = { 0, 0 }, .corners = { 1, 1, 1, 1 } }, { .tile = { 0, 2 }, .corners = { 1, 1, 1, 1 } } } } };
        const auto done = simulation::actions::apply(&p.world, &raise_two);
        REQUIRE(!done);
        CHECK(done.error() == Refusal::Forbidden);
        CHECK(p.grid.at(0, 0).corners == std::array { 0.0f, 0.0f, 0.0f, 0.0f });
    }
    SUBCASE("the park cannot pay: refused, and the park says so")
    {
        p.state.cash = units::Money { 50 };
        ActionQueue queue;
        ask(&queue, &p.sim, ShapeGround { .cuts = { { .tile = { 0, 0 }, .corners = { 1, 1, 1, 1 } } } });
        apply_due(&queue, &p.world);
        CHECK(p.grid.at(0, 0).corners == std::array { 0.0f, 0.0f, 0.0f, 0.0f });
        CHECK(told(&p, simulation::park::kCannotPayKey));
    }
}

TEST_CASE("the ground is painted where the park owns it, for nothing")
{
    Park p;
    const Action action { PaintGround { .tiles = { { 0, 0 }, { 0, 2 } }, .surface = 3 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.grid.at(0, 0).surface == 3);
    CHECK(p.grid.at(0, 2).surface == 0);
    CHECK(p.state.cash == units::Money { 100'000 });
    SUBCASE("cliffs apart from the surface")
    {
        const Action paint_cliff { PaintGround { .tiles = { { 0, 0 } }, .surface = 2, .cliff = true } };
        REQUIRE(simulation::actions::apply(&p.world, &paint_cliff));
        CHECK(p.grid.at(0, 0).cliff_style == 2);
        CHECK(p.grid.at(0, 0).surface == 3);
    }
    SUBCASE("nothing to paint: refused")
    {
        CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    }
}

TEST_CASE("land on sale is bought at the park's price")
{
    Park p;
    SUBCASE("bought, and the park's fence follows")
    {
        const Action action { BuyLand { .tiles = { { 0, 2 }, { 1, 2 } } } };
        REQUIRE(simulation::actions::apply(&p.world, &action));
        CHECK(rct3::park::owned_outright(&p.grid.at(1, 2)));
        CHECK(!rct3::park::owned_outright(&p.grid.at(0, 2)));
        CHECK(p.state.cash == units::Money { 98'000 });
        CHECK(p.changed.land_owned);
    }
    SUBCASE("nothing on sale: refused")
    {
        const Action buy_outside { BuyLand { .tiles = { { 0, 2 } } } };
        CHECK(simulation::actions::apply(&p.world, &buy_outside).error() == Refusal::Missing);
    }
    SUBCASE("the park cannot pay: refused")
    {
        p.state.cash = units::Money { 1'000 };
        const Action buy_dear { BuyLand { .tiles = { { 1, 2 } } } };
        CHECK(simulation::actions::apply(&p.world, &buy_dear).error() == Refusal::CannotAfford);
        CHECK(!rct3::park::owned_outright(&p.grid.at(1, 2)));
    }
}

TEST_CASE("water is poured where the ground holds it, and taken away")
{
    Park p;
    const Action action { PourWater { .tile = { 1, 1 }, .level = -1 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    REQUIRE(p.water.bodies.size() == 1);
    CHECK(p.changed.ground.back().water);
    const Action remove_lake { RemoveLake { .tile = { 1, 1 } } };
    REQUIRE(simulation::actions::apply(&p.world, &remove_lake));
    CHECK(p.water.bodies.empty());
    SUBCASE("no lake to take away: refused")
    {
        CHECK(simulation::actions::apply(&p.world, &remove_lake).error() == Refusal::Missing);
    }
    SUBCASE("not on land the park does not own, and the park says so")
    {
        ActionQueue queue;
        ask(&queue, &p.sim, PourWater { .tile = { 0, 2 }, .level = 1 });
        apply_due(&queue, &p.world);
        CHECK(p.water.bodies.empty());
        CHECK(told(&p, kWaterRefused));
    }
}

TEST_CASE("waterfalls need lakes at both ends, and to be there to go")
{
    Park p;
    const Action action { MakeWaterfall { .upper = { 0, 0 }, .lower = { 1, 1 } } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    const Action waterfall_missing { RemoveWaterfalls { .tops = { { 1, 2, 3 } } } };
    CHECK(simulation::actions::apply(&p.world, &waterfall_missing).error() == Refusal::Missing);
}
