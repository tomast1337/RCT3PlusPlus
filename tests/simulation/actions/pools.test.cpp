// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/build_catalogue.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/components.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/swimming.hpp"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;
using rct3::park::pools::PoolKind;
using rct3::park::pools::PoolSquare;

namespace
{
    /// A park of 6 by 3 flat tiles at height 4, owned but for the last column, with 10,000.00, whose pool type's
    /// price list holds 1.00 to 18.00, and a lamp for the paving at 5.00 and a changing room among its extras.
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
        std::vector<rct3::park::BuildItem> items { };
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
                      .build_items = items,
                      .show_tricks = show_tricks,
                      .track_catalogues = track_catalogues,
                      .platform_names = platform_names };

        Park()
        {
            state.cash = units::Money { 1'000'000 };
            grid.width = 6;
            grid.height = 3;
            grid.tile_size_x = 4;
            grid.tile_size_z = 4;
            grid.cells.resize(18);
            for (usize i = 0; i < grid.cells.size(); ++i)
            {
                grid.cells[i].corners.fill(4);
                if (i % 6 != 5)
                    grid.cells[i].flags = static_cast<u8>(save::model::TileFlag::Owned);
            }
            rct3::park::BuildItem tiles { .symbol = std::string(rct3::park::kPoolTiles), .overlay = std::string(rct3::park::kPoolOverlay), .list = rct3::park::BuildList::Pools, .kind = rct3::park::BuildKind::PoolSquare };
            for (i32 i = 1; i <= 18; ++i)
                tiles.pool_prices.push_back(i * 100);
            items.push_back(tiles);
            items.push_back({ .price = units::Money { 500 }, .symbol = "Lamp", .overlay = std::string(rct3::park::kPoolOverlay), .pool_extra = "CentralSolid", .kind = rct3::park::BuildKind::PoolExtra });
            items.push_back({ .symbol = "Room", .overlay = "Rooms", .kind = rct3::park::BuildKind::PoolRoom });
        }

        [[nodiscard]] std::span<const i32, 18> prices() const
        {
            return std::span<const i32, 18>(items[0].pool_prices.data(), 18);
        }

        /// Paving on row 1 from column `from` to `to`, at the ground's height.
        static LayPool paving(i32 from, i32 to)
        {
            LayPool lay { .from = { from, 1 }, .to = { to, 1 } };
            for (i32 col = from; col <= to; ++col)
                lay.squares.push_back({ .col = col, .row = 1, .kind = PoolKind::Tile, .surface = 4, .depth = 2 });
            return lay;
        }
    };
} // namespace

TEST_CASE("a drag lays its squares, paid at the pool type's prices, digging the ground to their floors")
{
    Park p;
    const LayPool lay = Park::paving(1, 2);
    const Action action { lay };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const units::Money each = rct3::park::pools::pool_build_cost(p.prices(), &lay.squares[0]);
    CHECK(p.state.cash == units::Money { 1'000'000 } - each - each);
    REQUIRE(p.pools.squares.size() == 2);
    CHECK(p.grid.at(1, 1).corners[0] == 2.0f);
    CHECK(p.pools.squares[0].ground == std::array { 4.0f, 4.0f, 4.0f, 4.0f });
    REQUIRE(p.changed.pools.size() == 1);
    CHECK(p.changed.pools[0].by == PoolsChanged::By::Drag);
    CHECK(p.changed.pools[0].cost == each + each);

    SUBCASE("taken up again, it is paid back and the ground put back")
    {
        const Action take_up { TakeUpPool { .from = { 1, 1 }, .to = { 2, 1 } } };
        REQUIRE(simulation::actions::apply(&p.world, &take_up));
        CHECK(p.pools.squares.empty());
        CHECK(p.grid.at(1, 1).corners[0] == 4.0f);
        const units::Money back = rct3::park::pools::pool_refund(p.prices(), &lay.squares[0]);
        CHECK(p.state.cash == units::Money { 1'000'000 } - each - each - back - back);
        CHECK(p.changed.pools.back().by == PoolsChanged::By::TakenUp);
    }
}

