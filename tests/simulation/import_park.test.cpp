// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/import_park.hpp"

#include "core/empty.hpp"
#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/crowds.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_people.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/staff/work.hpp"
#include "simulation/stalls.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;

TEST_CASE("a show ride's go lasts as long as the tricks of its show")
{
    simulation::CycleRide ride { .start = { 3 }, .run = { 10 }, .stop = { 2 }, .loops = 4 };
    const save::model::RideShow show { .ride = 1, .tricks = { { .name = "a", .seconds = 5 }, { .name = "b", .seconds = 20 }, { .name = "c", .seconds = 7 } }, .order = { 1, 2, 1, 9 } }; // 9: no such trick
    simulation::stage_show(&ride, &show);
    CHECK(simulation::cycle_seconds(&ride) == 47);
    CHECK(ride.loops == 1);
}

TEST_CASE("a flat ride's timing is its starting, running and stopping animations, running as many times as set")
{
    const std::array<f32, 4> seconds { 0, 10, 20, 5 }; // Standing, starting, running, stopping
    const auto timing = simulation::flat_ride_timing(seconds, 16, 3);
    REQUIRE(timing);
    CHECK(timing->seats == 16);
    CHECK(timing->start == 10);
    CHECK(timing->run == 20);
    CHECK(timing->stop == 5);
    CHECK(timing->loops == 3);
    CHECK(simulation::flat_ride_timing(seconds, 16, 0)->loops == 1);                       // Runs at least once
    CHECK(simulation::flat_ride_timing(seconds, 0, 1) == std::nullopt);                    // Nowhere to sit
    CHECK(simulation::flat_ride_timing(std::array { 0.0f, 0.0f }, 16, 1) == std::nullopt); // Nothing that takes time
}

TEST_CASE("a ride without a starting, running and stopping cycle runs once for its longest animation")
{
    // A maze's standing animation alone takes time; a show lists two.
    const auto maze = simulation::flat_ride_timing(std::array { 10.0f, 0.0f, 0.0f, 0.0f }, 2, 3);
    REQUIRE(maze);
    CHECK(maze->start == 0);
    CHECK(maze->run == 10);
    CHECK(maze->stop == 0);
    CHECK(maze->loops == 1);
    CHECK(simulation::flat_ride_timing(std::array { 0.5f, 30.0f }, 24, 1)->run == 30);
}

TEST_CASE("a stall sells what its items are named, or their kinds are, or its own kind is when neither tells")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 4; ++c)
        world.paths.add({ c, 0, 0 });
    save::model::RideModel rides;
    const auto stall = [&](std::string symbol, std::string item, i32 col, std::string kind = { }) {
        save::model::Stall& s = rides.stalls.emplace_back();
        s.base.symbol = std::move(symbol);
        s.base.spot = save::model::PlacementSpot { .col = col, .row = 1 };
        s.items.push_back({ .kind_symbol = std::move(kind), .price = { 120 }, .name = std::move(item) });
    };
    stall("GenericStall:sta", "Cola", 0);
    stall("HotDogStall:sta", "%ME%", 1);
    stall("SouvenirStall:sta", "%ME%", 2);                // Neither: left out
    stall("GenericStall:sta", "%ME%", 3, "RootBeer:cid"); // A custom stall, told by its item's kind
    CHECK(simulation::import_stalls(&world, &rides) == 3);
    std::vector<simulation::Product> sold;
    for (const auto [e, shop, attraction] : world.registry.view<const simulation::Shop, const simulation::Attraction>().each())
    {
        sold.push_back(shop.product);
        CHECK(attraction.price.value == 120);
    }
    std::ranges::sort(sold);
    CHECK(sold == std::vector { simulation::Product::Drink, simulation::Product::Drink, simulation::Product::Food });
}

TEST_CASE("a stall's item is food or drink by what its kind feeds or quenches, whatever it is called")
{
    simulation::SimWorld world;
    world.paths.add({ 0, 0, 0 });
    world.paths.add({ 1, 0, 0 });
    const park::CarriedKinds kinds { .items = { { .symbol = "Nectar:cid", .effects = { 0, 0.3f, 0 } }, { .symbol = "Crumble:cid", .effects = { 0.2f, -0.1f, 0 } } } };
    save::model::RideModel rides;
    for (const auto& [kind, col] : { std::pair { "Nectar:cid", 0 }, std::pair { "Crumble:cid", 1 } })
    {
        save::model::Stall& s = rides.stalls.emplace_back();
        s.base.symbol = "Odd:sta";
        s.base.spot = save::model::PlacementSpot { .col = col, .row = 1 };
        s.items.push_back({ .kind_symbol = kind, .price = { 100 }, .name = "%ME%" });
    }
    REQUIRE(simulation::import_stalls(&world, &rides, &kinds) == 2);
    std::vector<simulation::Product> sold;
    for (const auto [_, shop] : world.registry.view<const simulation::Shop>().each())
        sold.push_back(shop.product);
    std::ranges::sort(sold);
    CHECK(sold == std::vector { simulation::Product::Drink, simulation::Product::Food });
}

TEST_CASE("a stall's food and drink is cold or hot by its name, and plain otherwise")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 3; ++c)
        world.paths.add({ c, 0, 0 });
    save::model::RideModel rides;
    for (const auto& [item, col] : { std::pair { "Ice Cream", 0 }, std::pair { "Hot Chocolate", 1 }, std::pair { "Steak", 2 }, std::pair { "Milk Shake", 3 } })
    {
        save::model::Stall& s = rides.stalls.emplace_back();
        s.base.spot = save::model::PlacementSpot { .col = col, .row = 1 };
        s.items.push_back({ .price = { 100 }, .name = item });
    }
    REQUIRE(simulation::import_stalls(&world, &rides) == 4);
    std::vector<simulation::Serve> served;
    for (const auto [_, shop] : world.registry.view<const simulation::Shop>().each())
        served.push_back(shop.serve);
    std::ranges::sort(served);
    CHECK(served == std::vector { simulation::Serve::Any, simulation::Serve::Cold, simulation::Serve::Cold, simulation::Serve::Hot });
}

TEST_CASE("a stall's ware takes the extras ticked on it or left to the guest, as much as the stall puts on, and their cost")
{
    simulation::SimWorld world;
    world.paths.add({ 0, 0, 0 });
    const park::CarriedKinds kinds {
        .items = { { .symbol = "Burger:cid", .extras = { "Ketchup:ced", "Cheese:ced", "Onion:ced" }, .effects = { 0.3f, -0.2f, 0 }, .cost = 50, .worth = { 200, 240, 170 } } },
        .extras = { { .symbol = "Ketchup:ced", .effects = { 0.1f, 0, 0 } }, { .symbol = "Cheese:ced", .effects = { 0.2f, -0.1f, 0 }, .cost = 4 }, { .symbol = "Onion:ced", .effects = { 0.4f, 0, 0 } } },
    };
    save::model::RideModel rides;
    save::model::Stall& s = rides.stalls.emplace_back();
    s.base.spot = save::model::PlacementSpot { .col = 0, .row = 1 };
    s.items.push_back({ .kind_symbol = "Burger:cid", .price = { 200 }, .name = "%ME%", .extras = 0b011 }); // Ketchup and cheese ticked
    s.extras = { { .kind_symbol = "ketchup:ced", .level = save::model::StallExtra::kNone }, { .kind_symbol = "Cheese:ced", .level = 4 }, { .kind_symbol = "Onion:ced", .level = save::model::StallExtra::kGuestChoice } };
    REQUIRE(simulation::import_stalls(&world, &rides, &kinds) == 1);
    const auto& menu = world.registry.get<simulation::Shop>(world.registry.view<simulation::Shop>().front()).menu;
    REQUIRE(menu.size() == 1);
    const simulation::Ware& w = menu.front();
    const auto& amount = simulation::kTuning.eating.extra_amounts;
    REQUIRE(w.effects.has_value());
    CHECK((*w.effects)[0] == 0.3f); // Its own, apart from its extras'
    CHECK((*w.effects)[1] == -0.2f);
    CHECK(w.extras == 3);
    CHECK(w.topped == 2); // Ketchup ticked but not offered; onion as the guest likes though not ticked
    CHECK(w.topping[0] == doctest::Approx(0.2f * amount[4] + 0.4f * amount[5]));
    CHECK(w.topping[1] == doctest::Approx(-0.1f * amount[4]));
    // The cheese costs the stall, and is worth that much more to guests.
    const i64 cheese = std::llround(4 * amount[4]);
    CHECK(w.cost.value == 50 + cheese);
    CHECK(w.worth[0].value == 200 + cheese);
    CHECK(w.worth[1].value == 240 + cheese);
    CHECK(w.worth[2].value == 170 + cheese);
    simulation::restock(&world, &s);
    CHECK(world.registry.get<simulation::Shop>(world.registry.view<simulation::Shop>().front()).menu.front().extras == 0); // Kinds unknown: no extras
}

TEST_CASE("a ride comes over with its queue line, from the entrance back to the paths, and its exit")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 2; ++c)
        world.paths.add({ c, 0, 0 });
    world.paths.add({ 4, 2, 0 });
    // Line 7 runs from (5, 0) by the entrance back to (3, 0) beside the path; line 8 is another ride's.
    for (i32 c = 3; c <= 5; ++c)
        world.paths.add({ c, 0, 0 }, true, std::nullopt, 7);
    world.paths.add({ 5, 1, 0 }, true, std::nullopt, 8);

    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Flat;
    ride.base.name = "Spinner";
    ride.base.symbol = "BumperBoats:ffr"; // Boats, which splash their riders
    ride.ticket_price = { 150 };
    ride.assessment = { .valid = true, .excitement = 5, .intensity = 2, .nausea = 12 };
    save::model::Station& station = ride.stations.emplace_back();
    station.entrance_spot = save::model::PlacementSpot { .col = 6, .row = 0, .direction = 2 }; // Its back to (5, 0)
    station.exit_spot = save::model::PlacementSpot { .col = 4, .row = 1, .direction = 3 };     // Its back to (4, 2)
    station.queue_line = 7;
    ride.options.min_wait = 10;
    const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 12, .run = 40 } };

    const auto added = simulation::import_rides(&world, &rides, timings);
    REQUIRE(added.size() == 1);
    const auto e = added[0];
    REQUIRE(world.registry.valid(e));
    const auto& cycle = world.registry.get<simulation::CycleRide>(e);
    CHECK(cycle.splash);
    const auto at = [&](i32 c, i32 r) { return *world.paths.find({ c, r, 0 }); };
    CHECK(cycle.line == std::vector { at(5, 0), at(4, 0), at(3, 0) });
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == at(3, 0));
    CHECK(cycle.exit == at(4, 2));
    CHECK(cycle.capacity == 12);
    CHECK(cycle.excitement.value == doctest::Approx(0.5f));
    CHECK(cycle.nausea.value == 1); // Ratings past 10 count as 10
    // A flat ride goes by the waits it holds, though the game offers no setting for them.
    REQUIRE(world.registry.all_of<simulation::Departure>(e));
    CHECK(world.registry.get<simulation::Departure>(e).min_wait == units::Seconds { 10 });
}

