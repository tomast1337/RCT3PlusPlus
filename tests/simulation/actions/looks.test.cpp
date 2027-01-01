// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/actions/action.hpp"

#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    constexpr save::model::ObjectId kRideId = 7;
    constexpr u64 kRideBuilding = 100; ///< The ride's placement, which its parts hang from
    constexpr u64 kRidePart = 101;
    constexpr u64 kEntrance = 102;
    constexpr u64 kExit = 103;
    constexpr u64 kTree = 200; ///< Scenery of no attraction

    /// A park with one ride, its building, a part hanging from it and its doors, and a tree.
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
        std::vector<save::model::PlacedObject> objects { { .id = kRideBuilding, .owner_ref = kRideBuilding }, { .id = kRidePart, .owner_ref = kRideBuilding }, { .id = kEntrance, .symbol = "OldEntrance", .owner_ref = kEntrance }, { .id = kExit, .symbol = "OldExit", .owner_ref = kExit }, { .id = kTree, .owner_ref = kTree } };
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
            save::model::Ride& ride = rides.rides.emplace_back();
            ride.base = { .id = kRideId, .placement = kRideBuilding };
            ride.stations.push_back({ .entrance = kEntrance, .exit = kExit });
        }

        [[nodiscard]] const save::model::PlacedObject& object(u64 id) const
        {
            return *std::ranges::find(objects, id, &save::model::PlacedObject::id);
        }
    };
} // namespace

TEST_CASE("a prop painted takes the colour in that slot only, and is listed to be drawn again")
{
    Park p;
    const Action action { PaintObject { .object = kTree, .slot = 1, .colour = 9 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.object(kTree).colours == std::array { 0, 9, 0 });
    CHECK(p.changed.painted_objects == std::vector { kTree });
}

TEST_CASE("painting a prop the park has not, or a slot past its three, is refused")
{
    Park p;
    const Action action { PaintObject { .object = 999, .colour = 9 } };
    CHECK(simulation::actions::apply(&p.world, &action).error() == Refusal::Missing);
    const Action paint_tree { PaintObject { .object = kTree, .slot = 3, .colour = 9 } };
    CHECK(simulation::actions::apply(&p.world, &paint_tree).error() == Refusal::Missing);
    CHECK(p.changed.painted_objects.empty());
}

TEST_CASE("a billboard given a picture shows it, and is listed to be drawn again")
{
    Park p;
    const Action action { ShowAdvert { .object = kTree, .picture = "My Pictures\\logo.png" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.object(kTree).advert == save::model::kOwnAdvert);
    CHECK(p.adverts.pictures == std::vector<std::string> { "My Pictures\\logo.png" });
    CHECK(p.changed.painted_objects == std::vector { kTree });
}

TEST_CASE("a picture for a billboard the park has not, or with no name, is refused")
{
    Park p;
    const Action missing { ShowAdvert { .object = 999, .picture = "a.png" } };
    CHECK(simulation::actions::apply(&p.world, &missing).error() == Refusal::Missing);
    const Action unnamed { ShowAdvert { .object = kTree } };
    CHECK(simulation::actions::apply(&p.world, &unnamed).error() == Refusal::Missing);
    CHECK(p.adverts.pictures.empty());
}

TEST_CASE("an attraction painted paints every object of it and nothing else")
{
    Park p;
    const Action action { PaintAttraction { .attraction = kRideId, .slot = 2, .colour = 4 } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    for (const u64 id : { kRideBuilding, kRidePart, kEntrance, kExit })
        CHECK(p.object(id).colours[2] == 4);
    CHECK(p.object(kTree).colours[2] == 0);
    CHECK(p.changed.painted_objects == std::vector { kRideBuilding, kRidePart, kEntrance, kExit });
    const Action paint_missing { PaintAttraction { .attraction = 999, .colour = 4 } };
    CHECK(simulation::actions::apply(&p.world, &paint_missing).error() == Refusal::Missing);
}

TEST_CASE("a tracked ride's cars and tunnel lights are painted on the ride, apart from its objects")
{
    Park p;
    save::model::Ride& ride = p.rides.rides.front();
    ride.kind = save::model::RideKind::Flat;
    const Action cars { PaintAttraction { .attraction = kRideId, .slot = 1, .colour = 5, .part = AttractionPart::Cars } };
    CHECK(simulation::actions::apply(&p.world, &cars).error() == Refusal::Missing); // Not a tracked ride
    ride.kind = save::model::RideKind::Tracked;
    REQUIRE(simulation::actions::apply(&p.world, &cars));
    CHECK(ride.car_colours == save::model::RideColours { 0, 5, 0 });
    CHECK(p.changed.painted_cars == std::vector { kRideId });
    CHECK(p.object(kRideBuilding).colours[1] == 0);
    const Action lights { PaintAttraction { .attraction = kRideId, .colour = 7, .part = AttractionPart::TunnelLights } };
    CHECK(simulation::actions::apply(&p.world, &lights).error() == Refusal::Missing); // No track yet
    ride.track.emplace();
    REQUIRE(simulation::actions::apply(&p.world, &lights));
    CHECK(ride.track->tunnel_light == 7);
    const Action second_light { PaintAttraction { .attraction = kRideId, .slot = 1, .colour = 7, .part = AttractionPart::TunnelLights } };
    CHECK(simulation::actions::apply(&p.world, &second_light).error() == Refusal::Missing);
    CHECK(p.changed.painted_objects.empty());
}

TEST_CASE("a ride's new fence is saved with its colours, and the ride listed for its fence and queues to be built again")
{
    Park p;
    const Action action { SetRideFence { .ride = kRideId, .symbol = "Fence", .overlay = "Theme", .colours = { 1, 2, 3 } } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const save::model::Ride& ride = p.rides.rides.front();
    CHECK(ride.fence_symbol == "Fence");
    CHECK(ride.fence_overlay == "Theme");
    CHECK(ride.fence_colours == save::model::RideColours { 1, 2, 3 });
    CHECK(p.changed.fenced_rides == std::vector { kRideId });
    const Action fence_missing { SetRideFence { .ride = 999 } };
    CHECK(simulation::actions::apply(&p.world, &fence_missing).error() == Refusal::Missing);
}

TEST_CASE("a ride's exits shown as another item leave its entrances as they were")
{
    Park p;
    const Action action { SetRideDoors { .ride = kRideId, .exits = true, .symbol = "NewExit", .overlay = "Theme" } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.object(kExit).symbol == "NewExit");
    CHECK(p.object(kExit).overlay == "Theme");
    CHECK(p.object(kEntrance).symbol == "OldEntrance");
    CHECK(p.changed.redoored_rides == std::vector { kRideId });
    const Action doors_missing { SetRideDoors { .ride = kRideId } };
    CHECK(simulation::actions::apply(&p.world, &doors_missing).error() == Refusal::Missing);
}
