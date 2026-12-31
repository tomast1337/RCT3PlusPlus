// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/name_cheats.hpp"

#include "core/types.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <format>
#include <glm/geometric.hpp>
#include <vector>

using namespace rct3::simulation;

TEST_CASE("name cheats: every guest on foot jumps for joy, laughs or retches at once, and no one is really sick")
{
    for (const auto [cheat, kind] : { std::pair { NameCheat::Cheer, GestureKind::Cheer }, std::pair { NameCheat::Laugh, GestureKind::Laugh }, std::pair { NameCheat::Retch, GestureKind::Retch } })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto a = park.guest({ 0, 0 });
        const auto b = park.guest({ 3, 0 });
        auto& r = park.world().registry;
        CHECK(set_off(&park.world(), cheat) == 2);
        for (const auto g : { a, b })
        {
            REQUIRE(r.all_of<Gesture>(g));
            CHECK(r.get<Gesture>(g).kind == kind);
        }
        CHECK(r.view<const Litter>().empty());
    }
}

TEST_CASE("name cheats: with rides unbreakable a ride worn right down runs on, never breaking, and is as good as new")
{
    Sandbox park;
    park.path({ 0, 0 }, { 4, 0 });
    const auto ride = park.flat_ride("Twister", { 4, 0 }, 0, { .capacity = 4, .cycle_seconds = 10 });
    for (i32 i = 0; i < 12; ++i)
        park.guest({ i % 4, 0 });
    auto& r = park.world().registry;
    r.emplace<Upkeep>(ride, Upkeep { .reliability = { 0 }, .inspect_every = std::nullopt });
    set_off(&park.world(), NameCheat::Unbreakable);
    park.run_seconds(600);
    CHECK(r.get<Attraction>(ride).customers > 4);
    CHECK(r.get<Upkeep>(ride).breakdowns == 0);
    CHECK(r.get<Upkeep>(ride).reliability.value == 1);
}

TEST_CASE("name cheats: guests try any ride off track, however wild for them; the coasters' cheat leaves those alone")
{
    for (const auto cheat : { NameCheat::RideAllFlat, NameCheat::RideAllTracked })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 3, 0 });
        const auto ride = park.flat_ride("Top Spin", { 3, 0 }, 0, { .intensity = 0.9f });
        const auto g = park.guest({ 0, 0 });
        park.world().registry.get<Mood>(g).tolerance.value = 0.1f;
        set_off(&park.world(), cheat);
        park.run_seconds(300);
        CHECK((park.world().registry.get<Attraction>(ride).customers > 0) == (cheat == NameCheat::RideAllFlat));
    }
}

TEST_CASE("name cheats: a big blast knocks over a guest out of an ordinary one's reach")
{
    for (const bool big : { false, true })
    {
        Sandbox park;
        park.world().tumbling = false; // Wrecks on simple arcs, which can be moved by hand
        park.path({ 0, 0 }, { 8, 0 });
        const auto ride = park.flat_ride("Looper", { 8, 0 }, 100, { .capacity = 2, .cycle_seconds = 1000 });
        auto& r = park.world().registry;
        const glm::vec3 from = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
        Coaster train;
        train.distance = { 0, 20 };
        train.height = { 0, 0 };
        train.points = { from, from + glm::vec3(20, 0, 0) };
        train.kinds = { Stretch::Plain, Stretch::Plain };
        train.fixed_speed = 5;
        train.train_length = 4;
        train.cars = 2;
        train.closed = false;
        train.start = train.at = 4;
        r.emplace<Trains>(ride, Trains { { train }, { { } } });
        r.get<Attraction>(ride).testing = true;
        const auto near = park.guest({ 0, 0 }, { .nausea = 0.7f }); // Too queasy to queue, so on foot
        if (big)
            set_off(&park.world(), NameCheat::BigBlasts);
        REQUIRE(park.run_until([&] { return r.all_of<Wrecks>(ride); }, 30));
        // Twice an ordinary blast's reach away from the wreck till it blows up.
        Wreck& wreck = r.get<Wrecks>(ride).trains[0][0];
        for (i32 i = 0; i < 200 && wreck.state == WreckState::Flying; ++i)
        {
            wreck.at.x = r.get<Pose>(near).position.x + 2 * builtin_crash_tuning().blast.value;
            wreck.at.z = r.get<Pose>(near).position.z;
            park.run(1);
        }
        CHECK(wreck.state == WreckState::Burning);
        CHECK(r.all_of<Dropped>(near) == big);
    }
}

