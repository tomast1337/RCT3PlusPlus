// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/demolish_refund.hpp"
#include "park/item_category.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/research.hpp"

#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <utility>

using namespace rct3;
using namespace rct3::simulation::actions;

namespace
{
    constexpr u64 kTree = 50; ///< A tree standing in the park, under the highest id yet

    /// A park of 4 by 1 flat tiles, owned but for the last, with a tree on the first and 1,000.00. The build lists
    /// hold a booth, a stall of one tile at 20.00 selling drinks at 1.50, a toilet, a facility of one tile at 30.00,
    /// and a swing, a ride placed whole of one tile at 50.00 with a door model.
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
            for (const char* symbol : { "tree", "booth", "toilet", "swing", "door" })
            {
                rct3::park::object::ObjectModel m;
                m.ground_height = false;
                m.levels = { { 100, { }, { } } };
                m.solid = { std::array<i32, 2> { 0, 4 } };
                const save::model::PlacedObject placed_object { .symbol = symbol, .overlay = "Kit" };
                models.emplace(rct3::park::object::model_key(&placed_object), m);
            }
            const save::model::PlacedObject swing_record { .symbol = "swing", .overlay = "Kit" };
            models.find(rct3::park::object::model_key(&swing_record))->second.price = 5'000;
            objects.push_back({ .id = kTree, .symbol = "tree", .overlay = "Kit", .owner_ref = kTree });
            const auto whole = [&](rct3::park::BuildKind kind, const char* symbol, i64 price) -> rct3::park::BuildItem& {
                rct3::park::BuildItem& i = build_items.emplace_back();
                i.kind = kind;
                i.symbol = symbol;
                i.overlay = "Kit";
                i.scenery = symbol;
                i.price = units::Money { price };
                i.width = i.length = 1;
                return i;
            };
            rct3::park::BuildItem& booth = whole(rct3::park::BuildKind::Shop, "booth", 2'000);
            booth.stall = true;
            booth.goods = { { .item = "Drink", .price = 150 } };
            whole(rct3::park::BuildKind::Shop, "toilet", 3'000);
            rct3::park::BuildItem& swing = whole(rct3::park::BuildKind::FlatRide, "swing", 5'000);
            swing.entrance = swing.exit = "door";
            swing.door_overlay = "Kit";
        }

        [[nodiscard]] static PlaceAttraction at(const char* item, i32 col)
        {
            return { .item = item, .overlay = "Kit", .col = col, .row = 0, .turn = { }, .height = 0, .flatten = rct3::park::ride::Flatten::Off };
        }
    };
} // namespace

TEST_CASE("a stall set down is a new attraction past every id, built closed, and paid for at its item's price")
{
    Park p;
    const Action action { Park::at("booth", 1) };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(p.state.cash == units::Money { 98'000 });
    REQUIRE(p.objects.size() == 2);
    CHECK(p.objects[1].id == kTree + 1);
    REQUIRE(p.rides.stalls.size() == 1);
    const save::model::Stall& stall = p.rides.stalls[0];
    CHECK(stall.base.id == kTree + 2);
    CHECK(stall.base.symbol == "booth:sta");
    CHECK(stall.base.state == save::model::AttractionState::Closed);
    CHECK(stall.base.spot->object == kTree + 1);
    REQUIRE(stall.items.size() == 1);
    CHECK(stall.items[0].kind_symbol == "Drink:cid");
    CHECK(p.unjoined_stalls.size() == 1);
    REQUIRE(p.changed.built_attractions.size() == 1);
    CHECK(p.changed.built_attractions[0].kind == BuiltAttraction::Kind::Stall);
    CHECK(p.changed.built_attractions[0].attraction == kTree + 2);
    CHECK(p.changed.built_attractions[0].cost == units::Money { 2'000 });

    SUBCASE("pulled down, it is marked and gives back what it is worth, its building gone")
    {
        const Action demolish_stall { DemolishAttraction { .attraction = kTree + 2, .stall = true } };
        REQUIRE(simulation::actions::apply(&p.world, &demolish_stall));
        CHECK(p.rides.stalls[0].base.demolished);
        CHECK(p.objects[1].hidden);
        REQUIRE(p.changed.demolished.size() == 1);
        CHECK(p.changed.demolished[0].objects == std::vector<u64> { kTree + 1 });
        CHECK(p.state.cash == units::Money { 98'000 } + rct3::park::demolish_refund(units::Money { 0 }, false));
        CHECK(check(&p.world, DemolishAttraction { .attraction = kTree + 7, .stall = true }).error() == Refusal::Missing);
    }
}

TEST_CASE("a stall does not sell an item the park has still to invent, and sells it once research invents it")
{
    Park p;
    p.build_items[0].goods.push_back({ .item = "Soda", .price = 120 });
    p.model.content.entries.push_back({ .kind = save::model::AssetKind::CarriedItem, .symbol = "Soda:cid", .available = true, .invented = false, .id = 7 });
    const Action first { Park::at("booth", 1) };
    REQUIRE(simulation::actions::apply(&p.world, &first));
    REQUIRE(p.rides.stalls.size() == 1);
    CHECK(std::ranges::none_of(p.rides.stalls[0].items, [](const save::model::StallItem& i) { return i.kind_symbol == "Soda:cid"; }));

    // Research has it under the shops, and invents it.
    const std::vector<simulation::ResearchItem> left = simulation::research_items(&p.model.content, p.build_items, { });
    REQUIRE(left.size() == 1);
    CHECK(left[0].id == 7);
    CHECK(left[0].area == simulation::ResearchArea::Shops);
    simulation::mark_invented(&p.model.content, { }, left[0].id);
    CHECK(simulation::research_items(&p.model.content, p.build_items, { }).empty());

    const Action second { Park::at("booth", 2) };
    REQUIRE(simulation::actions::apply(&p.world, &second));
    REQUIRE(p.rides.stalls.size() == 2);
    CHECK(std::ranges::any_of(p.rides.stalls[1].items, [](const save::model::StallItem& i) { return i.kind_symbol == "Soda:cid"; }));
}

TEST_CASE("an attraction needs its item, room, and the money")
{
    Park p;
    const auto place_attraction = Park::at("kiosk", 1);
    CHECK(check(&p.world, &place_attraction).error() == Refusal::Missing);
    const auto on_tree = Park::at("booth", 0);
    CHECK(check(&p.world, &on_tree).error() == Refusal::Forbidden); // The tree stands there
    const auto off_land = Park::at("booth", 3);
    CHECK(check(&p.world, &off_land).error() == Refusal::Forbidden); // Not the park's land
    p.state.cash = units::Money { 1'000 };
    const auto too_dear = Park::at("booth", 1);
    CHECK(check(&p.world, &too_dear).error() == Refusal::CannotAfford);
}

TEST_CASE("a facility is a special ride; a ride placed whole waits for its doors")
{
    Park p;
    const Action action { Park::at("toilet", 1) };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    const Action place_swing { Park::at("swing", 2) };
    REQUIRE(simulation::actions::apply(&p.world, &place_swing));
    REQUIRE(p.rides.rides.size() == 2);
    CHECK(p.rides.rides[0].kind == save::model::RideKind::Special);
    CHECK(p.rides.rides[0].base.symbol == "toilet:sat");
    const save::model::Ride& swing = p.rides.rides[1];
    CHECK(swing.kind == save::model::RideKind::Flat);
    CHECK(swing.base.id == kTree + 4);
    CHECK(swing.options.min_wait == 10);
    CHECK(p.state.cash == units::Money { 92'000 });

    SUBCASE("its entrance goes round it, on the park's land and clear of what stands there")
    {
        const PlaceRideDoor door { .ride = swing.base.id, .door = { .col = 1, .row = 0, .turn = { }, .height = 0 }, .exit = false, .station = 0 };
        CHECK(check(&p.world, &door).error() == Refusal::Forbidden); // The toilet stands there
        const PlaceRideDoor beyond { .ride = swing.base.id, .door = { .col = 3, .row = 0, .turn = { }, .height = 0 }, .exit = false, .station = 0 };
        CHECK(check(&p.world, &beyond).error() == Refusal::Forbidden);
        const PlaceRideDoor place_ride_door { .ride = 999 };
        CHECK(check(&p.world, &place_ride_door).error() == Refusal::Missing);
    }
    SUBCASE("pulled down, it gives back from its item's price")
    {
        const units::Money before = *p.state.cash;
        const Action demolish_swing { DemolishAttraction { .attraction = swing.base.id } };
        REQUIRE(simulation::actions::apply(&p.world, &demolish_swing));
        CHECK(*p.state.cash == before + rct3::park::demolish_refund(units::Money { 5'000 }, false));
        CHECK(p.changed.demolished[0].back == rct3::park::demolish_refund(units::Money { 5'000 }, false));
    }
}

TEST_CASE("a tracked ride begins with no track, past every id, and is built on stretch by stretch")
{
    Park p;
    p.build_items.push_back({ .symbol = "coaster", .overlay = "Kit", .kind = rct3::park::BuildKind::TrackedRide });
    const NewTrackedRide new_tracked_ride { .item = "flume", .overlay = "Kit" };
    CHECK(check(&p.world, &new_tracked_ride).error() == Refusal::Missing);
    const Action action { NewTrackedRide { .item = "coaster", .overlay = "Kit", .mode = save::model::OperatingMode::PoweredLaunch } };
    REQUIRE(simulation::actions::apply(&p.world, &action));
    REQUIRE(p.rides.rides.size() == 1);
    const save::model::Ride& ride = p.rides.rides[0];
    CHECK(ride.base.id == kTree + 1);
    CHECK(ride.base.symbol == "coaster:trr");
    CHECK(ride.kind == save::model::RideKind::Tracked);
    CHECK(ride.mode == save::model::OperatingMode::PoweredLaunch);
    CHECK(ride.base.state == save::model::AttractionState::Closed);
    REQUIRE(ride.track);
    CHECK(ride.track->segments.size() == 1);
    REQUIRE(p.changed.built_attractions.size() == 1);
    CHECK(p.changed.built_attractions[0].kind == BuiltAttraction::Kind::TrackedRide);

    // With no piece yet there is nothing to take away, and a piece of no catalogue read is refused.
    const RemoveTrackPiece remove_track_piece { .ride = ride.base.id };
    CHECK(check(&p.world, &remove_track_piece).error() == Refusal::NothingToDo);
    const LayTrackPiece lay_track_piece { .ride = ride.base.id, .laid = { .piece = "Straight" } };
    CHECK(check(&p.world, &lay_track_piece).error() == Refusal::Missing);
    const SetArmAngles set_arm_angles { .ride = ride.base.id, .piece = 5 };
    CHECK(check(&p.world, &set_arm_angles).error() == Refusal::Missing);

    const Action new_stretch { NewTrackStretch { .ride = ride.base.id } };
    REQUIRE(simulation::actions::apply(&p.world, &new_stretch));
    CHECK(ride.track->segments.size() == 2);
    CHECK(check(&p.world, NewTrackStretch { .ride = kTree }).error() == Refusal::Missing);
}

TEST_CASE("a click on the end of another open stretch carries building on there")
{
    Park p;
    save::model::Ride& ride = p.rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 60;
    save::model::Track& track = ride.track.emplace();
    for (const u64 id : { 70, 71, 72, 73, 74 })
        track.pieces.push_back({ .id = id });
    track.segments = { { .first_piece = 0, .piece_count = 2 }, { .first_piece = 2, .piece_count = 3 } };

    // Only the far end of a stretch before the last: not its first piece, nor the last stretch's end.
    for (const u64 id : { 70, 74 })
        CHECK(check(&p.world, BuildOnTrackEnd { .ride = 60, .piece = id }).error() == Refusal::NothingToDo);
    CHECK(check(&p.world, BuildOnTrackEnd { .ride = kTree, .piece = 71 }).error() == Refusal::Missing);
    const Action build_on { BuildOnTrackEnd { .ride = 60, .piece = 71 } };
    REQUIRE(simulation::actions::apply(&p.world, &build_on));
    CHECK(track.pieces.back().id == 71);
    CHECK(track.segments.back().piece_count == 2);
    CHECK(p.changed.track_changed == std::vector<save::model::ObjectId> { 60 });
}

TEST_CASE("a tracked ride's stations take platforms of its type, each a new object, hidden where its type has none")
{
    Park p;
    save::model::Ride& ride = p.rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 60;
    ride.platform_style = "Wood";
    ride.platform_type = "Plat";
    ride.track.emplace().segments.push_back({ .piece_count = 2 });
    for (const i32 col : { 4, 5 })
    {
        const u64 scenery = 60 + static_cast<u64>(col);
        ride.track->pieces.push_back({ .id = scenery + 10, .symbol = "Station:tks", .scenery = scenery, .tile_x = col, .tile_z = 2 });
        p.objects.push_back({ .id = scenery, .symbol = "Station:tks", .overlay = "Kit", .col = col, .row = 2, .owner_ref = scenery });
    }
    p.track_catalogues["Kit"].pieces.push_back({ .record = { .name = "Station", .flags = rct3::park::track::kPieceStation } });
    // Only the one platform kind stands at each end of the station; a type unread builds none.
    p.platform_names[platform_file("Wood", "Plat")] = { "Platstart", "Platend" };
    const save::model::RideIndex index { 0 };
    update_platforms(&p.world, index);
    REQUIRE(p.changed.replatformed_rides.size() == 1);
    std::vector<std::string> shown;
    for (const save::model::TrackPiece& piece : ride.track->pieces)
    {
        REQUIRE(piece.platform);
        const auto o = std::ranges::find_if(p.objects, [&](const save::model::PlacedObject& x) { return x.owner_ref == piece.platform->id && x.id != piece.platform->id; });
        REQUIRE(o != p.objects.end());
        CHECK(o->overlay == "Tracks/Platforms/Wood/Plat");
        CHECK_FALSE(o->hidden);
        shown.push_back(o->symbol);
    }
    CHECK(shown == std::vector<std::string> { "Platstart", "Platend" });
    // Built again as it is, nothing changes; a type with no platform for a station hides them.
    p.changed.replatformed_rides.clear();
    update_platforms(&p.world, index);
    CHECK(p.changed.replatformed_rides.empty());
    p.platform_names[platform_file("Wood", "Plat")] = { "Other" };
    update_platforms(&p.world, index);
    CHECK(p.changed.replatformed_rides.size() == 1);
    CHECK(std::ranges::count_if(p.objects, [](const save::model::PlacedObject& o) { return o.overlay == "Tracks/Platforms/Wood/Plat" && o.hidden; }) == 2);
    // There is no side to build on of a track never split.
    CHECK(check(&p.world, SetTrackSplit { .ride = 60 }).error() == Refusal::NothingToDo);
}

TEST_CASE("a track piece into ground that may not be cut is refused and leaves the park as it was")
{
    Park p;
    save::model::Ride& ride = p.rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 60;
    ride.track.emplace().segments.resize(1);
    p.track_catalogues["Kit"].pieces.push_back({ .record = { .name = "Straight", .cost = 500 } });
    const TrackPieceLaid laid { .piece = "Straight", .object = { .symbol = "Straight:tks", .overlay = "Kit", .col = 3, .row = 0, .base_height = 0 } };
    rct3::park::object::ObjectModel m;
    m.category = std::to_underlying(rct3::park::ItemCategory::TrackPiece);
    m.ground_height = false;
    m.levels = { { 100, { }, { } } };
    m.solid = { std::array<i32, 2> { 0, 2 } };
    p.models.emplace(rct3::park::object::model_key(&laid.object), m);
    p.grid.cells[3].corners.fill(3); // A hill on the tile the park does not own, the piece half in it
    const LayTrackPiece lay_track_piece { .ride = ride.base.id, .laid = laid };
    const Outcome piece_checked = check(&p.world, &lay_track_piece);
    CHECK((!piece_checked && piece_checked.error() == Refusal::Forbidden));
    const CompleteTrack complete_track { .ride = ride.base.id, .way = { laid } };
    const Outcome way_checked = check(&p.world, &complete_track);
    CHECK((!way_checked && way_checked.error() == Refusal::Forbidden));
    const units::Money cash = *p.state.cash;
    const Action action { lay_track_piece };
    (void)simulation::actions::apply(&p.world, &action);
    CHECK(ride.track->pieces.empty());
    CHECK(*p.state.cash == cash);
    CHECK(p.grid.cells[3].corners == std::array<f32, 4> { 3, 3, 3, 3 });
    // Owned, the same piece is laid and its ground cut.
    p.grid.cells[3].flags = static_cast<u8>(save::model::TileFlag::Owned);
    CHECK(check(&p.world, &lay_track_piece));
    REQUIRE(simulation::actions::apply(&p.world, &action));
    CHECK(ride.track->pieces.size() == 1);
    CHECK(p.grid.cells[3].corners[0] < 3);
}

TEST_CASE("a way or design whose later piece cuts the ground over an earlier one is refused whole")
{
    Park p;
    save::model::Ride& ride = p.rides.rides.emplace_back();
    ride.kind = save::model::RideKind::Tracked;
    ride.base.id = 60;
    ride.track.emplace().segments.resize(1);
    // A deep piece the ground covers, then one higher on the same tile whose cut would open the ground over it.
    p.track_catalogues["Kit"].pieces.push_back({ .record = { .name = "Deep", .cost = 500 } });
    p.track_catalogues["Kit"].pieces.push_back({ .record = { .name = "Shallow", .cost = 500 } });
    const TrackPieceLaid deep { .piece = "Deep", .object = { .symbol = "Deep:tks", .overlay = "Kit", .col = 3, .row = 0, .base_height = 0 } };
    const TrackPieceLaid shallow { .piece = "Shallow", .object = { .symbol = "Shallow:tks", .overlay = "Kit", .col = 3, .row = 0, .base_height = 0 } };
    for (const auto& [laid, solid] : { std::pair { &deep, std::array<i32, 2> { 0, 2 } }, std::pair { &shallow, std::array<i32, 2> { 2, 4 } } })
    {
        rct3::park::object::ObjectModel m;
        m.category = std::to_underlying(rct3::park::ItemCategory::TrackPiece);
        m.ground_height = false;
        m.levels = { { 100, { }, { } } };
        m.solid = { solid };
        p.models.emplace(rct3::park::object::model_key(&laid->object), m);
    }
    p.grid.cells[3].corners.fill(4);
    p.grid.cells[3].flags = static_cast<u8>(save::model::TileFlag::Owned);
    // Each alone may be laid.
    const CompleteTrack deep_alone { .ride = ride.base.id, .way = { deep } };
    const CompleteTrack shallow_alone { .ride = ride.base.id, .way = { shallow } };
    CHECK(check(&p.world, &deep_alone));
    CHECK(check(&p.world, &shallow_alone));
    const units::Money cash = *p.state.cash;
    for (const Action& action : { Action { CompleteTrack { .ride = ride.base.id, .way = { deep, shallow } } }, Action { LayDesign { .ride = ride.base.id, .pieces = { deep, shallow } } } })
    {
        const Outcome outcome = simulation::actions::apply(&p.world, &action);
        CHECK((!outcome && outcome.error() == Refusal::Forbidden));
        CHECK(ride.track->pieces.empty());
        CHECK(*p.state.cash == cash);
        CHECK(p.grid.cells[3].corners == std::array<f32, 4> { 4, 4, 4, 4 });
    }
}