TEST_CASE("squares are refused off the park's own land, where there are none to take up, or when the park cannot pay")
{
    Park p;
    const auto lay_pool = Park::paving(4, 5);
    CHECK(check(&p.world, &lay_pool).error() == Refusal::Forbidden);
    const TakeUpPool take_up_pool { .from = { 0, 0 }, .to = { 2, 2 } };
    CHECK(check(&p.world, &take_up_pool).error() == Refusal::NothingToDo);
    p.state.cash = units::Money { 100 };
    ActionQueue queue;
    ask(&queue, &p.sim, Park::paving(1, 2));
    apply_due(&queue, &p.world);
    CHECK(p.pools.squares.empty());
    CHECK(std::ranges::contains(p.state.messages.list, simulation::park::kCannotPayKey, &simulation::park::ParkMessage::text_key));
}

TEST_CASE("a high diving board must face water at its level or below")
{
    Park p;
    const PoolSquare dive { .col = 1, .row = 1, .kind = PoolKind::HighDive, .surface = 4, .depth = 2, .board = rct3::park::pools::kBoardLevel, .side = rct3::park::Side::kNextCol };
    const LayPool lay_pool { .squares = { dive }, .from = { 1, 1 }, .to = { 1, 1 } };
    CHECK(check(&p.world, &lay_pool).error() == Refusal::Forbidden);
    p.pools.squares.push_back({ .col = 2, .row = 1, .kind = PoolKind::Water, .surface = 4, .depth = 2 });
    CHECK(check(&p.world, &lay_pool).has_value());
}

