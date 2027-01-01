// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/everyday_sounds.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/swimming.hpp"

#include <algorithm>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    usize count(const EverydayHeard* heard, EverydayShot shot)
    {
        return static_cast<usize>(std::ranges::count(heard->shots, shot, &EverydayHeardShot::shot));
    }
} // namespace

TEST_CASE("a bench is heard breaking as a vandal breaks it, once, and not for one broken before the first look")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    const auto old = park.item(PathItemKind::Bench, { 0, 0 });
    const auto bench = park.item(PathItemKind::Bench, { 2, 0 });
    const auto bin = park.item(PathItemKind::Bin, { 3, 0 });
    r.get<PathItem>(old).broken = true;
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty());
    r.get<PathItem>(bench).broken = true;
    r.get<PathItem>(bin).broken = true;
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::BenchBreaks);
    CHECK(heard.shots.front().at == park.world().paths.centre(r.get<PathItem>(bench).node));
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty());
}

TEST_CASE("a ride breaking down is heard at its entrance, a stall's breaking is not")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    const auto ride = park.flat_ride("Twister", { 1, 0 }, 100);
    const auto shop = park.shop("Drinks", Product::Drink, { 2, 0 }, 100);
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    r.emplace_or_replace<Upkeep>(ride, Upkeep { .broken = true });
    r.emplace_or_replace<Upkeep>(shop, Upkeep { .broken = true });
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::Breakdown);
    CHECK(heard.shots.front().at == park.world().paths.centre(*r.get<Attraction>(ride).entrance));
}

TEST_CASE("a guest a water cannon turns on cries out in their own voice, but not riding past it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    const auto girl = park.guest({ 2, 0 });
    r.get<Visitor>(girl) = Visitor { .age = AgeGroup::Child, .female = true };
    const auto rider = park.guest({ 3, 0 });
    r.get<Errand>(rider).kind = ErrandKind::Riding;
    const auto firer = park.guest({ 0, 0 });
    r.emplace_or_replace<Linger>(firer, Linger { .at = PathItemKind::WaterCannon, .target = rider });
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    r.get<Linger>(firer).target = rider;
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty());
    r.get<Linger>(firer).target = girl;
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::Surprise);
    CHECK(heard.shots.front().crier == Crier::Girl);
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty()); // Still sprayed
}

TEST_CASE("pool sounds: a splashed swimmer cries out, showers and spa pools loop once a place while used")
{
    Sandbox park;
    auto& r = park.world().registry;
    const auto pool = r.create();
    r.emplace<SwimPool>(pool, SwimPool { .extras = { PoolSpot { .at = { 10, 0, 10 }, .use = PoolUse::Shower, .places = 3 } } });
    const auto room = r.create();
    r.emplace<PoolDoor>(room, PoolDoor { .pool = pool });
    const auto swimmer = [&](Swimmer s) {
        const auto e = r.create();
        r.emplace<Pose>(e);
        r.emplace<Visitor>(e);
        r.emplace<Errand>(e, Errand { .kind = ErrandKind::Swimming, .target = room });
        r.emplace<Swimmer>(e, s);
        return e;
    };
    swimmer({ .spot = 0, .place = 0, .use = PoolUse::Shower });
    swimmer({ .spot = 0, .place = 1, .use = PoolUse::Shower });
    swimmer({ .spot = 0, .use = PoolUse::Shower }); // Waiting their turn
    const auto sitter = swimmer({ .goal = { 2, 0, 2 }, .in_water = true, .to_spa = true, .stayed = { 1 } });
    swimmer({ .goal = { 3, 0, 3 }, .in_water = true, .to_spa = true, .stayed = { 1 } }); // The same spa pool
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.loops.size() == 2);
    CHECK(std::ranges::count(heard.loops, PoolLoop::Shower, &PoolLoopAt::loop) == 1);
    CHECK(std::ranges::count(heard.loops, PoolLoop::Spa, &PoolLoopAt::loop) == 1);
    CHECK(std::ranges::find(heard.loops, PoolLoop::Shower, &PoolLoopAt::loop)->at == glm::vec3 { 10, 0, 10 });
    CHECK(heard.shots.empty());
    r.get<Swimmer>(sitter).splashed = { 1 };
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(count(&heard, EverydayShot::Surprise) == 1);
    CHECK(heard.loops.size() == 2);
}

TEST_CASE("a pool slide is heard as a train of swimmers sets off, and as one comes off its end into the water")
{
    Sandbox park;
    auto& r = park.world().registry;
    const auto rider = r.create();
    r.emplace<Pose>(rider, Pose { .position = { 5, 0, 5 } });
    r.emplace<Swimmer>(rider);
    const auto slide = r.create();
    Coaster train;
    train.points = { { 0, 2, 0 }, { 0, 0, 4 } };
    train.distance = { 0, glm::distance(train.points[0], train.points[1]) };
    train.height = { 2, 0 };
    r.emplace<Trains>(slide, Trains { { train }, { { rider } } });
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    r.get<Trains>(slide).trains[0].running = true;
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(count(&heard, EverydayShot::SlideDown) == 1);
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty());

    r.get<Trains>(slide).trains[0].running = false;
    r.emplace<Dropped>(rider, Dropped { .pool = r.create(), .slide = slide });
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty()); // Still falling
    r.remove<Dropped>(rider);
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::SlideSplash);
    CHECK(heard.shots.front().at == glm::vec3 { 5, 0, 5 });

    // With no entrance, its breaking down is heard at its train.
    r.emplace<Attraction>(slide, Attraction { .kind = AttractionKind::Ride });
    r.emplace<Upkeep>(slide, Upkeep { .broken = true });
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::Breakdown);
    CHECK(heard.shots.front().at == glm::vec3 { 0, 2, 0 });
}

TEST_CASE("a stall's till rings once as each guest is served there, but not at a toilet or for staff")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    auto& r = park.world().registry;
    const auto drinks = park.shop("Drinks", Product::Drink, { 1, 0 }, 100);
    const auto toilet = park.shop("Toilets", Product::Toilet, { 3, 0 }, 100);
    const auto before = park.guest({ 1, 0 });
    const auto buyer = park.guest({ 1, 0 });
    const auto relieved = park.guest({ 3, 0 });
    const auto handyman = park.staff(StaffRole::Handyman, { 1, 0 });
    r.get<Errand>(before) = { .kind = ErrandKind::Buying, .target = drinks };
    EverydayWatch watch;
    EverydayHeard heard;
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(heard.shots.empty());
    r.get<Errand>(buyer) = { .kind = ErrandKind::Buying, .target = drinks };
    r.get<Errand>(relieved) = { .kind = ErrandKind::Buying, .target = toilet };
    r.get<Errand>(handyman) = { .kind = ErrandKind::Buying, .target = drinks };
    hear_everyday(&park.world(), &watch, &heard);
    REQUIRE(heard.shots.size() == 1);
    CHECK(heard.shots.front().shot == EverydayShot::Sale);
    CHECK(heard.shots.front().at == r.get<Pose>(buyer).position);
    hear_everyday(&park.world(), &watch, &heard);
    CHECK(count(&heard, EverydayShot::Sale) == 0);
}
