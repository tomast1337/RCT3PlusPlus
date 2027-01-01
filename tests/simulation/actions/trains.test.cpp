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
    constexpr save::model::RideIndex kRide { 0 };

    /// A closed course of ten pieces 10 m long along x, its first a station.
    rct3::park::track::TrackCourse loop()
    {
        rct3::park::track::TrackCourse c;
        for (i32 i = 0; i <= 10; ++i)
        {
            c.points.push_back({ static_cast<f32>(i) * 10, 0, 0 });
            c.distance.push_back(static_cast<f32>(i) * 10);
            c.kinds.push_back(i == 0 ? rct3::park::track::CourseKind::Station : rct3::park::track::CourseKind::Plain);
        }
        c.closed = true;
        return c;
    }

    /// An invented kind of train named `name`: a seatless front car 3 m long and middle cars 2 m long with four seats.
    simulation::TrainKind invented_kind(std::string name, i32 usual_cars)
    {
        simulation::TrainKind kind { .name = name, .overlay_path = std::format("Cars/{}", name), .platform = std::format("{}Platform", name), .fewest_cars = 1, .most_cars = 6, .usual_cars = usual_cars };
        kind.designs[0] = simulation::CarTraits { .fit = rct3::park::object::CarFit { .length = 3 } };
        kind.designs[2] = simulation::CarTraits { .fit = rct3::park::object::CarFit { .length = 2 }, .seats = 4 };
        return kind;
    }

    /// A park with one tracked ride, saved under kRideId, running one train of the kind "Invented" round a loop.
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
        std::vector<rct3::park::track::TrackRules> track_rules { 1 };
        std::vector<std::optional<rct3::park::track::TrackCourse>> courses { loop() };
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
            rides.rides.push_back({ .kind = save::model::RideKind::Tracked, .base = { .id = kRideId, .name = "Coaster" }, .trains = { { .symbol = "Invented:rit", .overlay_path = "Cars/Invented" } } });
            train_kinds[kRide] = invented_kind("Invented", 4);
            auto& r = sandbox.world().registry;
            ride = r.create();
            r.emplace<simulation::Attraction>(ride, simulation::Attraction { .kind = simulation::AttractionKind::Ride, .saved = kRideId });
            r.emplace<simulation::Trains>(ride, simulation::Trains { .trains = { simulation::Coaster { } }, .riders = { { } } });
            r.emplace<simulation::CycleRide>(ride);
        }
    };
} // namespace

TEST_CASE("a ride given more trains runs as many as its course takes, each with the cars its station takes")
{
    Park p;
    const Action action { SetTrains { .ride = kRideId, .trains = 3, .cars = 6 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const save::model::Ride& ride = p.rides.rides.front();
    // Four cars (3 + 2 + 2 + 2) fill 9 of the 10 m station.
    CHECK(ride.cars_per_train == 4);
    CHECK(ride.train_count == 3);
    CHECK(ride.trains.size() == 3);
    CHECK(p.car_fits.at(kRide).size() == 4);
    // The park runs them, its seats shared among them.
    const auto& r = p.sandbox.world().registry;
    CHECK(r.get<simulation::Trains>(p.ride).trains.size() == 3);
    CHECK(r.get<simulation::CycleRide>(p.ride).capacity == 3 * 4);
    CHECK(p.changed.retrained_rides == std::vector { kRideId });
    CHECK(p.changed.rekinded_rides.empty());

    SUBCASE("below one car, as many as its kind usually has")
    {
        const Action one_train { SetTrains { .ride = kRideId, .trains = 1, .cars = 0 } };
        REQUIRE(simulation::actions::apply(&p.world, &one_train));
        CHECK(ride.cars_per_train == 4);
        CHECK(ride.train_count == 1);
    }
}

TEST_CASE("a ride given another kind of train runs one of it, as long as that kind usually is, on its platforms")
{
    Park p;
    p.train_kinds[kRide] = invented_kind("Other", 2);
    const Action action { SetCarKind { .ride = kRideId, .train = "Other" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const save::model::Ride& ride = p.rides.rides.front();
    REQUIRE(ride.trains.size() == 1);
    CHECK(ride.trains.front().symbol == "Other:rit");
    CHECK(ride.trains.front().overlay_path == "Cars/Other");
    CHECK(ride.platform_type == "OtherPlatform");
    CHECK(ride.cars_per_train == 2);
    CHECK(p.changed.retrained_rides == std::vector { kRideId });
    CHECK(p.changed.rekinded_rides == std::vector { kRideId });
}

TEST_CASE("trains are not changed while riders are aboard, nor to a kind not loaded for the ride")
{
    Park p;
    const save::model::Ride before = p.rides.rides.front();
    SUBCASE("riders aboard")
    {
        p.sandbox.world().registry.get<simulation::Trains>(p.ride).riders.front().push_back(p.sandbox.world().registry.create());
        const Action action { SetTrains { .ride = kRideId, .trains = 2, .cars = 3 } };
        CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Forbidden);
        const Action invented_cars { SetCarKind { .ride = kRideId, .train = "Invented" } };
        CHECK(simulation::actions::apply(&p.world, &invented_cars).error() == Refusal::Forbidden);
    }
    SUBCASE("a kind other than the one loaded")
    {
        const Action other_cars { SetCarKind { .ride = kRideId, .train = "Other" } };
        CHECK(simulation::actions::apply(&p.world, &other_cars).error() == Refusal::Missing);
        p.train_kinds[kRide] = invented_kind("Other", 2);
        const Action more_trains { SetTrains { .ride = kRideId, .trains = 2, .cars = 3 } };
        CHECK(simulation::actions::apply(&p.world, &more_trains).error() == Refusal::Missing);
    }
    SUBCASE("a ride the park does not have")
    {
        const Action trains_missing { SetTrains { .ride = kRideId + 1, .trains = 2, .cars = 3 } };
        CHECK(simulation::actions::apply(&p.world, &trains_missing).error() == Refusal::Missing);
    }
    CHECK(p.rides.rides.front().trains.size() == before.trains.size());
    CHECK(p.rides.rides.front().trains.front().symbol == before.trains.front().symbol);
    CHECK_FALSE(p.rides.rides.front().train_count);
    CHECK(p.changed.retrained_rides.empty());
}