TEST_CASE("a ride's door joins only the path on the tile behind it, near its height")
{
    // Facings 0 to 3 put a door's back towards +col, -row, -col and +row.
    constexpr std::array<std::array<i32, 2>, 4> kBehind { { { 1, 0 }, { 0, -1 }, { -1, 0 }, { 0, 1 } } };
    for (u8 facing = 0; facing < 4; ++facing)
    {
        CAPTURE(facing);
        const auto [bc, br] = kBehind[facing];
        simulation::SimWorld world;
        world.paths.add({ 2 + bc, 2 + br, 0 });
        // Round the exit at (8, 8): paths on its other three sides, and one behind it three levels up.
        for (u8 side = 1; side < 4; ++side)
            world.paths.add({ 8 + kBehind[(facing + side) % 4][0], 8 + kBehind[(facing + side) % 4][1], 0 });
        world.paths.add({ 8 + bc, 8 + br, 3 });

        save::model::RideModel rides;
        save::model::Ride& ride = rides.rides.emplace_back();
        ride.kind = save::model::RideKind::Flat;
        ride.base.id = 5;
        save::model::Station& station = ride.stations.emplace_back();
        station.entrance_spot = save::model::PlacementSpot { .col = 2, .row = 2, .direction = facing };
        station.exit_spot = save::model::PlacementSpot { .col = 8, .row = 8, .direction = facing };
        const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 4, .run = 30 } };
        const auto e = simulation::import_rides(&world, &rides, timings).front();
        REQUIRE(world.registry.valid(e));
        CHECK(world.registry.get<simulation::Attraction>(e).entrance == *world.paths.find({ 2 + bc, 2 + br, 0 }));
        CHECK_FALSE(world.registry.get<simulation::CycleRide>(e).exit.has_value());

        // A path laid behind it a level up, as a ramp's middle may lie, joins it.
        const auto behind = world.paths.add({ 8 + bc, 8 + br, 1 });
        CHECK(simulation::relink_attractions(&world, &rides) == 1);
        CHECK(world.registry.get<simulation::CycleRide>(e).exit == behind);
    }
}

TEST_CASE("a stall joins only the path on the tile in front of it, near its height")
{
    // Its placement's turns 0 to 3 put a stall's front towards -row, -col, +row and +col, whatever the stall's own
    // facing says: some saves have that half a turn off.
    constexpr std::array<std::array<i32, 2>, 4> kFront { { { 0, -1 }, { -1, 0 }, { 0, 1 }, { 1, 0 } } };
    for (u8 facing = 0; facing < 4; ++facing)
    {
        CAPTURE(facing);
        const auto [fc, fr] = kFront[facing];
        simulation::SimWorld world;
        // Paths on its other three sides, and one in front three levels up.
        for (u8 side = 1; side < 4; ++side)
            world.paths.add({ 5 + kFront[(facing + side) % 4][0], 5 + kFront[(facing + side) % 4][1], 0 });
        world.paths.add({ 5 + fc, 5 + fr, 3 });
        save::model::RideModel rides;
        save::model::Stall& stall = rides.stalls.emplace_back();
        stall.base.id = 7;
        stall.base.facing = static_cast<u8>((facing + 2) % 4);
        stall.base.spot = save::model::PlacementSpot { .col = 5, .row = 5, .direction = facing };
        stall.items.push_back({ .price = { 100 }, .name = "Cola" });
        CHECK(simulation::import_stalls(&world, &rides) == 0);

        // A path laid in front a level up, as a ramp's middle may lie, joins it.
        const auto front = world.paths.add({ 5 + fc, 5 + fr, 1 });
        REQUIRE(simulation::import_stalls(&world, &rides) == 1);
        CHECK(world.registry.get<simulation::Attraction>(world.registry.view<simulation::Shop>().front()).entrance == front);
    }
}

TEST_CASE("a toilet or other facility joins a path on any side of it, near its height")
{
    for (const auto [dc, dr] : { std::pair { 1, 0 }, std::pair { 0, -1 }, std::pair { -1, 0 }, std::pair { 0, 1 } })
    {
        CAPTURE(dc);
        CAPTURE(dr);
        simulation::SimWorld world;
        world.paths.add({ 5 + dc, 5 + dr, 3 });
        world.paths.add({ 6, 6, 0 }); // Corner to corner: not beside it
        save::model::RideModel rides;
        save::model::Ride& toilet = rides.rides.emplace_back();
        toilet.kind = save::model::RideKind::Special;
        toilet.base.spot = save::model::PlacementSpot { .col = 5, .row = 5 };
        const auto kind_of = [](const save::model::Ride&) -> std::optional<u32> { return 11; };
        CHECK(simulation::import_facilities(&world, &rides, kind_of) == 0);
        world.paths.add({ 5 + dc, 5 + dr, 0 });
        CHECK(simulation::import_facilities(&world, &rides, kind_of) == 1);
        // Its guests stand on that path's side towards it.
        const auto& shop = world.registry.get<simulation::Shop>(world.registry.view<simulation::Shop>().front());
        CHECK(shop.counter == glm::vec2 { -dc, -dr });
    }
}

TEST_CASE("a facility follows the paths beside it as they change; one pulled down is left out")
{
    simulation::SimWorld world;
    const auto west = world.paths.add({ 4, 5, 0 });
    save::model::RideModel rides;
    save::model::Ride& toilet = rides.rides.emplace_back();
    toilet.kind = save::model::RideKind::Special;
    toilet.base.id = 9;
    toilet.base.spot = save::model::PlacementSpot { .col = 5, .row = 5 };
    const auto kind_of = [](const save::model::Ride&) -> std::optional<u32> { return 11; };
    REQUIRE(simulation::import_facilities(&world, &rides, kind_of) == 1);
    const auto e = world.registry.view<simulation::Shop>().front();
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == west);

    // Its path taken away and one laid on another side: it serves from that one. A corner path never counts.
    world.paths.remove(west);
    world.paths.add({ 6, 6, 0 });
    CHECK(simulation::relink_attractions(&world, &rides) == 0);
    const auto south = world.paths.add({ 5, 6, 0 });
    CHECK(simulation::relink_attractions(&world, &rides) == 1);
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == south);
    CHECK(world.registry.get<simulation::Shop>(e).counter == glm::vec2 { 0, -1 });

    rides.rides.front().base.demolished = true;
    CHECK(simulation::import_facilities(&world, &rides, kind_of) == 0);
}

TEST_CASE("a path laid to a busy ride's exit lets its riders out at once; its way in waits for the queue")
{
    simulation::SimWorld world;
    const auto in = world.paths.add({ 0, 1, 0 });
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Flat;
    ride.base.id = 6;
    save::model::Station& station = ride.stations.emplace_back();
    station.entrance_spot = save::model::PlacementSpot { .col = 1, .row = 1, .direction = 2 }; // Its back to (0, 1)
    station.exit_spot = save::model::PlacementSpot { .col = 3, .row = 1, .direction = 0 };     // Its back to (4, 1)
    const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 4, .run = 30 } };
    const auto e = simulation::import_rides(&world, &rides, timings).front();
    REQUIRE(world.registry.valid(e));
    auto& cycle = world.registry.get<simulation::CycleRide>(e);
    CHECK_FALSE(cycle.exit.has_value());

    // Someone queues; the path to the entrance is laid again and one is laid to the exit.
    cycle.queue.push_back(world.registry.create());
    world.paths.remove(in);
    const auto again = world.paths.add({ 0, 1, 0 });
    const auto out = world.paths.add({ 4, 1, 0 });
    CHECK(simulation::relink_attractions(&world, &rides) == 1);
    CHECK(cycle.exit == out);
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == in);

    cycle.queue.clear();
    CHECK(simulation::relink_attractions(&world, &rides) == 1);
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == again);
}

TEST_CASE("a tracked ride leaves the station as its saved operating settings say")
{
    save::model::OperatingOptions o;
    o.wait_for_load = 1;
    o.min_wait.emplace(10);
    o.max_wait = std::nullopt;
    const simulation::Departure d = simulation::departure_of(&o);
    CHECK(d.wait_for == simulation::LoadWait::ThreeQuarters);
    CHECK(d.min_wait->value == 10);
    CHECK_FALSE(d.max_wait);
    o.wait_for_load = 9;
    CHECK(simulation::departure_of(&o).wait_for == simulation::LoadWait::Any);
}

TEST_CASE("boats for hire carry their riders out and back, though their dock is no circuit")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 3; ++c)
        world.paths.add({ c, 0, 0 });
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.mode = save::model::OperatingMode::Boat;
    ride.seats.resize(8); // Four boats of two
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 4, .row = 0, .direction = 2 };
    const auto added = simulation::import_rides(&world, &rides, { });
    REQUIRE(world.registry.valid(added[0]));
    const auto& cycle = world.registry.get<simulation::CycleRide>(added[0]);
    CHECK(cycle.capacity == 8);
    CHECK(cycle.run.value == simulation::kTuning.boats.trip.value);
    CHECK_FALSE(world.registry.all_of<simulation::Trains>(added[0]));
}

TEST_CASE("a coaster tested with no path to its doors runs its train, and takes no riders the park had on it")
{
    simulation::SimWorld world;
    world.paths.add({ 0, 0, 0 });
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 7;
    ride.base.state = save::model::AttractionState::Testing;
    ride.seats.resize(4);
    ride.trains.emplace_back();
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 9, .row = 9 };
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 40, 70, 100 };
    circuit.height = { 0, 0, 15, 0, 0 };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Chain, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));
    CHECK_FALSE(world.registry.get<simulation::Attraction>(added[0]).entrance.has_value());
    CHECK(world.registry.get<simulation::Trains>(added[0]).trains.size() == 1);

    save::model::PeopleModel people;
    save::model::Guest& g = people.guests.emplace_back();
    g.in_park = true;
    g.person.id = 1;
    g.person.state = save::model::PersonState::OnRide;
    g.person.state_target.id = 7;
    const auto guests = simulation::import_guests(&world, &people);
    CHECK(simulation::board_saved_riders(&world, &people, guests, &rides, added) == 0);

    // Closed, it is left for the paths to reach, as before.
    ride.base.state = save::model::AttractionState::Closed;
    simulation::SimWorld other;
    other.paths.add({ 0, 0, 0 });
    CHECK(simulation::import_rides(&other, &rides, { }, coasters)[0] == entt::null);
}