TEST_CASE("an extra is paid for where it fits; a changing room goes beside the paving for nothing")
{
    Park p;
    const Action action { Park::paving(1, 3) };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const PutPoolExtra lamp { .symbol = "Lamp", .overlay = std::string(rct3::park::kPoolOverlay), .at = { 2, 1 } };
    const PutPoolExtra put_pool_extra { .symbol = "Lamp", .overlay = std::string(rct3::park::kPoolOverlay), .at = { 0, 0 } };
    CHECK(check(&p.world, &put_pool_extra).error() == Refusal::Forbidden);
    const PutPoolExtra slide { .symbol = "Slide", .overlay = std::string(rct3::park::kPoolOverlay), .at = { 2, 1 } };
    CHECK(check(&p.world, &slide).error() == Refusal::Missing);
    const units::Money before = *p.state.cash;
    const Action place_lamp { lamp };
    REQUIRE(simulation::actions::apply(&p.world, &place_lamp));
    CHECK(*p.state.cash == before - units::Money { 500 });
    REQUIRE(p.pools.extras.size() == 1);
    CHECK(p.changed.pools.back().by == PoolsChanged::By::Extra);

    const PutPoolExtra room { .symbol = "Room", .overlay = "Rooms", .at = { 1, 0 }, .side = rct3::park::Side::kNextRow };
    const Action place_room { room };
    REQUIRE(simulation::actions::apply(&p.world, &place_room));
    CHECK(*p.state.cash == before - units::Money { 500 });
    REQUIRE(p.pools.rooms.size() == 1);
    CHECK(check(&p.world, &room).error() == Refusal::Forbidden); // Another room cannot open on the same square

    SUBCASE("the complex's settings go to all its rooms; a blank name is refused")
    {
        const Action set_ticket { ChangePoolComplex { .room = { 1, 0 }, .edit = PoolEdit::Ticket, .value = 250 } };
        REQUIRE(simulation::actions::apply(&p.world, &set_ticket));
        CHECK(p.pools.rooms[0].ticket == 250);
        const Action open_room { ChangePoolComplex { .room = { 1, 0 }, .edit = PoolEdit::Open, .value = 1 } };
        REQUIRE(simulation::actions::apply(&p.world, &open_room));
        CHECK(p.pools.rooms[0].open);
        const ChangePoolComplex change_pool_complex { .room = { 1, 0 }, .edit = PoolEdit::Name, .text = "  " };
        CHECK(check(&p.world, &change_pool_complex).error() == Refusal::NothingToDo);
        const ChangePoolComplex ticket_missing { .room = { 3, 0 }, .edit = PoolEdit::Ticket, .value = 250 };
        CHECK(check(&p.world, &ticket_missing).error() == Refusal::Missing);
        const ChangePoolComplex mechanic_check { .room = { 1, 0 }, .edit = PoolEdit::Mechanic };
        CHECK(check(&p.world, &mechanic_check).error() == Refusal::Missing); // Not taken into the simulation yet
        const entt::entity door = p.sim.registry.create();
        p.sim.registry.emplace<simulation::PoolDoor>(door, simulation::PoolDoor { .col = 1, .row = 0 });
        const Action set_mechanic { ChangePoolComplex { .room = { 1, 0 }, .edit = PoolEdit::Mechanic } };
        REQUIRE(simulation::actions::apply(&p.world, &set_mechanic));
        CHECK(p.sim.registry.get<simulation::Upkeep>(door).called);
    }
    SUBCASE("the room taken away")
    {
        const Action remove_room { RemovePoolRoom { .room = { 1, 0 } } };
        REQUIRE(simulation::actions::apply(&p.world, &remove_room));
        CHECK(p.pools.rooms.empty());
        CHECK(check(&p.world, RemovePoolRoom { .room = { 1, 0 } }).error() == Refusal::Missing);
    }
    SUBCASE("the complex sold, every square paid back and the ground put back")
    {
        const units::Money each = rct3::park::pools::pool_refund(p.prices(), &p.pools.squares[0]);
        const units::Money back = each + each + each;
        const Action sell_complex { SellPoolComplex { .room = { 1, 0 } } };
        REQUIRE(simulation::actions::apply(&p.world, &sell_complex));
        CHECK(p.pools.squares.empty());
        CHECK(p.pools.rooms.empty());
        CHECK(p.grid.at(3, 1).corners[0] == 4.0f);
        CHECK(*p.state.cash == before - units::Money { 500 } - back);
        CHECK(check(&p.world, SellPoolComplex { .room = { 1, 0 } }).error() == Refusal::Missing);
    }
}

TEST_CASE("a changing room takes on its complex's settings; one on a new complex numbers it anew")
{
    Park p;
    for (const Action& lay : { Action { Park::paving(1, 2) }, Action { Park::paving(4, 4) } })
        REQUIRE(simulation::actions::apply(&p.world, &lay));
    const auto put_room = [&](i32 col) {
        const Action put { PutPoolExtra { .symbol = "Room", .overlay = "Rooms", .at = { col, 0 }, .side = rct3::park::Side::kNextRow } };
        REQUIRE(simulation::actions::apply(&p.world, &put));
    };
    put_room(1);
    CHECK(p.pools.rooms[0].complex_number == 1);
    for (const Action& change : { Action { ChangePoolComplex { .room = { 1, 0 }, .edit = PoolEdit::Ticket, .value = 250 } }, Action { ChangePoolComplex { .room = { 1, 0 }, .edit = PoolEdit::Name, .text = "Lido" } } })
        REQUIRE(simulation::actions::apply(&p.world, &change));
    put_room(2); // On the same paving
    CHECK(p.pools.rooms[1].ticket == 250);
    CHECK(p.pools.rooms[1].complex_name == "Lido");
    CHECK(p.pools.rooms[1].complex_number == 1);
    put_room(4); // On paving of its own
    CHECK(p.pools.rooms[2].ticket == rct3::park::pools::kPoolTicket);
    CHECK(p.pools.rooms[2].complex_name.empty());
    CHECK(p.pools.rooms[2].complex_number == 2); // The park's second complex
}
