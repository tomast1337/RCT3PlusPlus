// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ride_events.hpp"

#include "core/types.hpp"
#include "save/model/raw_parts.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <optional>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A closed level track 100 m round of four pieces, 1 to 4.
    Coaster small_round()
    {
        Coaster train;
        for (i32 i = 0; i <= 100; ++i)
            train.distance.push_back(static_cast<f32>(i));
        train.closed = true;
        train.piece_starts = { 0, 25, 50, 75 };
        train.piece_ids = { 1, 2, 3, 4 };
        return train;
    }

    i64 remarks(const entt::registry* r, entt::entity guest, ThoughtKind kind)
    {
        const auto* thoughts = r->try_get<Thoughts>(guest);
        return thoughts == nullptr ? 0 : std::ranges::count(thoughts->recent, kind, &Thought::kind);
    }
} // namespace

TEST_CASE("a train's front reaches a point once a lap, over the track's end too, and never going backwards")
{
    Coaster train = small_round();
    const f32 length = train.length();
    train.was_at = 20;
    train.at = 26;
    CHECK(front_reached(&train, 25));
    CHECK(front_reached(&train, 26));
    CHECK(!front_reached(&train, 20)); // It was there already
    CHECK(!front_reached(&train, 27));
    train.was_at = length - 2;
    train.at = 3;
    CHECK(front_reached(&train, 0));
    CHECK(front_reached(&train, 2));
    CHECK(!front_reached(&train, 50));
    train.was_at = 26;
    train.at = 24;
    CHECK(!front_reached(&train, 25));
}

TEST_CASE("an original park's ride events are imported with the track that sets them off")
{
    using save::model::RawObject;
    using save::model::RawRef;
    SimWorld world;
    const save::model::RawParts parts { .objects = {
                                            RawObject { .id = 20, .class_name = "TrackPiece", .fields = { { .path = "RideEventTriggers", .value = i64 { 2 } }, { .path = "RideEventTriggers[0].TargetObject", .value = RawRef { 50 } }, { .path = "RideEventTriggers[0].Trigger", .value = true }, { .path = "RideEventTriggers[1].TargetObject", .value = RawRef { 99 } }, { .path = "RideEventTriggers[1].Trigger", .value = true } } },
                                            RawObject { .id = 60, .class_name = "RideEventBehaviour", .fields = { { .path = "\"SceneryItem\"", .value = RawRef { 50 } }, { .path = "EventType", .value = i64 { 1 } } } },
                                            RawObject { .id = 61, .class_name = "RideEventBehaviour", .fields = { { .path = "\"SceneryItem\"", .value = RawRef { 51 } }, { .path = "EventType", .value = i64 { 0 } } } },
                                        } };
    // The second stands for nothing in the park.
    CHECK(import_ride_events(&world, &parts, [](u64 id) { return id == 50 ? std::optional(units::Seconds { 7 }) : std::nullopt; }) == 1);
    const auto events = world.registry.view<const RideEvent>();
    REQUIRE(events.size() == 1);
    const RideEvent& event = world.registry.get<RideEvent>(*events.begin());
    CHECK(event.object == 50);
    CHECK(event.kind == RideEventKind::Shark);
    CHECK(event.pieces == std::vector<u64> { 20 });
    CHECK(event.length.value == 7);
    CHECK(!event.into);
}

TEST_CASE("a train sets off an event as it comes to its piece, all on board remark on it, and it plays once")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    const auto event = r.create();
    r.emplace<RideEvent>(event, RideEvent { .object = 50, .pieces = { 2 }, .length = { 2 } });
    Trains fleet;
    fleet.trains = { small_round() };
    fleet.riders = { { } };
    std::vector<entt::entity> riders;
    for (i32 i = 0; i < 40; ++i)
        riders.push_back(park.guest({ 0, 0 }));
    fleet.riders[0] = riders;
    const auto bystander = park.guest({ 0, 0 });
    const auto ride = r.create();
    r.emplace<Trains>(ride, fleet);
    Coaster& train = r.get<Trains>(ride).trains[0];
    std::optional<profiling::Scope> phase;

    train.was_at = 10;
    train.at = 20;
    step_ride_events(&park.world(), &phase);
    CHECK(!event_motion(&r, 50));
    CHECK(remarks(&r, riders[0], ThoughtKind::RideEvent) == 0);

    train.was_at = 20;
    train.at = 30;
    step_ride_events(&park.world(), &phase);
    REQUIRE(event_motion(&r, 50));
    CHECK(event_motion(&r, 50)->value == 0);
    CHECK(std::ranges::all_of(riders, [&](entt::entity g) { return remarks(&r, g, ThoughtKind::RideEvent) == 1; }));
    CHECK(remarks(&r, bystander, ThoughtKind::RideEvent) == 0);

    train.was_at = 30;
    train.at = 40;
    for (i32 i = 0; i < 7; ++i)
        step_ride_events(&park.world(), &phase);
    CHECK(event_motion(&r, 50));
    step_ride_events(&park.world(), &phase);
    CHECK(!event_motion(&r, 50));
}

TEST_CASE("a train run out and back sets off an event on its way back too")
{
    Sandbox park;
    auto& r = park.world().registry;
    r.emplace<RideEvent>(r.create(), RideEvent { .object = 50, .pieces = { 2 }, .length = { 2 } });
    // Two pieces: out over 1 and 2, back over 2 and 1.
    Trains fleet;
    fleet.trains = { small_round() };
    fleet.trains[0].piece_ids = { 1, 2, 2, 1 };
    const auto ride = r.create();
    r.emplace<Trains>(ride, fleet);
    std::optional<profiling::Scope> phase;
    const auto sets_off = [&](f32 from, f32 to) {
        for (const auto [e, event] : r.view<RideEvent>().each())
            event.into.reset();
        Coaster& train = r.get<Trains>(ride).trains[0];
        train.was_at = from;
        train.at = to;
        step_ride_events(&park.world(), &phase);
        return event_motion(&r, 50).has_value();
    };
    CHECK(sets_off(24, 26));
    CHECK(sets_off(49, 51));
    CHECK(!sets_off(74, 76));
    CHECK(!sets_off(99, 1));
}

TEST_CASE("a few riders call a shark a shark")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    r.emplace<RideEvent>(r.create(), RideEvent { .object = 50, .kind = RideEventKind::Shark, .pieces = { 2 }, .length = { 2 } });
    Trains fleet;
    fleet.trains = { small_round() };
    fleet.trains[0].was_at = 20;
    fleet.trains[0].at = 30;
    std::vector<entt::entity> riders;
    for (i32 i = 0; i < 300; ++i)
        riders.push_back(park.guest({ 0, 0 }));
    fleet.riders = { riders };
    r.emplace<Trains>(r.create(), fleet);
    std::optional<profiling::Scope> phase;
    step_ride_events(&park.world(), &phase);
    i64 sharks = 0;
    i64 events = 0;
    for (const entt::entity g : riders)
    {
        sharks += remarks(&r, g, ThoughtKind::SharkEvent);
        events += remarks(&r, g, ThoughtKind::RideEvent);
    }
    CHECK(sharks + events == 300);
    CHECK(sharks > 15);
    CHECK(sharks < 65);
}