TEST_CASE("a coaster with two stations tested before its doors are placed sets off from the first and stops at the other")
{
    simulation::SimWorld world;
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 8;
    ride.base.state = save::model::AttractionState::Testing;
    ride.seats.resize(4);
    ride.trains.emplace_back();
    ride.stations.emplace_back(); // No entrance yet
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 50, 60, 100 };
    circuit.height = { 0, 0, 0, 0, 0 };
    circuit.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 50, 0, 0 }, { 60, 0, 0 }, { 30, 0, 20 } };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    const auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));
    const simulation::Coaster& train = world.registry.get<simulation::Trains>(added[0]).trains.front();
    CHECK(train.start == doctest::Approx(10));
    CHECK(train.stops == std::vector<f32> { 50 });
    CHECK(world.registry.get<simulation::CycleRide>(added[0]).stops.size() == 1);
}

TEST_CASE("a coaster's second station running round the end of its track stops its trains where the track ends")
{
    simulation::SimWorld world;
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 10;
    ride.base.state = save::model::AttractionState::Testing;
    ride.seats.resize(4);
    ride.trains.emplace_back();
    ride.stations.emplace_back(); // No entrance yet
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 40, 60, 90 };
    circuit.height = { 0, 0, 0, 0, 0 };
    circuit.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 40, 0, 0 }, { 60, 0, 0 }, { 30, 0, 30 } };
    // The track's first piece is no station, its last is: that station runs on round the end to the first point.
    circuit.kinds = { simulation::Stretch::Plain, simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Station };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    const auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));
    const simulation::Coaster& train = world.registry.get<simulation::Trains>(added[0]).trains.front();
    CHECK(train.start == doctest::Approx(40));
    REQUIRE(train.stops.size() == 1);
    CHECK(train.stops[0] == doctest::Approx(circuit.length() - 40));
}

TEST_CASE("a transport ride's riders and queuers whose park kept no station get off at the end of their trip's leg on it")
{
    simulation::SimWorld world;
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 9;
    ride.base.state = save::model::AttractionState::Open;
    ride.seats.resize(4);
    ride.trains.emplace_back();
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 0, .row = 0 };
    ride.stations.emplace_back().exit_spot = save::model::PlacementSpot { .col = 5, .row = 0 };
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 50, 60, 100 };
    circuit.height = { 0, 0, 0, 0, 0 };
    circuit.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 50, 0, 0 }, { 60, 0, 0 }, { 30, 0, 20 } };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    const auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));

    // A rider and a queuer whose next leg is on it from the first station to the second; a rider whose next leg is
    // on another ride; a rider the park kept a station for, which wins over their leg.
    save::model::PeopleModel people;
    const std::array<std::pair<simulation::ErrandKind, save::model::ObjectId>, 4> trips { { { simulation::ErrandKind::Riding, 9 }, { simulation::ErrandKind::Queueing, 9 }, { simulation::ErrandKind::Riding, 77 }, { simulation::ErrandKind::Riding, 9 } } };
    for (const auto& [kind, on] : trips)
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = people.guests.size();
        g.person.transport_way_points = { { .target = { 77 }, .entry_index = 1, .exit_index = 0 }, { .target = { on }, .entry_index = 0, .exit_index = 1 } };
    }
    people.guests[3].get_off_at = 0;
    const auto guests = simulation::import_guests(&world, &people);
    auto& r = world.registry;
    for (usize k = 0; k < trips.size(); ++k)
        r.emplace_or_replace<simulation::Errand>(guests[k], simulation::Errand { .kind = trips[k].first, .target = added[0], .station = 0, .off = 0 });
    r.get<simulation::Errand>(guests[3]).off = 1;
    simulation::keep_saved_errands(&world, &people, guests);
    CHECK(r.get<simulation::Errand>(guests[0]).off == 1);
    CHECK(r.get<simulation::Errand>(guests[1]).off == 1);
    CHECK(r.get<simulation::Errand>(guests[2]).off == 0);
    CHECK(r.get<simulation::Errand>(guests[3]).off == 0);
}

TEST_CASE("a coaster's doors count where they stand, a path to them or not, a station with only an exit among them")
{
    simulation::SimWorld world;
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 9;
    ride.base.state = save::model::AttractionState::Open;
    ride.seats.resize(4);
    ride.trains.emplace_back();
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 0, .row = 0 };
    ride.stations.emplace_back().exit_spot = save::model::PlacementSpot { .col = 5, .row = 0 };
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 50, 60, 100 };
    circuit.height = { 0, 0, 0, 0, 0 };
    circuit.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 50, 0, 0 }, { 60, 0, 0 }, { 30, 0, 20 } };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    const auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));
    const auto& cycle = world.registry.get<simulation::CycleRide>(added[0]);
    CHECK(cycle.entrance_placed);
    CHECK_FALSE(cycle.exit_placed);
    REQUIRE(cycle.stops.size() == 1);
    CHECK(cycle.stops[0].saved == std::optional<usize> { 1 });
    CHECK_FALSE(cycle.stops[0].entrance_placed);
    CHECK(cycle.stops[0].exit_placed);
}

TEST_CASE("guests the park had queueing stand in its line in the order it listed them, those it did not behind")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 2; ++c)
        world.paths.add({ c, 0, 0 });
    for (i32 c = 3; c <= 5; ++c)
        world.paths.add({ c, 0, 0 }, true, std::nullopt, 7);
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Flat;
    save::model::Station& station = ride.stations.emplace_back();
    station.entrance_spot = save::model::PlacementSpot { .col = 6, .row = 0, .direction = 2 };
    station.queue_line = 7;
    station.queue = { 3, 1, 99 }; // Front first; 99 is no guest the park has
    const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 2, .run = 40 } };
    const auto added = simulation::import_rides(&world, &rides, timings);
    REQUIRE(world.registry.valid(added[0]));

    // Guest 1 stands at the back of the line, 2 (listed nowhere) at its front, 3 in its middle.
    save::model::PeopleModel people;
    for (const i32 col : { 3, 5, 4 })
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = people.guests.size();
        g.person.state = save::model::PersonState::Queueing;
        g.queued = units::Seconds { col == 4 ? 0.0f : static_cast<f32>(col * 10) };
        const glm::vec3 at = world.paths.centre(*world.paths.find({ col, 0, 0 }));
        g.person.position = { at.x, at.y, at.z };
    }
    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    auto& r = world.registry;
    const auto& cycle = r.get<simulation::CycleRide>(added[0]);
    REQUIRE(cycle.queue == std::vector { guests[1], guests[2], guests[0] }); // By where they stand
    CHECK(simulation::keep_saved_queue_order(&world, &people, guests, &rides, added) == 2);
    CHECK(cycle.queue == std::vector { guests[2], guests[0], guests[1] });
    for (usize k = 0; k < cycle.queue.size(); ++k)
        CHECK(r.get<simulation::Stride>(cycle.queue[k]).along.value == doctest::Approx(static_cast<f32>(k)));
    // Each keeps the wait the park gave them; the one in the middle had only just joined.
    CHECK(simulation::keep_saved_errands(&world, &people, guests) == 2);
    CHECK(r.get<simulation::Errand>(guests[0]).queued.value == 30.0f);
    CHECK(r.get<simulation::Errand>(guests[1]).queued.value == 50.0f);
    CHECK(r.get<simulation::Errand>(guests[2]).queued.value == 0.0f);
}

TEST_CASE("guests the park had on a ride are put back on it, as many as it seats")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 3; ++c)
        world.paths.add({ c, 0, 0 });
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Flat;
    ride.base.id = 42;
    ride.ride_state = 3; // Running
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 4, .row = 0, .direction = 2 };
    const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 2, .run = 40 } };
    const auto added = simulation::import_rides(&world, &rides, timings);
    REQUIRE(world.registry.valid(added[0]));

    // Three up in the air on the ride, far from any path, and one walking by on the path.
    save::model::PeopleModel people;
    for (i32 k = 0; k < 4; ++k)
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = static_cast<save::model::PeopleObjectId>(k + 1);
        g.person.state = k < 3 ? save::model::PersonState::OnRide : save::model::PersonState::Wandering;
        g.person.state_target.id = 42;
        g.person.position = k < 3 ? save::model::PeopleVec3 { 40, 12, 40 } : save::model::PeopleVec3 { 2, 0, 0 };
    }
    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    CHECK(simulation::board_saved_riders(&world, &people, guests, &rides, added) == 2);
    auto& r = world.registry;
    const auto& cycle = r.get<simulation::CycleRide>(added[0]);
    CHECK(cycle.riders == std::vector { guests[0], guests[1] });
    CHECK(cycle.phase == simulation::RidePhase::Running); // As the park kept it
    CHECK(r.get<simulation::Errand>(guests[0]).kind == simulation::ErrandKind::Riding);
    // No room for the third: they walk off from the ride; the one on the path walks on.
    CHECK(r.all_of<simulation::Stride>(guests[2]));
    CHECK(r.get<simulation::Errand>(guests[2]).kind != simulation::ErrandKind::Riding);
    CHECK(r.get<simulation::Errand>(guests[3]).kind != simulation::ErrandKind::Riding);
}

TEST_CASE("a flat ride goes on through its cycle from where the park kept it")
{
    const auto phase_of = [](i32 state, f32 seconds) {
        simulation::SimWorld world;
        world.paths.add({ 0, 0, 0 });
        save::model::RideModel rides;
        save::model::Ride& ride = rides.rides.emplace_back();
        ride.kind = save::model::RideKind::Flat;
        ride.ride_state = state;
        ride.state_time = { seconds };
        ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 1, .row = 0, .direction = 2 };
        const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 2, .start = 5, .run = 20, .stop = 4, .loops = 3 } };
        const auto added = simulation::import_rides(&world, &rides, timings);
        REQUIRE(world.registry.valid(added[0]));
        return world.registry.get<simulation::CycleRide>(added[0]);
    };
    const simulation::CycleRide loading = phase_of(0, 7);
    CHECK(loading.phase == simulation::RidePhase::Loading);
    CHECK(loading.loading.value == doctest::Approx(7));
    const simulation::CycleRide starting = phase_of(2, 3);
    CHECK(starting.phase == simulation::RidePhase::Starting);
    CHECK(starting.in_phase.value == doctest::Approx(3));
    CHECK(phase_of(1, 0).in_phase.value == doctest::Approx(5)); // Started: about to run
    const simulation::CycleRide running = phase_of(3, 45);
    CHECK(running.phase == simulation::RidePhase::Running);
    CHECK(running.loop == 2);
    CHECK(running.in_phase.value == doctest::Approx(5));
    CHECK(phase_of(3, 500).in_phase.value == doctest::Approx(20)); // Past its last loop, at its end
    const simulation::CycleRide stopping = phase_of(4, 2);
    CHECK(stopping.phase == simulation::RidePhase::Stopping);
    CHECK(stopping.in_phase.value == doctest::Approx(2));
}