TEST_CASE("name cheats: guests in a hurry walk faster for a while, then at their own pace again")
{
    const auto walked = [](bool hurry) {
        Sandbox park;
        park.path({ 0, 0 }, { 30, 0 });
        const auto g = park.guest({ 0, 0 });
        auto& r = park.world().registry;
        if (hurry)
            set_off(&park.world(), NameCheat::Hurry);
        f32 total = 0;
        for (i32 i = 0; i < 40; ++i)
        {
            const glm::vec3 was = r.get<Pose>(g).position;
            park.run(1);
            total += glm::distance(was, r.get<Pose>(g).position);
        }
        return std::pair { total, park.world().cheats.hurry.value };
    };
    const auto [calm, none] = walked(false);
    const auto [rushed, left] = walked(true);
    CHECK(rushed > calm * 1.5f);
    CHECK(none == 0);
    CHECK(left == doctest::Approx(kHurry.value - 40 * kTickSeconds));
    const SimWorld sim_world;
    CHECK(current_guest_slowdown(&sim_world) == 1);
}

TEST_CASE("name cheats: nervous guests now and then look round behind them, sure they are watched, for a while")
{
    Sandbox park;
    park.path({ 0, 0 }, { 30, 0 });
    const auto g = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    set_off(&park.world(), NameCheat::Nervous);
    bool looked = false;
    for (i32 i = 0; i < 120 && !looked; ++i)
    {
        park.run(1);
        looked = r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::LookRound;
    }
    CHECK(looked);
    const auto& thoughts = r.get<Thoughts>(g).recent;
    CHECK(std::ranges::contains(thoughts, ThoughtKind::Watched, &Thought::kind));
    park.run_seconds(kSpell.value);
    CHECK(park.world().cheats.nervous.value == 0);
    park.run_seconds(kTuning.gestures.shown.value);
    for (i32 i = 0; i < 40; ++i)
    {
        park.run(1);
        CHECK_FALSE((r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::LookRound));
    }
}

TEST_CASE("name cheats: guests now and then stop to take a photo, for a while")
{
    Sandbox park;
    park.path({ 0, 0 }, { 30, 0 });
    const auto g = park.guest({ 0, 0 });
    auto& r = park.world().registry;
    set_off(&park.world(), NameCheat::Photos);
    bool snapped = false;
    for (i32 i = 0; i < 120 && !snapped; ++i)
    {
        park.run(1);
        snapped = r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::Photo;
    }
    CHECK(snapped);
    CHECK(park.world().cheats.photos.value > 0);
    const auto* thoughts = r.try_get<Thoughts>(g);
    CHECK((thoughts == nullptr || !std::ranges::contains(thoughts->recent, ThoughtKind::Watched, &Thought::kind)));
}

TEST_CASE("name cheats: a guest is set on edge one way at a time, the later cheat taking over")
{
    SimWorld world;
    set_off(&world, NameCheat::Nervous);
    set_off(&world, NameCheat::Photos);
    CHECK(world.cheats.nervous.value == 0);
    CHECK(world.cheats.photos.value == kSpell.value);
    set_off(&world, NameCheat::Nervous);
    CHECK(world.cheats.photos.value == 0);
}

