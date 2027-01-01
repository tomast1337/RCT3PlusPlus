// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/components.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    constexpr save::model::ObjectId kRideId = 7;

    /// A park with one flat ride, run by the simulation and saved under kRideId.
    struct Park
    {
        simulation::Sandbox sandbox { };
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
        bool scenery_anywhere = false;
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
        World world { .sim = sandbox.world(),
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
                      .sandbox = scenery_anywhere,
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
        entt::entity ride = entt::null;

        Park()
        {
            sandbox.path({ 0, 0 }, { 5, 0 });
            ride = sandbox.flat_ride("Ride", { 5, 0 }, 200);
            sandbox.world().registry.get<simulation::Attraction>(ride).saved = kRideId;
            rides.rides.push_back({ .kind = save::model::RideKind::Flat, .base = { .id = kRideId, .name = "Ride" }, .ticket_price = { 200 } });
        }
    };
} // namespace

TEST_CASE("a ride's new ticket price is what its guests pay from then on")
{
    Park p;
    const Action action { ChangeRide { .ride = kRideId, .setting = RideSetting::TicketPrice, .value = 350 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.rides.rides.front().ticket_price == units::Money { 350 });
    CHECK(p.sandbox.world().registry.get<simulation::Attraction>(p.ride).price == units::Money { 350 });
}

TEST_CASE("a ride's waits turn off and on again")
{
    Park p;
    const Action action { ChangeRide { .ride = kRideId, .setting = RideSetting::MinWait, .value = 20 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.rides.rides.front().options.min_wait == 20);
    p.sandbox.world().registry.emplace_or_replace<simulation::Departure>(p.ride);
    const Action max_wait { ChangeRide { .ride = kRideId, .setting = RideSetting::MaxWait, .value = 30 } };
    REQUIRE(simulation::actions::apply(&p.world, &max_wait));
    CHECK(p.sandbox.world().registry.get<simulation::Departure>(p.ride).max_wait == units::Seconds { 30 });
    const Action no_min_wait { ChangeRide { .ride = kRideId, .setting = RideSetting::MinWait, .value = std::nullopt } };
    REQUIRE(simulation::actions::apply(&p.world, &no_min_wait));
    CHECK_FALSE(p.rides.rides.front().options.min_wait);
}

TEST_CASE("a ride's departure interval turns on with its seconds and off again")
{
    Park p;
    const Action every { ChangeRide { .ride = kRideId, .setting = RideSetting::DepartureInterval, .value = 15 } };
    REQUIRE(simulation::actions::apply(&p.world, &every));
    CHECK(p.rides.rides.front().options.departure_interval == 15);
    const Action off { ChangeRide { .ride = kRideId, .setting = RideSetting::DepartureInterval, .value = std::nullopt } };
    REQUIRE(simulation::actions::apply(&p.world, &off));
    CHECK_FALSE(p.rides.rides.front().options.departure_interval);
}

TEST_CASE("a ride's Low friction tick lowers the rolling friction its running trains feel, and untick raises it again")
{
    Park p;
    simulation::Trains fleet { };
    fleet.trains.resize(2);
    p.sandbox.world().registry.emplace<simulation::Trains>(p.ride, std::move(fleet));
    const auto felt = [&] { return p.sandbox.world().registry.get<simulation::Trains>(p.ride).trains.back().friction; };
    const Action low { ChangeRide { .ride = kRideId, .setting = RideSetting::LowFriction, .value = 1 } };
    REQUIRE(simulation::actions::apply(&p.world, &low));
    CHECK(p.rides.rides.front().options.low_friction);
    CHECK(felt() == doctest::Approx(save::model::kLowFriction));
    const Action back { ChangeRide { .ride = kRideId, .setting = RideSetting::LowFriction, .value = 0 } };
    REQUIRE(simulation::actions::apply(&p.world, &back));
    CHECK_FALSE(p.rides.rides.front().options.low_friction);
    CHECK(felt() == 1.0f);
}

TEST_CASE("a tracked ride's operating mode changes to one its kind allows, and only while it is not open")
{
    using enum save::model::OperatingMode;
    Park p;
    save::model::Ride& ride = p.rides.rides.front();
    ride.kind = save::model::RideKind::Tracked;
    p.track_rules.push_back({ .modes = 1u << std::to_underlying(ContinuousCircuit) | 1u << std::to_underlying(PoweredLaunch) });
    const Action launch { ChangeRide { .ride = kRideId, .setting = RideSetting::Mode, .value = std::to_underlying(PoweredLaunch) } };
    REQUIRE(simulation::actions::apply(&p.world, &launch));
    CHECK(ride.mode == PoweredLaunch);
    const Action shuttle { ChangeRide { .ride = kRideId, .setting = RideSetting::Mode, .value = std::to_underlying(Shuttle) } };
    CHECK(simulation::actions::apply(&p.world, &shuttle).error() == Refusal::Forbidden);
    const Action no_mode { ChangeRide { .ride = kRideId, .setting = RideSetting::Mode, .value = 16 } };
    CHECK(simulation::actions::apply(&p.world, &no_mode).error() == Refusal::Missing);
    ride.base.state = save::model::AttractionState::Open;
    const Action circuit { ChangeRide { .ride = kRideId, .setting = RideSetting::Mode, .value = std::to_underlying(ContinuousCircuit) } };
    CHECK(simulation::actions::apply(&p.world, &circuit).error() == Refusal::Forbidden);
    CHECK(ride.mode == PoweredLaunch);
}

TEST_CASE("a ride setting or name refused changes nothing")
{
    Park p;
    SUBCASE("a ride the park does not have")
    {
        const Action action { ChangeRide { .ride = kRideId + 1, .setting = RideSetting::TicketPrice, .value = 350 } };
        CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    }
    SUBCASE("a demolished ride")
    {
        p.rides.rides.front().base.demolished = true;
        const Action price_missing { ChangeRide { .ride = kRideId, .setting = RideSetting::TicketPrice, .value = 350 } };
        CHECK(simulation::actions::apply(&p.world, &price_missing).error() == Refusal::Missing);
    }
    SUBCASE("a blank name")
    {
        const Action blank_name { RenameAttraction { .attraction = kRideId, .name = "   " } };
        CHECK(simulation::actions::apply(&p.world, &blank_name).error() == Refusal::NothingToDo);
    }
    CHECK(p.rides.rides.front().ticket_price == units::Money { 200 });
    CHECK(p.rides.rides.front().base.name == "Ride");
    CHECK(p.sandbox.world().registry.get<simulation::Attraction>(p.ride).price == units::Money { 200 });
}

TEST_CASE("a stall synchronised passes a new price on to the stalls of its kind")
{
    Park p;
    for (save::model::ObjectId id : { 20, 21 })
        p.rides.stalls.push_back({ .base = { .id = id, .symbol = "Drinks:sta", .name = "Stall" }, .items = { { .kind_symbol = "Soda:cid", .price = { 100 } } }, .sync = true });
    const Action action { ChangeStall { .stall = 20, .edit = StallEdit::ItemPrice, .item = 0, .value = 150 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.rides.stalls[0].items[0].price == units::Money { 150 });
    CHECK(p.rides.stalls[1].items[0].price == units::Money { 150 });
    const Action stall_missing { ChangeStall { .stall = 20, .edit = StallEdit::ItemPrice, .item = 1, .value = 150 } };
    CHECK(simulation::actions::apply(&p.world, &stall_missing).error() == Refusal::Missing);
}

TEST_CASE("a stall left with nothing to sell closes")
{
    Park p;
    p.rides.stalls.push_back({ .base = { .id = 20, .name = "Stall", .state = save::model::AttractionState::Open }, .items = { { .kind_symbol = "Soda:cid", .price = { 100 } } } });
    const Action action { ChangeStall { .stall = 20, .edit = StallEdit::RemoveItem, .item = 0 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.rides.stalls[0].items.empty());
    CHECK(p.rides.stalls[0].base.state == save::model::AttractionState::Closed);
}

TEST_CASE("a stall with nothing to sell is not opened, and the player is told why")
{
    Park p;
    p.rides.stalls.push_back({ .base = { .id = 20, .name = "Stall" } });
    const Action action { SetAttractionState { .attraction = 20, .state = save::model::AttractionState::Open } };
    const Outcome refused = simulation::actions::apply(&p.world, &action);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Refusal::Forbidden);
    CHECK_FALSE(refused.error().told.empty());
    CHECK(p.rides.stalls[0].base.state == save::model::AttractionState::Closed);
    p.rides.stalls[0].items.push_back({ .kind_symbol = "Soda:cid", .price = { 100 } });
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.rides.stalls[0].base.state == save::model::AttractionState::Open);
}

TEST_CASE("a show ride's show keeps one trick at least")
{
    Park p;
    p.shows.push_back({ .ride = kRideId, .order = { 1, 2 } });
    const Action action { EditShow { .ride = kRideId, .place = 5, .trick = 3 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.shows[0].order == std::vector<u32> { 1, 2, 3 });
    const Action edit_show { EditShow { .ride = kRideId, .place = 0 } };
    REQUIRE(simulation::actions::apply(&p.world, &edit_show));
    REQUIRE(simulation::actions::apply(&p.world, &edit_show));
    CHECK(simulation::actions::apply(&p.world, &edit_show).error() == Refusal::Missing);
    CHECK(p.shows[0].order == std::vector<u32> { 3 });
}