TEST_CASE("a coaster's train the park kept loading goes on loading, and its lap under way is not measured whole")
{
    const auto import = [](save::model::TrainState state, f32 distance) {
        simulation::SimWorld world;
        world.paths.add({ 0, 0, 0 });
        save::model::RideModel rides;
        save::model::Ride& ride = rides.rides.emplace_back();
        ride.kind = save::model::RideKind::Tracked;
        ride.seats.resize(4);
        save::model::Train& train = ride.trains.emplace_back();
        train.state = state;
        train.state_time = { 25 };
        train.station = 0;
        train.distance = { distance };
        ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 1, .row = 0, .direction = 2 };
        simulation::Coaster circuit;
        circuit.distance = { 0, 10, 40, 70, 100 };
        circuit.height = { 0, 0, 0, 0, 0 };
        circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain };
        const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
        const auto added = simulation::import_rides(&world, &rides, { }, coasters);
        REQUIRE(world.registry.valid(added[0]));
        return std::pair { world.registry.get<simulation::CycleRide>(added[0]).loading.value, world.registry.get<simulation::Trains>(added[0]).leg_counts };
    };
    const auto [loading, counts] = import(save::model::TrainState::Waiting, 0);
    CHECK(loading == doctest::Approx(25));
    CHECK(counts); // Standing at the start, its next lap is whole
    const auto [running_loading, running_counts] = import(save::model::TrainState::Running, 40);
    CHECK(running_loading == 0);
    CHECK_FALSE(running_counts);
}

TEST_CASE("riders the park had on a coaster go back into the train they sat in")
{
    simulation::SimWorld world;
    for (i32 c = 0; c <= 3; ++c)
        world.paths.add({ c, 0, 0 });
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 7;
    ride.seats = { { .car = 0, .seat = 0, .train = 0 }, { .car = 0, .seat = 1, .train = 0 }, { .car = 0, .seat = 0, .train = 1 }, { .car = 0, .seat = 1, .train = 1 } };
    ride.trains.emplace_back().distance = { 40 }; // Out on the track
    ride.trains.emplace_back();                   // In the station
    ride.riders = { { .guest = 1, .seat = 2 } };
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 4, .row = 0, .direction = 2 };
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 40, 70, 100 };
    circuit.height = { 0, 0, 0, 0, 0 };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain };
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    const auto added = simulation::import_rides(&world, &rides, { }, coasters);
    REQUIRE(world.registry.valid(added[0]));

    save::model::PeopleModel people;
    for (i32 k = 0; k < 2; ++k)
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = static_cast<save::model::PeopleObjectId>(k + 1);
        g.person.state = save::model::PersonState::OnRide;
        g.person.state_target.id = 7;
    }
    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    CHECK(simulation::board_saved_riders(&world, &people, guests, &rides, added) == 2);
    const auto& fleet = world.registry.get<simulation::Trains>(added[0]);
    // The first sat in the train in the station; the second's seat is not known, so they ride the running one.
    CHECK(fleet.riders[1] == std::vector { guests[0] });
    CHECK(fleet.riders[0] == std::vector { guests[1] });
}

TEST_CASE("a coaster the park kept crashed has its cars flying on, burning or gone where it left them")
{
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 7;
    ride.base.state = save::model::AttractionState::Testing;
    ride.base.time_since_crash = units::Seconds { 3 };
    ride.seats.resize(4);
    save::model::Train& kept = ride.trains.emplace_back();
    kept.distance = { 40 };
    kept.cars.resize(3);
    kept.cars[0].crash = save::model::CarCrash::Flying;
    kept.cars[0].wreck = save::model::Car::Wreck { .position = { 30, 12, 6 }, .velocity = { 4, 1, 0 }, .spin = { 0, 2, 0 }, .left = { 5 }, .landings = 1 };
    kept.cars[1].crash = save::model::CarCrash::Burning;
    kept.cars[1].wreck = save::model::Car::Wreck { .position = { 26, 0, 7 }, .left = { 2 } };
    kept.cars[2].crash = save::model::CarCrash::Gone;
    ride.stations.emplace_back();
    simulation::Coaster circuit;
    circuit.distance = { 0, 10, 40, 70, 100 };
    circuit.height = { 0, 0, 15, 0, 0 };
    circuit.points = { { 0, 0, 0 }, { 10, 0, 0 }, { 40, 15, 0 }, { 70, 0, 0 }, { 30, 0, 20 } };
    circuit.kinds = { simulation::Stretch::Station, simulation::Stretch::Chain, simulation::Stretch::Plain, simulation::Stretch::Plain, simulation::Stretch::Plain };
    circuit.cars = 3;
    const std::array<std::optional<simulation::Coaster>, 1> coasters { circuit };
    for (const bool tumbling : { true, false })
    {
        simulation::SimWorld world;
        world.tumbling = tumbling;
        const auto added = simulation::import_rides(&world, &rides, { }, coasters);
        REQUIRE(world.registry.valid(added[0]));
        CHECK(world.registry.get<simulation::Trains>(added[0]).trains[0].crashed);
        const auto& wrecks = world.registry.get<simulation::Wrecks>(added[0]);
        CHECK(wrecks.since->value == doctest::Approx(3));
        REQUIRE(wrecks.trains.size() == 1);
        REQUIRE(wrecks.trains[0].size() == 3);
        const simulation::Wreck& flying = wrecks.trains[0][0];
        CHECK(flying.state == simulation::WreckState::Flying);
        CHECK(flying.at.x == doctest::Approx(30));
        CHECK(flying.at.y == doctest::Approx(12));
        CHECK(flying.velocity.x == doctest::Approx(4));
        CHECK(flying.landings == 1);
        CHECK(flying.flying.value == doctest::Approx(simulation::builtin_crash_tuning().flight_most.value - 5));
        if (flying.body)
            CHECK(physics::middle(&*flying.body).x == doctest::Approx(30));
        CHECK(wrecks.trains[0][1].state == simulation::WreckState::Burning);
        CHECK(wrecks.trains[0][1].burnt.value == doctest::Approx(simulation::builtin_crash_tuning().burns.value - 2));
        CHECK(wrecks.trains[0][2].state == simulation::WreckState::Gone);
    }
}

TEST_CASE("a guest saved off the paths or on a queue no ride owns walks from the nearest path")
{
    simulation::SimWorld world;
    const auto path = world.paths.add({ 0, 0, 0 });
    const auto queue = world.paths.add({ 1, 0, 0 }, true);
    save::model::PeopleModel people;
    for (const glm::vec3 at : { world.paths.centre(queue), glm::vec3(60, 0, 60) })
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = static_cast<save::model::PeopleObjectId>(people.guests.size());
        g.person.state = save::model::PersonState::Swimming;
        g.person.position = { at.x, at.y, at.z };
    }
    const auto guests = simulation::import_guests(&world, &people);
    CHECK(simulation::start_guests(&world) == 2);
    for (const entt::entity g : guests)
        CHECK(world.registry.get<simulation::Stride>(g).from == path);
}

TEST_CASE("saved litter, bins, benches, signs and staff come over onto the path tiles they stand on")
{
    simulation::SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 }); // Middle at x 10, z 6
    const glm::vec3 middle = world.paths.centre(tile);

    save::model::PeopleModel people;
    people.litter.push_back({ .position = { middle.x + 1, 0, middle.z }, .type = 2, .create_time = 100 });
    people.litter.push_back({ .position = { middle.x, 0, middle.z }, .state = save::model::LitterState::Carried });
    people.litter.push_back({ .position = { middle.x, 0, middle.z }, .type = save::model::kFirstDungType }); // The animals'
    people.litter.push_back({ .position = { 50, 0, 50 } });                                                  // Off the paths
    CHECK(simulation::import_litter(&world, &people, 124) == 1);
    const auto pieces = world.registry.view<simulation::Litter>();
    REQUIRE(pieces.size() == 1);
    const auto& piece = world.registry.get<simulation::Litter>(pieces.front());
    CHECK(piece.node == tile);
    CHECK(piece.kind == 2);
    CHECK(piece.age.value == doctest::Approx(24)); // A game hour of the calendar

    save::model::WorldModel w;
    for (u64 id = 1; id <= 4; ++id)
        w.objects.push_back({ .id = id, .col = id == 4 ? 9 : 2, .row = 1 });
    w.bins.push_back({ .object_ref = 1, .capacity = 0.4f, .contents = 0.03f });
    w.benches = { 2, 4 }; // The second stands off the paths
    w.signs.push_back({ .object_ref = 3 });
    CHECK(simulation::import_path_items(&world, w.objects, w.bins, w.benches, w.signs) == 3);
    const auto bins = world.registry.view<simulation::Bin>();
    REQUIRE(bins.size() == 1);
    CHECK(world.registry.get<simulation::Bin>(bins.front()).capacity == doctest::Approx(40));
    CHECK(world.registry.get<simulation::Bin>(bins.front()).contents == 3);
    for (const auto [_, item] : world.registry.view<simulation::PathItem>().each())
    {
        CHECK(item.node == tile);
        CHECK(item.object != 0); // So it goes when its object is taken away
    }
    save::model::PlacedObject gone { .id = 5, .col = 2, .row = 1 };
    gone.hidden = true;
    CHECK(simulation::add_path_item(&world, &gone, simulation::PathItemKind::Bench) == entt::null);

    people.staff.resize(4);
    people.staff[0].kind = save::model::StaffKind::Handyman;
    people.staff[0].person.position = { middle.x, 0, middle.z };
    people.staff[1].kind = save::model::StaffKind::SecurityGuard;
    people.staff[1].person.position = { middle.x, 0, middle.z };
    people.staff[2].person.position = { 50, 0, 50 };
    people.staff[3].kind = save::model::StaffKind::Vendor;
    people.staff[3].person.position = { 51, 0, 52 };
    people.staff[0].patrol = { .start_col = 2, .start_row = 1, .size_x = 1, .size_y = 2, .start_state = true, .runs = { 1, 1 } };
    people.staff[1].patrol = { .start_col = 2, .start_row = 1, .size_x = 1, .size_y = 2, .start_state = true, .runs = { 1, 5 } }; // Does not fit its box
    const auto staff = simulation::import_staff(&world, &people);
    REQUIRE(staff.size() == 4);
    // The saved patrol area comes over; one that does not decode is left out, the whole park theirs.
    CHECK(world.registry.get<simulation::staff::Patrol>(staff[0]).tiles == std::vector<glm::ivec2> { { 2, 1 } });
    CHECK_FALSE(world.registry.all_of<simulation::staff::Patrol>(staff[1]));
    CHECK_FALSE(world.registry.all_of<simulation::staff::Patrol>(staff[2]));
    // A vendor stays in their booth, off the paths.
    CHECK(world.registry.get<simulation::Staff>(staff[3]).role == simulation::StaffRole::Vendor);
    CHECK_FALSE(world.registry.all_of<simulation::Stride>(staff[3]));
    CHECK(world.registry.get<simulation::Pose>(staff[3]).position == glm::vec3 { 51, 0, 52 });
    CHECK(world.registry.get<simulation::Staff>(staff[0]).role == simulation::StaffRole::Handyman);
    CHECK(world.registry.get<simulation::Staff>(staff[1]).role == simulation::StaffRole::Guard);
    CHECK(world.registry.get<simulation::Stride>(staff[0]).to == tile);
    CHECK(world.registry.get<simulation::Stride>(staff[2]).to == tile); // Off the paths: from the nearest walkway
}