TEST_CASE("name cheats: guests on foot stand staring at the player for a while, now and then fed up with it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 30, 0 });
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 6; ++i)
        guests.push_back(park.guest({ i * 4, 0 }));
    auto& r = park.world().registry;
    park.run_seconds(2);
    const auto staring = [&](entt::entity g) { return r.all_of<Gesture>(g) && r.get<Gesture>(g).kind == GestureKind::Stare; };
    set_off(&park.world(), NameCheat::Stare);
    park.run(1);
    std::vector<glm::vec3> stood;
    for (const auto g : guests)
    {
        REQUIRE(staring(g));
        stood.push_back(r.get<Pose>(g).position);
    }
    // They stand where they are, and fidget now and then, fed up, staring again after.
    std::vector<bool> fidgeted(guests.size());
    bool stared_again = false;
    while (park.world().cheats.staring.value > 1)
    {
        park.run(1);
        for (usize i = 0; i < guests.size(); ++i)
        {
            const auto* gesture = r.try_get<Gesture>(guests[i]);
            stared_again = stared_again || (fidgeted[i] && staring(guests[i]));
            fidgeted[i] = fidgeted[i] || (gesture != nullptr && (gesture->kind == GestureKind::LookWatch || gesture->kind == GestureKind::Grumble));
        }
    }
    CHECK(stared_again);
    for (usize i = 0; i < guests.size(); ++i)
    {
        CHECK(glm::distance(r.get<Pose>(guests[i]).position, stood[i]) < 0.01f);
        const auto* thoughts = r.try_get<Thoughts>(guests[i]);
        CHECK(fidgeted[i] == (thoughts != nullptr && std::ranges::contains(thoughts->recent, ThoughtKind::Bothered, &Thought::kind)));
    }
    // Once it ends they walk on.
    park.run_seconds(2 + kTuning.gestures.shown.value);
    CHECK(park.world().cheats.staring.value == 0);
    const glm::vec3 then = r.get<Pose>(guests[0]).position;
    CHECK_FALSE(staring(guests[0]));
    park.run_seconds(5);
    CHECK(glm::distance(r.get<Pose>(guests[0]).position, then) > 0.5f);
}

TEST_CASE("name cheats: the table has each of the game's cheat names once, and every kind of cheat is in it")
{
    // The game's nineteen, and eight whose names the game keeps in no language file, under keys of rct3++'s.
    CHECK(kNameCheatKeys.size() == 27);
    for (const auto& a : kNameCheatKeys)
    {
        CHECK((a.key.starts_with("CheatPeepName_") || a.key.starts_with("Rct3pp_CheatPeepName_")));
        CHECK(std::ranges::count(kNameCheatKeys, a.key, &NameCheatKey::key) == 1);
    }
    for (u8 c = 0; c <= static_cast<u8>(NameCheat::NotYet); ++c)
        CHECK(std::ranges::contains(kNameCheatKeys, static_cast<NameCheat>(c), &NameCheatKey::cheat));
}

TEST_CASE("name cheats: the dinosaur darts' name stays on in the park, and says so")
{
    Sandbox park;
    CHECK_FALSE(park.world().cheats.dinosaur_darts);
    CHECK(named_cheat("Name CheatPeepName_FunnyDarts", Cheats::Allowed, [](std::string_view key) { return std::format("Name {}", key); })->cheat == NameCheat::DinosaurDarts);
    CHECK(set_off(&park.world(), NameCheat::DinosaurDarts) == 0);
    CHECK(park.world().cheats.dinosaur_darts);
    CHECK(set_off_message(NameCheat::DinosaurDarts) == "Rct3pp_Cheat_DinosaurDarts");
}

TEST_CASE("name cheats: a name the game knows but rct3++ has no system for says so and changes nothing")
{
    CHECK(set_off_message(NameCheat::NotYet) == "Rct3pp_Cheat_NotYet");
    CHECK(set_off_message(NameCheat::Nothing).empty());
    CHECK(set_off_message(NameCheat::Cheer).empty());
    CHECK(set_off_message(NameCheat::Unbreakable) == "Rct3pp_Cheat_Unbreakable");
    CHECK(set_off_message(NameCheat::AnyHeight) == "Rct3pp_Cheat_AnyHeight");
    for (const auto cheat : { NameCheat::NotYet, NameCheat::Nothing })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        const auto g = park.guest({ 0, 0 });
        CHECK(set_off(&park.world(), cheat) == 0);
        const NameCheats& on = park.world().cheats;
        CHECK_FALSE((on.unbreakable || on.ride_all_flat || on.ride_all_tracked || on.big_blasts || on.any_height || on.constant_breeding || on.dinosaur_darts || on.ghost_town || on.frame_rate || on.any_speed || on.trained_staff || on.high_pitch));
        CHECK(on.friction == 1);
        CHECK(on.hurry.value == 0);
        CHECK(on.staring.value == 0);
        CHECK(on.nervous.value == 0);
        CHECK(on.photos.value == 0);
        CHECK_FALSE(park.world().registry.all_of<Gesture>(g));
    }
}