TEST_CASE("guests the park had on a bench, at a view, a water cannon or a show go back to it, with what they carried, their map and umbrella")
{
    simulation::SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 });
    const glm::vec3 middle = world.paths.centre(tile);
    auto& r = world.registry;
    save::model::WorldModel w;
    for (u64 id = 1; id <= 3; ++id)
        w.objects.push_back({ .id = id, .col = 2, .row = 1 });
    const entt::entity bench = simulation::add_path_item(&world, &w.objects[0], simulation::PathItemKind::Bench);
    const entt::entity view = simulation::add_path_item(&world, &w.objects[1], simulation::PathItemKind::PhotoSpot);
    const entt::entity cannon = simulation::add_path_item(&world, &w.objects[2], simulation::PathItemKind::WaterCannon);
    const std::array<save::model::UsePoint, 3> points { { { .id = 101, .object_ref = 1 }, { .id = 102, .object_ref = 2 }, { .id = 103, .object_ref = 3 } } };

    save::model::PeopleModel people;
    save::model::Staff& star = people.staff.emplace_back();
    star.kind = save::model::StaffKind::Entertainer;
    star.person.id = 500;
    star.person.position = { middle.x, 0, middle.z };
    // Seated, getting up, at the view, firing the cannon, watching the entertainer, and two walking by carrying
    // things: a drink half drunk with an empty in a pocket, and an empty in a pocket only.
    const std::array<std::pair<i32, save::model::PeopleObjectId>, 7> uses { { { 12, 101 }, { 12, 101 }, { 17, 102 }, { 17, 103 }, { 20, 500 }, { 4, 0 }, { 4, 0 } } };
    for (usize k = 0; k < uses.size(); ++k)
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = static_cast<save::model::PeopleObjectId>(k + 1);
        g.person.state = static_cast<save::model::PersonState>(uses[k].first);
        g.person.sub_state = k == 1 ? 3 : 1;
        g.person.state_target.id = uses[k].second;
        g.person.position = { middle.x + 1, 0, middle.z };
    }
    // The one seated kept the bench's second seat, the one getting up the same, taken by then: they take the first.
    people.guests[0].person.attraction_spot = 1;
    people.guests[1].person.attraction_spot = 1;
    people.guests[5].consuming_amount = 0.5f;
    people.carried_items.push_back({ .id = 900, .kind_symbol = "Cola:cid", .drink = 0.3f });
    people.carried_items.push_back({ .id = 901, .kind_symbol = "Cup:cid" });
    people.carried_items.push_back({ .id = 903, .kind_symbol = "Umbrella:cid" });
    people.holders.push_back({ .id = 800, .owner = { 6 }, .left_hand = { 900 }, .left_pocket = { 901 }, .umbrella = { 903 } });
    people.carried_items.push_back({ .id = 902, .kind_symbol = "Map:cid" });
    people.holders.push_back({ .id = 801, .owner = { 7 }, .left_hand = { 902 }, .right_pocket = { 901 } });
    rct3::park::CarriedKinds kinds;
    kinds.items.push_back({ .symbol = "Cup:cid", .empty = true });
    kinds.items.push_back({ .symbol = "Map:cid", .map = true });

    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    const auto staff = simulation::import_staff(&world, &people);
    CHECK(simulation::resume_saved_uses(&world, &people, guests, staff, points, &kinds) == 5);

    const auto& seated = r.get<simulation::Linger>(guests[0]);
    CHECK(seated.bench == bench);
    CHECK(seated.seat == 1);
    CHECK_FALSE(seated.rising);
    const auto& rising = r.get<simulation::Linger>(guests[1]);
    CHECK(rising.seat == 0);
    CHECK(rising.rising);
    CHECK(r.get<simulation::Linger>(guests[2]).bench == view);
    CHECK(r.get<simulation::Linger>(guests[3]).at == simulation::PathItemKind::WaterCannon);
    CHECK(r.get<simulation::Linger>(guests[3]).bench == cannon);
    CHECK(r.get<simulation::Watching>(guests[4]).star == staff[0]);
    CHECK_FALSE(r.get<simulation::Show>(staff[0]).moves.empty());

    const auto& drink = r.get<simulation::Carried>(guests[5]);
    CHECK_FALSE(drink.food);
    CHECK(drink.held);
    CHECK(drink.bites == simulation::kTuning.eating.bites / 2);
    CHECK(drink.pocketed == 1);
    const auto& pocket = r.get<simulation::Carried>(guests[6]);
    CHECK_FALSE(pocket.held);
    CHECK(pocket.pocketed == 1);
    CHECK(r.all_of<simulation::ParkMap>(guests[6]));
    CHECK_FALSE(r.all_of<simulation::ParkMap>(guests[5]));
    CHECK(r.all_of<simulation::Umbrella>(guests[5]));
    CHECK_FALSE(r.all_of<simulation::Umbrella>(guests[6]));
}

TEST_CASE("a guest the park had heading for a bin puts their empties in it, as many as fit")
{
    simulation::SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 });
    const glm::vec3 middle = world.paths.centre(tile);
    auto& r = world.registry;
    const save::model::PlacedObject placed { .id = 1, .col = 2, .row = 1 };
    const entt::entity bin = simulation::add_path_item(&world, &placed, simulation::PathItemKind::Bin);
    r.get<simulation::Bin>(bin) = { .capacity = 2, .contents = 1 };
    const std::array<save::model::UsePoint, 1> points { { { .id = 101, .object_ref = 1 } } };

    save::model::PeopleModel people;
    save::model::Guest& g = people.guests.emplace_back();
    g.in_park = true;
    g.person.id = 1;
    g.person.state = static_cast<save::model::PersonState>(save::model::GuestState::HeadingForBin);
    g.person.state_target.id = 101;
    g.person.position = { middle.x + 1, 0, middle.z };
    people.carried_items.push_back({ .id = 900, .kind_symbol = "Cup:cid" });
    people.holders.push_back({ .id = 800, .owner = { 1 }, .left_hand = { 900 }, .left_pocket = { 900 } });
    rct3::park::CarriedKinds kinds;
    kinds.items.push_back({ .symbol = "Cup:cid", .empty = true });

    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    CHECK(simulation::resume_saved_uses(&world, &people, guests, { }, points, &kinds) == 1);
    CHECK(r.get<simulation::Bin>(bin).contents == 2);
    // The bin is full with the one in hand; the pocketed one stays.
    const auto& left = r.get<simulation::Carried>(guests[0]);
    CHECK_FALSE(left.held);
    CHECK(left.pocketed == 1);
}

TEST_CASE("guests the park had watching a display watch on with what they had seen, or are let down")
{
    simulation::SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 });
    const glm::vec3 middle = world.paths.centre(tile);
    auto& r = world.registry;
    save::model::PeopleModel people;
    for (const u64 display : { 700, 999 })
    {
        save::model::Guest& g = people.guests.emplace_back();
        g.in_park = true;
        g.person.id = people.guests.size();
        // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): guest states reuse the person state field, past its named values
        g.person.state = static_cast<save::model::PersonState>(save::model::GuestState::WatchingFireworks);
        g.person.state_target.id = display;
        g.person.position = { middle.x, 0, middle.z };
        g.shots_seen = { 1, 4, 70000 };
    }
    const std::array<u64, 2> displays { 600, 700 };

    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    CHECK(simulation::resume_saved_uses(&world, &people, guests, { }, { }, &core::kEmpty<park::CarriedKinds>, displays) == 2);
    const auto& watching = r.get<simulation::FireworkWatcher>(guests[0]);
    CHECK(watching.display == 1);
    CHECK(watching.seen == std::array<u16, 3> { 1, 4, 0xffff });
    CHECK(r.get<simulation::Linger>(guests[0]).at == simulation::PathItemKind::Sight);
    // A display the park does not list plays for no one: its watcher is let down once the shows are looked at.
    CHECK(r.get<simulation::FireworkWatcher>(guests[1]).display == displays.size());
    simulation::watch_fireworks(&world);
    CHECK(r.get<simulation::FireworkWatcher>(guests[1]).let_down.has_value());
}

TEST_CASE("passport stamps, the gift and the park's passport rules come back from a saved park")
{
    simulation::SimWorld world;
    world.paths.add({ 2, 1, 0 });
    auto& r = world.registry;
    save::model::WorldModel w;
    w.objects.push_back({ .id = 1, .col = 2, .row = 1 });
    const entt::entity post = simulation::add_path_item(&world, &w.objects[0], simulation::PathItemKind::PassportPost);
    const std::array<save::model::UsePoint, 1> points { { { .id = 101, .object_ref = 1, .stamp_colour = 7 } } };

    save::model::PeopleModel people;
    save::model::Guest& g = people.guests.emplace_back();
    g.in_park = true;
    g.person.id = 1;
    g.got_gift = true;
    g.passport_stamps.push_back({ .colour = 7, .post = { 101 }, .x = 0.25f, .y = 0.5f });
    people.carried_items.push_back({ .id = 900, .kind_symbol = "Badge:cid" });
    people.passport = save::model::PassportRules { .gift = { 900 }, .stamps_for_gift = 4 };
    rct3::park::CarriedKinds kinds;
    kinds.items.push_back({ .symbol = "Badge:cid", .cost = 150 });

    const auto guests = simulation::import_guests(&world, &people);
    simulation::start_guests(&world);
    simulation::resume_saved_uses(&world, &people, guests, { }, points, &kinds);
    simulation::import_passport_rules(&world, &people, points, &kinds);

    CHECK(r.get<simulation::StampColour>(post).value == 7);
    const auto& passport = r.get<simulation::Passport>(guests[0]);
    CHECK(passport.gift);
    REQUIRE(passport.stamps.size() == 1);
    CHECK(passport.stamps[0].post == 1);
    CHECK(passport.stamps[0].colour == 7);
    CHECK(passport.stamps[0].at == glm::vec2 { 0.25f, 0.5f });
    const auto& rules = r.ctx().get<simulation::PassportRules>();
    CHECK(rules.stamps_for_gift == 4);
    CHECK(rules.gift == "Badge:cid");
    CHECK(rules.gift_cost == units::Money { 150 });
}

TEST_CASE("a park that keeps no passport gift gives its cheapest souvenir, and the gift can be changed")
{
    simulation::SimWorld world;
    rct3::park::CarriedKinds kinds;
    kinds.items.push_back({ .symbol = "Burger:cid", .effects = { 0.5f, 0, 0 }, .cost = 50 });
    kinds.items.push_back({ .symbol = "Map:cid", .cost = 10, .map = true });
    kinds.items.push_back({ .symbol = "Cup:cid", .cost = 5, .empty = true });
    kinds.items.push_back({ .symbol = "Hat:cid", .cost = 300, .worth = { 500, 500, 500 } });
    kinds.items.push_back({ .symbol = "Autograph:cid", .cost = 0 }); // Never sold
    kinds.items.push_back({ .symbol = "Badge:cid", .cost = 150, .worth = { 300, 300, 300 } });
    const auto gifts = simulation::passport_gifts(&kinds);
    REQUIRE(gifts.size() == 2);
    CHECK(gifts[0]->symbol == "Hat:cid");
    CHECK(gifts[1]->symbol == "Badge:cid");

    const save::model::PeopleModel people_model;
    simulation::import_passport_rules(&world, &people_model, { }, &kinds);
    auto& rules = world.registry.ctx().get<simulation::PassportRules>();
    CHECK(rules.stamps_for_gift == simulation::kTuning.surroundings.stamps_for_gift);
    CHECK(rules.gift == "Badge:cid");
    CHECK(rules.gift_cost == units::Money { 150 });
    simulation::set_passport_gift(&rules, "Hat:cid", &kinds);
    CHECK(rules.gift == "Hat:cid");
    CHECK(rules.gift_cost == units::Money { 300 });
}

TEST_CASE("a sight placed beside a path is used from it at once; a bench there is not")
{
    simulation::SimWorld world;
    const auto tile = world.paths.add({ 2, 1, 0 });
    const save::model::PlacedObject grass { .id = 1, .col = 3, .row = 1 }; // East of the path, on no path
    const entt::entity fire = simulation::add_path_item(&world, &grass, simulation::PathItemKind::Sight);
    REQUIRE(fire != entt::null);
    CHECK(world.registry.get<simulation::PathItem>(fire).node == tile);
    CHECK(simulation::add_path_item(&world, &grass, simulation::PathItemKind::Bench) == entt::null);
}

TEST_CASE("a seller hired with a placed stall stands in their booth, off the paths, paid as new staff are")
{
    simulation::SimWorld world;
    const entt::entity seller = simulation::add_vendor(&world, { 3, 1, 4 });
    const auto& staff = world.registry.get<simulation::Staff>(seller);
    CHECK(staff.role == simulation::StaffRole::Vendor);
    CHECK(staff.wage.value > 0);
    CHECK(world.registry.get<simulation::Pose>(seller).position == glm::vec3 { 3, 1, 4 });
    CHECK_FALSE(world.registry.all_of<simulation::Stride>(seller));
}

TEST_CASE("a saved lifeguard sits where the park left them, off the paths, unless their chair is gone")
{
    simulation::SimWorld world;
    (void)world.paths.add({ 2, 1, 0 });
    save::model::PeopleModel people;
    people.staff.resize(2);
    for (auto& s : people.staff)
    {
        s.kind = save::model::StaffKind::LifeGuard;
        s.person.position = { 30, 1, 40 };
    }
    people.staff[0].work = save::model::LifeGuardWork { .chair = { 7 }, .chair_been_set = true };
    people.staff[1].work = save::model::LifeGuardWork { };
    const auto staff = simulation::import_staff(&world, &people);
    REQUIRE(staff[0] != entt::null);
    CHECK(world.registry.get<simulation::Staff>(staff[0]).role == simulation::StaffRole::Other);
    CHECK_FALSE(world.registry.all_of<simulation::Stride>(staff[0]));
    CHECK(world.registry.get<simulation::Pose>(staff[0]).position == glm::vec3 { 30, 1, 40 });
    CHECK(staff[1] == entt::null);
}

TEST_CASE("a saved inspector goes on with the next task of their rounds, not back yet to the attractions they looked at lately")
{
    simulation::SimWorld world;
    (void)world.paths.add({ 2, 1, 0 });
    auto& r = world.registry;
    const entt::entity looked = r.create();
    r.emplace<simulation::Attraction>(looked, simulation::Attraction { .saved = 40 });
    const entt::entity other = r.create();
    r.emplace<simulation::Attraction>(other, simulation::Attraction { .saved = 41 });
    save::model::PeopleModel people;
    people.staff.resize(1);
    people.staff[0].kind = save::model::StaffKind::ParkInspector;
    // At their third task, looked lately at attraction 40 and at one since taken away.
    people.staff[0].work = save::model::InspectorWork { .task = 3, .task_gap = units::Seconds { 2 }, .evaluated = { { .id = 40 }, { .id = 99 } } };
    const auto staff = simulation::import_staff(&world, &people);
    REQUIRE(staff[0] != entt::null);
    const auto& rounds = r.get<simulation::staff::Rounds>(staff[0]);
    CHECK(rounds.task == 3); // The fourth task's bit
    CHECK(rounds.gap.value == 2);
    REQUIRE(rounds.seen.size() == 1);
    CHECK(rounds.seen[0].what == looked);
}

TEST_CASE("a lifeguard come with a placed chair sits in it, unpaid")
{
    simulation::SimWorld world;
    const entt::entity guard = simulation::add_lifeguard(&world, { 3, 1, 4 }, { 1.5f });
    const auto& staff = world.registry.get<simulation::Staff>(guard);
    CHECK(staff.role == simulation::StaffRole::Other);
    CHECK(staff.wage.value == 0);
    CHECK(world.registry.get<simulation::Pose>(guard).position == glm::vec3 { 3, 1, 4 });
    CHECK(world.registry.get<simulation::Pose>(guard).heading.value == 1.5f);
    CHECK_FALSE(world.registry.all_of<simulation::Stride>(guard));
}

TEST_CASE("paths laid and taken away come and go from the network; walkers and rides catch up")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 8;
    grid.height = 4;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(32);
    save::model::WorldModel model;
    model.terrain = grid;
    simulation::import_paths(&world, model.paths, &model.terrain);
    // A row of paths along row 0, and a ride whose entrance at (5, 1) has no path beside it yet.
    std::vector<save::model::PathTile> laid;
    for (i32 c = 0; c <= 3; ++c)
    {
        save::model::PathTile& p = laid.emplace_back();
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(c);
        p.id = static_cast<u64>(c + 1);
        CHECK(simulation::add_path(&world, &p, &grid).has_value());
    }
    save::model::RideModel rides;
    save::model::Ride& ride = rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Flat;
    ride.base.id = 42;
    ride.stations.emplace_back().entrance_spot = save::model::PlacementSpot { .col = 5, .row = 1, .direction = 1 }; // Its back to (5, 0)
    const std::array<std::optional<simulation::RideTiming>, 1> timings { simulation::RideTiming { .seats = 4, .run = 30 } };
    const auto at = [&](i32 c) { return *world.paths.find({ c, 0, 0 }); };
    // Imported while a stub path reaches the entrance, then the stub goes and a path is laid to it later.
    save::model::PathTile stub;
    stub.kind = save::model::PathKind::Ground;
    stub.col = 5;
    (void)simulation::add_path(&world, &stub, &grid);
    const auto e = simulation::import_rides(&world, &rides, timings).front();
    REQUIRE(world.registry.valid(e));
    simulation::remove_path(&world, &stub, &grid);
    save::model::PathTile& joining = laid.emplace_back();
    joining.kind = save::model::PathKind::Ground;
    joining.col = 4;
    (void)simulation::add_path(&world, &joining, &grid);
    save::model::PathTile& front = laid.emplace_back();
    front.kind = save::model::PathKind::Ground;
    front.col = 5;
    (void)simulation::add_path(&world, &front, &grid);
    CHECK(simulation::relink_attractions(&world, &rides) == 1);
    CHECK(world.registry.get<simulation::Attraction>(e).entrance == at(5));
    CHECK(simulation::relink_attractions(&world, &rides) == 0);

    // A guest walking from (1, 0) to (2, 0) on the way to (3, 0); then (2, 0) is taken away.
    auto& r = world.registry;
    const entt::entity walker = r.create();
    r.emplace<simulation::Pose>(walker, simulation::Pose { .position = world.paths.centre(at(1)) });
    r.emplace<simulation::Stride>(walker, simulation::Stride { .from = at(1), .to = at(2), .progress = { 0.5f }, .route = { at(3) } });
    r.emplace<simulation::Errand>(walker, simulation::Errand { .kind = simulation::ErrandKind::Heading, .target = e });
    const simulation::NodeId middle = at(2);
    const entt::entity litter = r.create();
    r.emplace<simulation::Litter>(litter, simulation::Litter { .node = middle });
    simulation::remove_path(&world, &laid[2], &grid);
    CHECK_FALSE(world.paths.find({ 2, 0, 0 }));
    const auto& stride = r.get<simulation::Stride>(walker);
    CHECK(stride.from == at(1));
    CHECK(stride.to == at(1));
    CHECK(stride.route.empty());
    CHECK(r.get<simulation::Errand>(walker).kind == simulation::ErrandKind::Wandering);
    CHECK_FALSE(r.valid(litter));
    CHECK_FALSE(world.paths.route(at(1), at(3)));
}

TEST_CASE("guests on a path taken away look round a while, then walk over to the nearest path")
{
    simulation::Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    const simulation::NodeId end = *park.world().paths.find({ 4, 0, 0 });
    const auto alone = park.guest({ 4, 0 });
    const std::vector<entt::entity> members { park.guest({ 4, 0 }), park.guest({ 4, 0 }) };
    const auto party = park.party(&members);
    r.get<simulation::Party>(party).gather = end;
    save::model::TerrainGrid grid;
    save::model::PathTile tile;
    tile.kind = save::model::PathKind::Ground;
    tile.col = 4;
    simulation::remove_path(&park.world(), &tile, &grid);
    CHECK_FALSE(r.get<simulation::Party>(party).gather);
    park.run_seconds(simulation::kTuning.walking.lost_wait.value / 2);
    CHECK_FALSE(r.all_of<simulation::Stride>(alone)); // Still looking round
    const auto back = [&](entt::entity g) { return r.all_of<simulation::Stride>(g) && !park.world().paths.nodes()[r.get<simulation::Stride>(g).from.value].removed; };
    CHECK(park.run_until([&] { return back(alone) && back(members[0]) && back(members[1]); }, simulation::kTuning.walking.lost_wait.value + 30));
}