TEST_CASE("name cheats: a cheat's name sets it off whatever its case, and with cheats off it is only a name")
{
    // Made-up names, one per key, in place of the language files'.
    const auto name_of = [](std::string_view key) { return std::format("Name {}", key); };
    const auto money = named_cheat("NAME CHEATPEEPNAME_ROCKEFELLER", Cheats::Allowed, name_of);
    REQUIRE(money);
    CHECK(money->cheat == NameCheat::Money);
    CHECK_FALSE(named_cheat("Someone", Cheats::Allowed, name_of));
    for (const NameCheatKey& k : kNameCheatKeys)
    {
        CHECK(named_cheat(name_of(k.key), Cheats::Allowed, name_of)->cheat == k.cheat);
        CHECK_FALSE(named_cheat(name_of(k.key), Cheats::Off, name_of));
    }
}

TEST_CASE("name cheats: in a ghost town no more guests come to the park")
{
    for (const bool ghost : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        auto& r = park.world().registry;
        r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
        r.ctx().emplace<Draw>(Draw { });
        if (ghost)
            set_off(&park.world(), NameCheat::GhostTown);
        CHECK(park.run_until([&] { return !r.view<Visitor>().empty(); }, 20000) == !ghost);
    }
}

TEST_CASE("name cheats: with less friction a coasting train keeps more of its speed, and more again with none")
{
    const auto coasted = [](std::optional<NameCheat> cheat) {
        Sandbox park;
        park.path({ 0, 0 }, { 8, 0 });
        const auto ride = park.flat_ride("Looper", { 8, 0 }, 100, { .capacity = 2, .cycle_seconds = 1000 });
        auto& r = park.world().registry;
        const glm::vec3 from = park.world().paths.centre(*r.get<Attraction>(ride).entrance);
        Coaster train;
        train.distance = { 0, 400 };
        train.height = { 0, 0 };
        train.points = { from, from + glm::vec3(400, 0, 0) };
        train.kinds = { Stretch::Plain, Stretch::Plain };
        train.train_length = 4;
        train.cars = 2;
        train.closed = false;
        train.start = train.at = 4;
        train.running = true;
        train.speed = 20;
        r.emplace<Trains>(ride, Trains { { train }, { { } } });
        r.get<Attraction>(ride).testing = true;
        if (cheat)
            set_off(&park.world(), *cheat);
        park.run_seconds(5);
        const Coaster& ran = r.get<Trains>(ride).trains[0];
        CHECK(ran.friction == 1); // The ride's own setting is kept
        return ran.speed;
    };
    const f32 plain = coasted(std::nullopt);
    const f32 low = coasted(NameCheat::LowFriction);
    const f32 none = coasted(NameCheat::NoFriction);
    CHECK(plain > 0);
    CHECK(low > plain);
    CHECK(none > low);
}

TEST_CASE("name cheats: the frame rate, speed, staff and pitch cheats stay on in the park, the friction ones never raise it")
{
    Sandbox park;
    for (const auto cheat : { NameCheat::FrameRate, NameCheat::AnySpeed, NameCheat::TrainedStaff, NameCheat::HighPitch, NameCheat::NoFriction, NameCheat::LowFriction })
        CHECK(set_off(&park.world(), cheat) == 0);
    const NameCheats& on = park.world().cheats;
    CHECK((on.frame_rate && on.any_speed && on.trained_staff && on.high_pitch));
    CHECK(on.friction == 0);                              // Low friction after none leaves none
    CHECK(set_off_message(NameCheat::FrameRate).empty()); // The frame rate shows at once
    CHECK(set_off_message(NameCheat::HighPitch) == "Rct3pp_Cheat_HighPitch");
}