TEST_CASE("paths on the ground and the people on them follow the ground when it moves")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 4;
    grid.height = 1;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(4);
    save::model::WorldModel model;
    model.terrain = grid;
    simulation::import_paths(&world, model.paths, &model.terrain);
    std::vector<save::model::PathTile> laid;
    for (i32 c = 0; c <= 2; ++c)
    {
        save::model::PathTile& p = laid.emplace_back();
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(c);
        (void)simulation::add_path(&world, &p, &grid);
    }
    const auto at = [&](i32 c, i32 level) { return *world.paths.find({ c, 0, level }); };
    auto& r = world.registry;
    // One guest stands on (1, 0), another reels already, a third rides and is left be.
    const auto guest = [&](simulation::NodeId on) {
        const entt::entity g = r.create();
        r.emplace<simulation::Visitor>(g);
        r.emplace<simulation::Pose>(g, simulation::Pose { .position = world.paths.centre(on) });
        r.emplace<simulation::Stride>(g, simulation::Stride { .from = on, .to = on });
        return g;
    };
    const entt::entity standing = guest(at(1, 0));
    const entt::entity reeling = guest(at(1, 0));
    r.emplace<simulation::Gesture>(reeling, simulation::GestureKind::Dizzy, units::Seconds { 0.5f });
    const entt::entity riding = guest(at(1, 0));
    r.emplace<simulation::Thrill>(riding);
    // A handyman on the path, and a keeper on the bare ground of (3, 0).
    const entt::entity handyman = r.create();
    r.emplace<simulation::Staff>(handyman);
    r.emplace<simulation::Pose>(handyman, simulation::Pose { .position = world.paths.centre(at(1, 0)) });
    r.emplace<simulation::Stride>(handyman, simulation::Stride { .from = at(1, 0), .to = at(1, 0) });
    const entt::entity keeper = r.create();
    r.emplace<simulation::KeeperDuty>(keeper);
    r.emplace<simulation::Pose>(keeper, simulation::Pose { .position = { 14.0f, 0.0f, 2.0f } });

    // The ground under all four tiles rises two units.
    const save::model::TerrainGrid was = grid;
    for (auto& cell : grid.cells)
        cell.corners = { 2.0f, 2.0f, 2.0f, 2.0f };
    simulation::follow_ground(&world, laid, &was, &grid, { 0, 0 }, { 3, 0 });
    CHECK_FALSE(world.paths.find({ 1, 0, 0 }));
    const simulation::NodeId raised = at(1, 2);
    CHECK(world.paths.nodes()[raised.value].height == doctest::Approx(2.0f));
    CHECK(world.paths.nodes()[raised.value].next[0] == at(2, 2));
    CHECK(world.paths.nodes()[raised.value].next[2] == at(0, 2));
    CHECK(r.get<simulation::Pose>(standing).position.y == doctest::Approx(2.0f));
    CHECK(r.get<simulation::Gesture>(standing).kind == simulation::GestureKind::Dizzy);
    CHECK(r.get<simulation::Gesture>(reeling).left.value == doctest::Approx(0.5f));
    CHECK(r.get<simulation::Pose>(riding).position.y == doctest::Approx(0.0f));
    CHECK_FALSE(r.all_of<simulation::Gesture>(riding));
    CHECK(r.get<simulation::Pose>(handyman).position.y == doctest::Approx(2.0f));
    CHECK_FALSE(r.all_of<simulation::Gesture>(handyman));
    CHECK(r.get<simulation::Pose>(keeper).position.y == doctest::Approx(2.0f));
}

TEST_CASE("people on foot whose ground the land tips too steep start sliding down it")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 3;
    grid.height = 1;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(3);
    save::model::WorldModel model;
    model.terrain = grid;
    simulation::import_paths(&world, model.paths, &model.terrain);
    std::vector<save::model::PathTile> laid;
    for (i32 c = 0; c <= 2; ++c)
    {
        save::model::PathTile& p = laid.emplace_back();
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(c);
        (void)simulation::add_path(&world, &p, &grid);
    }
    auto& r = world.registry;
    const auto person = [&](i32 col) {
        const simulation::NodeId on = *world.paths.find({ col, 0, 0 });
        const entt::entity g = r.create();
        r.emplace<simulation::Visitor>(g);
        r.emplace<simulation::Errand>(g);
        r.emplace<simulation::Pose>(g, simulation::Pose { .position = world.paths.centre(on) });
        r.emplace<simulation::Stride>(g, simulation::Stride { .from = on, .to = on });
        return g;
    };
    const entt::entity on_steep = person(1);
    const entt::entity on_gentle = person(2);
    const entt::entity seated = person(1);
    r.emplace<simulation::Linger>(seated);

    // Tile (1, 0) tips three units down along +x; (2, 0) half a unit.
    const save::model::TerrainGrid was = grid;
    grid.cells[1].corners = { 3.0f, 0.0f, 3.0f, 0.0f };
    grid.cells[2].corners = { 0.5f, 0.0f, 0.5f, 0.0f };
    simulation::follow_ground(&world, laid, &was, &grid, { 0, 0 }, { 2, 0 });
    REQUIRE(r.all_of<simulation::Dropped>(on_steep));
    CHECK(r.get<simulation::Dropped>(on_steep).sliding);
    CHECK_FALSE(r.all_of<simulation::Dropped>(on_gentle));
    CHECK_FALSE(r.all_of<simulation::Dropped>(seated));
}

TEST_CASE("walkers stand on a ramp's slope and on the ground's own tilt under a path")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 4;
    grid.height = 4;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(16);
    grid.cells[1].corners = { 0.0f, 0.0f, 1.0f, 1.0f }; // Tile (1, 0) rises towards higher rows
    save::model::WorldModel model;
    model.terrain = grid;
    simulation::import_paths(&world, model.paths, &model.terrain);
    save::model::PathTile ground;
    ground.kind = save::model::PathKind::Ground;
    ground.col = 1;
    const auto bank = simulation::add_path(&world, &ground, &grid);
    // A gentle ramp on tile (2, 1), from 2 at its low-column edge up to 3 at its high-column edge.
    save::model::PathTile ramp;
    ramp.kind = save::model::PathKind::Flying;
    ramp.col = 2;
    ramp.row = 1;
    ramp.direction = 1;
    ramp.elevation = save::model::PathElevation { .slope = 4, .quantised_height = 2 };
    const auto up = simulation::add_path(&world, &ramp, &grid);
    REQUIRE(bank.has_value());
    REQUIRE(up.has_value());
    CHECK(world.paths.surface(*bank, *bank, { 6.0f, 1.0f }) == doctest::Approx(0.25f));
    CHECK(world.paths.surface(*bank, *bank, { 6.0f, 3.0f }) == doctest::Approx(0.75f));
    CHECK(world.paths.surface(*up, *up, { 9.0f, 6.0f }) == doctest::Approx(2.25f));
    CHECK(world.paths.surface(*up, *up, { 11.0f, 5.0f }) == doctest::Approx(2.75f));
}

TEST_CASE("a queue joins the paths beside it only at its open ends, not along its railings")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 4;
    grid.height = 4;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(16);
    save::model::WorldModel model;
    model.terrain = grid;
    simulation::import_paths(&world, model.paths, &model.terrain);
    const auto lay = [&](u8 col, u8 row) {
        save::model::PathTile p;
        p.kind = save::model::PathKind::Ground;
        p.col = col;
        p.row = row;
        return simulation::add_path(&world, &p, &grid);
    };
    // A ground queue on (1, 1) running along the columns: its ends face (0, 1) and (2, 1).
    save::model::PathTile q;
    q.kind = save::model::PathKind::Queue;
    q.col = 1;
    q.row = 1;
    q.elevation = save::model::PathElevation { .slope = save::model::kSlopeOnGround };
    q.queue = save::model::PathQueueInfo { .start_direction = 0, .end_direction = 1 };
    const auto queue = simulation::add_path(&world, &q, &grid);
    const auto front = lay(0, 1);
    const auto beside = lay(1, 0);
    const auto& next = world.paths.nodes()[queue->value].next;
    CHECK(next[2] == front);          // Across its open end
    CHECK_FALSE(next[3].has_value()); // Across its railing
    CHECK_FALSE(world.paths.nodes()[beside->value].next[1].has_value());
}

TEST_CASE("rides whose stations stand side by side on one level are linked, others not")
{
    simulation::SimWorld world;
    auto& r = world.registry;
    const std::array<entt::entity, 4> rides { r.create(), r.create(), r.create(), r.create() };
    const save::model::TerrainGrid grid { .tile_size_x = 4, .tile_size_z = 4 };
    // A station two tiles long running along the rows, in column `col`, at height `up`.
    const auto station = [](f32 col, f32 up) {
        park::track::TrackCourse c;
        c.points = { { col * 4 + 2, up, 0 }, { col * 4 + 2, up, 8 }, { col * 4 + 2, up, 20 } };
        c.kinds = { park::track::CourseKind::Station, park::track::CourseKind::Plain, park::track::CourseKind::Plain };
        return std::optional(c);
    };
    const std::array courses { station(0, 0), station(1, 0), station(3, 0), station(1, 5) }; // Beside, apart, above
    simulation::link_stations(&world, rides, courses, &grid);
    REQUIRE(r.all_of<simulation::StationNeighbours>(rides[0]));
    CHECK(r.get<simulation::StationNeighbours>(rides[0]).rides == std::vector { rides[1] });
    CHECK(r.get<simulation::StationNeighbours>(rides[1]).rides == std::vector { rides[0] });
    CHECK_FALSE(r.all_of<simulation::StationNeighbours>(rides[2]));
    CHECK_FALSE(r.all_of<simulation::StationNeighbours>(rides[3]));
}

TEST_CASE("a no-entry sign bars the side its front faces; staff are kept off land not owned and the entrance")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 5;
    grid.height = 1;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(5);
    for (i32 c = 0; c < 4; ++c)
        grid.cells[static_cast<usize>(c)].flags = static_cast<u8>(save::model::TileFlag::Owned);
    for (i32 c = 0; c < 5; ++c)
    {
        save::model::PathTile p;
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(c);
        (void)simulation::add_path(&world, &p, &grid);
    }
    const auto at = [&](i32 c) { return *world.paths.find({ c, 0, 0 }); };
    CHECK(world.paths.nodes()[at(4).value].staff_kept_off); // Not the park's
    CHECK_FALSE(world.paths.nodes()[at(3).value].staff_kept_off);

    // An entrance two tiles across its own X, turned a quarter so they lie along the row: columns 2 and 3.
    const std::array<save::model::PlacedObject, 2> objects { save::model::PlacedObject { .id = 1, .col = 2, .row = 0, .rotation = 1 }, save::model::PlacedObject { .id = 2, .col = 1, .row = 0 } };
    REQUIRE(simulation::import_gate(&world, objects, [](const save::model::PlacedObject& o) { return o.id == 1 ? std::optional(std::array<i32, 2> { 1, 2 }) : std::nullopt; }) != entt::null);
    simulation::keep_staff_in(&world, &grid);
    CHECK(world.paths.nodes()[at(2).value].staff_kept_off);
    CHECK(world.paths.nodes()[at(3).value].staff_kept_off);
    CHECK_FALSE(world.paths.nodes()[at(1).value].staff_kept_off);

    // Unturned, a sign's front faces lower columns.
    const std::array<save::model::SignState, 1> signs { save::model::SignState { .object_ref = 2, .kind = 1 } };
    CHECK(simulation::import_path_items(&world, objects, { }, { }, signs) == 1);
    CHECK(world.paths.nodes()[at(1).value].no_entry == 1U << 2);
    CHECK_FALSE(world.paths.may_step(at(0), at(1), simulation::Walker::Guest));
    CHECK(world.paths.may_step(at(2), at(1), simulation::Walker::Guest));
}

TEST_CASE("the park's spawn points come over on the path tiles they stand on")
{
    simulation::SimWorld world;
    save::model::TerrainGrid grid;
    grid.width = 4;
    grid.height = 1;
    grid.tile_size_x = 4;
    grid.tile_size_z = 4;
    grid.cells.resize(4);
    for (i32 c = 0; c < 4; ++c)
    {
        save::model::PathTile p;
        p.kind = save::model::PathKind::Ground;
        p.col = static_cast<u8>(c);
        (void)simulation::add_path(&world, &p, &grid);
    }
    const std::array<save::model::PlacedObject, 3> objects { save::model::PlacedObject { .id = 1, .col = 0, .row = 0 }, save::model::PlacedObject { .id = 2, .symbol = "InjectionPoint", .col = 3, .row = 0, .hidden = true }, save::model::PlacedObject { .id = 3, .symbol = "InjectionPoint", .col = 3, .row = 5, .hidden = true } };
    REQUIRE(simulation::import_gate(&world, objects, [](const save::model::PlacedObject& o) { return o.id == 1 ? std::optional(std::array<i32, 2> { 1, 1 }) : std::nullopt; }) != entt::null);
    const auto spawns = world.registry.view<const simulation::GuestSpawn>();
    REQUIRE(spawns.size() == 1); // The one off the paths is left out
    CHECK(spawns.get<const simulation::GuestSpawn>(spawns.front()).node == *world.paths.find({ 3, 0, 0 }));
}

TEST_CASE("a reverse lift hill ride is pulled up its hill backwards, let go, and runs to the far end and home")
{
    // Along z: the hill's top 32 m up, a steep drop 30 m down to a 20 m station a metre at a time, 40 m level and a
    // spike 45 m up at the far end. The hill's top piece ends 5 m in.
    using enum park::track::CourseKind;
    park::track::TrackCourse course;
    course.points = { { 0, 32, 0 } };
    for (i32 k = 0; k <= 30; ++k)
        course.points.push_back({ 0, 30.0f - static_cast<f32>(k), 5.0f + static_cast<f32>(k) });
    course.kinds.assign(course.points.size(), Plain);
    course.kinds.back() = Station;
    course.points.insert(course.points.end(), { { 0, 0, 55 }, { 0, 0, 95 }, { 0, 45, 140 } });
    course.kinds.insert(course.kinds.end(), { Plain, Plain, Plain });
    course.distance = { 0 };
    for (usize i = 1; i < course.points.size(); ++i)
        course.distance.push_back(course.distance.back() + glm::distance(course.points[i - 1], course.points[i]));
    course.reverse_lift = course.distance[1];
    save::model::Ride ride;
    ride.mode = save::model::OperatingMode::ReverseCableLiftHill;
    ride.options.lift_speed = { 4 };
    const auto c = simulation::coaster_of(&course, &ride);
    REQUIRE(c);
    CHECK(c->shuttle == simulation::Shuttle::Back);
    CHECK(c->passes == 2);
    // The cable reaches up till the train's back is at the hill's top piece, no further.
    CHECK_FALSE(simulation::chain_at(&*c, course.distance[1] + c->train_length - 1));
    CHECK(simulation::chain_at(&*c, course.distance[1] + c->train_length + 2));
    simulation::Coaster train = *c;
    train.running = true;
    bool home = false;
    f32 highest = 0;
    for (i32 i = 0; i < 4000 && train.running; ++i)
    {
        home = simulation::drive(&train, 0.05f);
        highest = std::max(highest, simulation::track_point(&train, train.at - train.train_length).y);
    }
    CHECK(home);
    CHECK_FALSE(train.crashed);
    CHECK(highest > 29); // Its back was pulled up to the top
}

TEST_CASE("an elevator and an observation tower run their car up and down the tower at the ride's fixed speed")
{
    // A base 5 m tall, a station, and a shaft 40 m tall over it.
    using enum park::track::CourseKind;
    park::track::TrackCourse course;
    course.points = { { 0, 0, 0 }, { 0, 5, 0 }, { 0, 45, 0 } };
    course.distance = { 0, 5, 45 };
    course.kinds = { Station, Plain, Plain };
    course.closed = false;
    for (const auto mode : { save::model::OperatingMode::Shuttle, save::model::OperatingMode::UpAndDown })
    {
        save::model::Ride ride;
        ride.mode = mode;
        ride.options.fixed_speed = units::Pace { 3 };
        const auto c = simulation::coaster_of(&course, &ride);
        REQUIRE(c);
        CHECK(c->shuttle == simulation::Shuttle::UpAndDown);
        CHECK(c->start == 5);
        CHECK(c->fixed_speed == 3);
        simulation::Coaster train = *c;
        train.running = true;
        bool home = false;
        f32 highest = 0;
        for (i32 i = 0; i < 4000 && train.running; ++i)
        {
            home = simulation::drive(&train, 0.05f);
            highest = std::max(highest, train.at);
        }
        CHECK(home);
        CHECK(highest == doctest::Approx(45));
    }
}

TEST_CASE("a tower's car waits at the foot of its tower, its back where the track starts")
{
    using enum park::track::CourseKind;
    park::track::TrackCourse course;
    course.points = { { 0, 0, 0 }, { 0, 8, 0 }, { 0, 9, 0 } };
    course.distance = { 0, 8, 9 };
    course.kinds = { Station, Plain, Plain };
    course.closed = false;
    save::model::Ride ride;
    ride.mode = save::model::OperatingMode::UpAndDown;
    ride.trains.push_back({ .length = units::Distance { 5 } });
    const auto c = simulation::coaster_of(&course, &ride);
    REQUIRE(c);
    CHECK(c->start == 5); // Not the station piece's top, 8 m up
    CHECK(c->at == 5);
}

TEST_CASE("a shuttle along level track, as a tram's, runs no train yet")
{
    using enum park::track::CourseKind;
    park::track::TrackCourse course;
    course.points = { { 0, 0, 0 }, { 0, 0, 5 }, { 0, 0, 45 }, { 0, 0, 50 } };
    course.distance = { 0, 5, 45, 50 };
    course.kinds = { Station, Plain, Station, Plain };
    course.closed = false;
    save::model::Ride ride;
    ride.mode = save::model::OperatingMode::Shuttle;
    ride.options.fixed_speed = units::Pace { 3 };
    CHECK_FALSE(simulation::coaster_of(&course, &ride));
}

TEST_CASE("a train a park kept on a later lap of a ride of several circuits runs only the laps it has left")
{
    // A 100 m circuit gone round three times: a 10 m station, then 90 m level back home.
    simulation::Coaster coaster;
    coaster.distance = { 0, 10, 100 };
    coaster.height = { 0, 0, 0 };
    coaster.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain };
    coaster.station_speed = 2;
    coaster.train_length = 5;
    coaster.start = 10;
    coaster.at = 10;
    coaster.passes = 3;
    save::model::Ride ride;
    ride.trains.resize(4);
    for (save::model::Train& t : ride.trains)
    {
        t.distance = { 60 };
        t.speed = { 3 };
    }
    ride.trains[0].lap_count = 1;
    ride.trains[1].lap_count = 2;
    ride.trains[2].lap_count = 7;  // More than the ride runs now: its last lap
    ride.trains[3].lap_count = -4; // Broken: its first
    const simulation::Trains trains = trains_of(&coaster, &ride);
    REQUIRE(trains.trains.size() == 4);
    CHECK(trains.trains[0].passed == 1);
    CHECK(trains.trains[1].passed == 2);
    CHECK(trains.trains[2].passed == 2);
    CHECK(trains.trains[3].passed == 0);
    // On its last lap, it stops at the station once round.
    simulation::Coaster last = trains.trains[1];
    for (i32 t = 0; t < 2000 && last.running; ++t)
        simulation::drive(&last, 0.05f);
    CHECK_FALSE(last.running);
}

TEST_CASE("a train a park kept standing at another station is set off from it as one that stopped there is")
{
    // A 100 m circuit: a 10 m station, 20 m level, a second 10 m station, then 60 m level back home.
    simulation::Coaster coaster;
    coaster.distance = { 0, 10, 30, 40, 100 };
    coaster.height = { 0, 0, 0, 0, 0 };
    coaster.kinds = { simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Station, simulation::Stretch::Plain, simulation::Stretch::Plain };
    coaster.station_speed = 2;
    coaster.train_length = 5;
    coaster.start = 10;
    coaster.at = 10;
    coaster.stops = { 30 };
    save::model::Ride ride;
    ride.trains.resize(2);
    ride.trains[0].distance = { 40 };
    ride.trains[1].distance = { 25 };
    ride.trains[1].speed = { 3 };
    const simulation::Trains trains = trains_of(&coaster, &ride);
    REQUIRE(trains.trains.size() == 2);
    const simulation::Coaster& standing = trains.trains[0];
    CHECK_FALSE(standing.running);
    CHECK(standing.next_stop == 1);
    CHECK_FALSE(standing.launched);
    // Set off, the second station's tyres carry it away at their speed rather than leaving it to creep.
    simulation::Coaster off = standing;
    off.running = true;
    for (i32 t = 0; t < 40; ++t)
        simulation::drive(&off, 0.05f);
    CHECK(off.speed == doctest::Approx(coaster.station_speed));
    // One under way between the stations is past its launch.
    CHECK(trains.trains[1].running);
    CHECK(trains.trains[1].launched);
}
