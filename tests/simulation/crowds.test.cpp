// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/crowds.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/objectives.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <ranges>

using namespace rct3;
using namespace rct3::simulation;
using namespace rct3::simulation::park;

namespace
{
    /// An entertainer in the middle of a path with guests about them, ready to look for a crowd.
    struct Stage
    {
        Sandbox park;
        entt::entity star = entt::null;
        std::vector<entt::entity> guests;

        explicit Stage(f32 happiness, f32 laziness)
        {
            park.path({ 0, 0 }, { 8, 0 });
            star = park.staff(StaffRole::Entertainer, { 4, 0 });
            auto& staff = park.world().registry.get<Staff>(star);
            staff.happiness.value = happiness;
            staff.laziness.value = laziness;
            for (const i32 col : { 3, 3, 5, 5, 4, 4 })
                guests.push_back(park.guest({ col, 0 }));
        }

        bool performing()
        {
            const auto* show = park.world().registry.try_get<Show>(star);
            return show != nullptr && !show->moves.empty();
        }

        std::vector<entt::entity> watching()
        {
            auto& r = park.world().registry;
            return guests | std::views::filter([&](entt::entity g) { return r.all_of<Watching>(g); }) | std::ranges::to<std::vector>();
        }
    };

    bool thought(entt::registry* r, entt::entity g, ThoughtKind kind)
    {
        const auto* t = r->try_get<Thoughts>(g);
        return t != nullptr && std::ranges::any_of(t->recent, [&](const Thought& x) { return x.kind == kind; });
    }
} // namespace

TEST_CASE("an untrained entertainer keeps their spirits while guests are about, and grows miserable with none near")
{
    const f32 content = kTuning.staff.content_base.value; // Untrained, on the lowest wage
    SUBCASE("guests about")
    {
        Stage stage(content, 0);
        auto& r = stage.park.world().registry;
        Staff& staff = r.get<Staff>(stage.star);
        staff.training = 0;
        staff::set_wage_level(&staff, 0);
        stage.park.run_seconds(1800);
        CHECK(staff.happiness.value > kTuning.staff.miserable.value);
        CHECK(staff.miserable == 0);
    }
    SUBCASE("no guests near")
    {
        Sandbox park;
        park.path({ 0, 0 }, { 8, 0 });
        const entt::entity star = park.staff(StaffRole::Entertainer, { 4, 0 });
        Staff& staff = park.world().registry.get<Staff>(star);
        staff.training = 0;
        staff::set_wage_level(&staff, 0);
        staff.happiness.value = content;
        park.run_seconds(1800);
        CHECK(staff.happiness.value < kTuning.staff.miserable.value);
    }
}

TEST_CASE("an untrained entertainer's short shows draw parties to watch")
{
    Stage stage(0.6f, 0);
    auto& r = stage.park.world().registry;
    r.get<Staff>(stage.star).training = 0;
    const auto first_party = std::vector<entt::entity> { stage.guests[0], stage.guests[1], stage.guests[2] };
    stage.park.party(&first_party);
    const auto second_party = std::vector<entt::entity> { stage.guests[3], stage.guests[4], stage.guests[5] };
    stage.park.party(&second_party);
    // Each guest near joins by chance, so now and then a short show ends before anyone has.
    i32 watched = 0;
    for (i32 show = 0; show < 5; ++show)
    {
        CAPTURE(show);
        REQUIRE(stage.park.run_until([&] { return stage.performing(); }, 120));
        REQUIRE(r.get<Show>(stage.star).moves.size() == static_cast<usize>(kTuning.shows.moves));
        CHECK(stage.park.run_until([&] { return !stage.watching().empty() || !stage.performing(); }, 60));
        watched += !stage.watching().empty();
        REQUIRE(stage.park.run_until([&] { return !stage.performing(); }, 60));
    }
    CHECK(watched >= 4);
}

TEST_CASE("a better trained entertainer's show has more moves and fancier dances; a miserable or lazy one's is worse")
{
    random::RandomState dice = random::seeded(random::Seed { 3 });
    for (i32 i = 0; i < 20; ++i)
    {
        const auto plain = show_moves(0, false, &dice);
        CHECK(plain.size() == static_cast<usize>(kTuning.shows.moves));
        CHECK(std::ranges::contains(plain, ShowMove::Wave)); // Their height, untrained
        CHECK(std::ranges::none_of(plain, [](ShowMove m) { return m == ShowMove::DanceTwo || m == ShowMove::DanceThree; }));
        const auto best = show_moves(3, false, &dice);
        CHECK(best.size() == plain.size() + 3);
        CHECK(std::ranges::contains(best, ShowMove::DanceThree));
        CHECK(show_seconds(best) > show_seconds(plain));
    }
    Staff staff { .role = StaffRole::Entertainer, .training = 3 };
    staff.happiness.value = 1;
    staff.laziness.value = 0;
    CHECK(show_quality(&staff) == 3);
    CHECK_FALSE(poor_show(&staff));
    const f32 keen = show_chance(&staff);
    staff.training = 0;
    CHECK(show_chance(&staff) < keen);
    staff.training = 3;
    staff.happiness.value = 0.1f;
    staff.laziness.value = 0.9f;
    CHECK(show_quality(&staff) == 1);
    CHECK(poor_show(&staff));
    CHECK(show_chance(&staff) < keen);
}

TEST_CASE("a poor show has a fall in it, getting up after, and ends dejected")
{
    random::RandomState dice = random::seeded(random::Seed { 5 });
    for (i32 i = 0; i < 20; ++i)
    {
        const auto moves = show_moves(1, true, &dice);
        const auto fall = std::ranges::find(moves, ShowMove::FallOver);
        REQUIRE(fall != moves.end());
        REQUIRE(fall + 1 != moves.end());
        CHECK(*(fall + 1) == ShowMove::GetUp);
        CHECK(moves.back() == ShowMove::Dejected);
        CHECK(std::ranges::none_of(moves, [](ShowMove m) { return m == ShowMove::DanceOne || m == ShowMove::DanceTwo || m == ShowMove::DanceThree; }));
    }
}

TEST_CASE("guests near an entertainer's show gather round, facing them, and clap after a good one, happier")
{
    Stage stage(1, 0);
    auto& r = stage.park.world().registry;
    REQUIRE(stage.park.run_until([&] { return stage.performing(); }, 30));
    CHECK(r.get<Staff>(stage.star).busy.value > 0);
    REQUIRE(stage.park.run_until([&] { return stage.watching().size() >= 2; }, 10));
    stage.park.run_seconds(3); // Time to step to their places
    const auto crowd = stage.watching();
    const glm::vec3 star = r.get<Pose>(stage.star).position;
    std::vector<f32> happy;
    for (const entt::entity g : crowd)
    {
        const Pose& pose = r.get<Pose>(g);
        const glm::vec2 off { star.x - pose.position.x, star.z - pose.position.z };
        CHECK(glm::length(off) <= kTuning.shows.ring.value + 0.5f);
        CHECK(std::abs(std::remainder(pose.heading.value - std::atan2(off.x, off.y), 2 * glm::pi<f32>())) < 0.1f); // Facing the star
        happy.push_back(r.get<Mood>(g).happiness.value);
    }
    // They stand still, the star too, while the show goes on.
    const glm::vec3 was = r.get<Pose>(crowd.front()).position;
    stage.park.run_seconds(1);
    if (stage.performing())
    {
        CHECK(glm::distance(r.get<Pose>(crowd.front()).position, was) < 0.05f);
        CHECK(r.get<Pose>(stage.star).position == star);
    }
    REQUIRE(stage.park.run_until([&] { return !stage.performing(); }, 60));
    for (usize i = 0; i < crowd.size(); ++i)
    {
        const entt::entity g = crowd[i];
        CHECK_FALSE(r.all_of<Watching>(g));
        REQUIRE(r.all_of<Gesture>(g));
        const GestureKind kind = r.get<Gesture>(g).kind;
        CHECK((kind == GestureKind::Clap || kind == GestureKind::Cheer || kind == GestureKind::Laugh));
        CHECK(r.get<Mood>(g).happiness.value > happy[i]);
        CHECK(thought(&r, g, ThoughtKind::GreatEntertainer));
    }
    // After a rest they walk on, and the entertainer waits a while before the next show.
    stage.park.run_seconds(kTuning.shows.clap.value + 1);
    CHECK(std::ranges::none_of(crowd, [&](entt::entity g) { return r.any_of<Gesture, Watching>(g); }));
    CHECK(r.get<Show>(stage.star).gap.value > 0);
}

TEST_CASE("after a poor show children cry or take fright, the rest look bored, none happier, and the entertainer is glummer")
{
    Stage stage(1, 0.9f);
    auto& r = stage.park.world().registry;
    for (usize i = 0; i < stage.guests.size(); i += 2)
        r.get<Visitor>(stage.guests[i]).age = AgeGroup::Child;
    REQUIRE(stage.park.run_until([&] { return stage.performing(); }, 60));
    CHECK(r.get<Show>(stage.star).poor);
    // Children and grown-ups both in the crowd.
    const auto children = [&] { return std::ranges::count_if(stage.watching(), [&](entt::entity g) { return r.get<Visitor>(g).age == AgeGroup::Child; }); };
    REQUIRE(stage.park.run_until([&] { return children() > 0 && children() < std::ssize(stage.watching()); }, 10));
    const auto crowd = stage.watching();
    std::vector<f32> happy;
    for (const entt::entity g : crowd)
        happy.push_back(r.get<Mood>(g).happiness.value = 0.8f); // Above neutral, so settling back takes nothing off
    const f32 glum = r.get<Staff>(stage.star).happiness.value;
    REQUIRE(stage.park.run_until([&] { return !stage.performing(); }, 60));
    for (usize i = 0; i < crowd.size(); ++i)
    {
        REQUIRE(r.all_of<Gesture>(crowd[i]));
        const GestureKind kind = r.get<Gesture>(crowd[i]).kind;
        const bool upset = kind == GestureKind::Cry || kind == GestureKind::Horror;
        CHECK(upset == (r.get<Visitor>(crowd[i]).age == AgeGroup::Child));
        CHECK((upset || kind == GestureKind::Grumble || kind == GestureKind::LookWatch || kind == GestureKind::Disapproval));
        CHECK(r.get<Mood>(crowd[i]).happiness.value <= happy[i]);
        CHECK(thought(&r, crowd[i], ThoughtKind::BoringEntertainer));
    }
    CHECK(r.get<Staff>(stage.star).happiness.value < glum);
}

TEST_CASE("an entertainer picked up mid-show stops it, and the crowd walks on without a reaction")
{
    Stage stage(1, 0);
    auto& r = stage.park.world().registry;
    REQUIRE(stage.park.run_until([&] { return stage.performing() && !stage.watching().empty(); }, 40));
    const auto crowd = stage.watching();
    REQUIRE(pick_up(&stage.park.world(), stage.star));
    stage.park.run(2);
    CHECK_FALSE(stage.performing());
    CHECK(std::ranges::none_of(crowd, [&](entt::entity g) { return r.any_of<Watching, Gesture>(g); }));
}

TEST_CASE("fans gather round a VIP, who signs for them one at a time; each autograph wears a VIP who minds hunters down")
{
    using T = save::model::VipTarget;
    Sandbox park;
    park.path({ 0, 0 }, { 6, 0 });
    auto& r = park.world().registry;
    r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
    park.run(1);
    save::model::ObjectiveSet set;
    set.objectives = { { .difficulty = 0 } };
    set.conditions = { { .kind = save::model::ConditionKind::Vip, .id = 7, .vip = T { .wishes = T::kAutographs, .next_visit = 0, .months_to_stay = 4, .autograph_tolerance = 4 } } };
    ParkMessages messages;
    const VipSurroundings vip_surroundings;
    advance_vips(&park.world(), &set, 0, 1, &messages, &vip_surroundings);
    const auto vips = r.view<Vip>();
    REQUIRE(vips.begin() != vips.end());
    const entt::entity vip = *vips.begin();
    std::vector<entt::entity> fans;
    for (const i32 col : { 1, 1, 2, 2 })
        fans.push_back(park.guest({ col, 0 }));
    const auto signed_for = [&](entt::entity g) {
        const auto* got = r.try_get<Autographs>(g);
        return got != nullptr && std::ranges::contains(got->from, vip);
    };
    std::vector<f32> happy;
    for (const entt::entity g : fans)
        happy.push_back(r.get<Mood>(g).happiness.value);
    REQUIRE(park.run_until([&] { return std::ranges::any_of(fans, [&](entt::entity g) { return r.all_of<Watching>(g) && r.get<Watching>(g).autograph; }); }, 30));
    REQUIRE(park.run_until([&] { return std::ranges::count_if(fans, signed_for) >= 2; }, 60));
    for (usize i = 0; i < fans.size(); ++i)
        if (signed_for(fans[i]))
            CHECK(r.get<Mood>(fans[i]).happiness.value > happy[i]);
    // Signed for, they do not ask that VIP again.
    park.run_seconds(2 * kTuning.fans.poll.value);
    for (const entt::entity g : fans)
        if (signed_for(g))
            CHECK_FALSE(r.all_of<Watching>(g));
    // The VIP's next look counts the autographs given since: a quarter of their patience each.
    r.get<Mood>(vip).happiness.value = 0;
    const auto given = r.get<Vip>(vip).signatures;
    CHECK(given >= 1);
    advance_vips(&park.world(), &set, 1, kTuning.vips.look.value, &messages, &vip_surroundings);
    CHECK(r.get<Vip>(vip).patience.value == doctest::Approx(std::max(0.0f, 1.0f - static_cast<f32>(given) / 4)));
    CHECK(r.get<Vip>(vip).signatures == 0);
}

namespace
{
    /// A VIP let in at the gate on (0, 0) of a long path, walking on to its far end.
    struct VipWalk
    {
        Sandbox park;
        save::model::ObjectiveSet set;
        entt::entity vip = entt::null;

        VipWalk()
        {
            using T = save::model::VipTarget;
            park.path({ 0, 0 }, { 14, 0 });
            auto& r = park.world().registry;
            r.emplace<ParkGate>(r.create(), ParkGate { park.world().paths.find({ 0, 0, 0 }).value() });
            park.run(1);
            set.objectives = { { .difficulty = 0 } };
            set.conditions = { { .kind = save::model::ConditionKind::Vip, .id = 7, .vip = T { .next_visit = 0, .months_to_stay = 4 } } };
            ParkMessages messages;
            const VipSurroundings vip_surroundings;
            advance_vips(&park.world(), &set, 0, 1, &messages, &vip_surroundings);
            vip = *r.view<Vip>().begin();
            r.get<Vip>(vip).poll.value = 1000; // No fans of their own finding
            Stride& stride = r.get<Stride>(vip);
            stride.route = park.world().paths.route(stride.to, park.world().paths.find({ 14, 0, 0 }).value()).value();
        }

        f32 tile_of(entt::entity e)
        {
            return park.world().registry.get<Pose>(e).position.x / park.world().paths.tile_size;
        }
    };
} // namespace

TEST_CASE("a fan walks after a VIP who walks on, along the paths, and is signed once they catch up")
{
    VipWalk walk;
    auto& r = walk.park.world().registry;
    REQUIRE(walk.park.run_until([&] { return walk.tile_of(walk.vip) >= 6; }, 60));
    const entt::entity fan = walk.park.guest({ 0, 0 });
    r.emplace<Watching>(fan, Watching { .star = walk.vip, .autograph = true });
    walk.park.run(1);
    REQUIRE(r.all_of<Watching>(fan));
    CHECK(r.get<Watching>(fan).chasing);
    CHECK_FALSE(r.get<Stride>(fan).route.empty());
    const auto signed_for = [&] {
        const auto* got = r.try_get<Autographs>(fan);
        return got != nullptr && std::ranges::contains(got->from, walk.vip);
    };
    REQUIRE(walk.park.run_until(signed_for, kTuning.fans.give_up.value));
    CHECK(walk.tile_of(fan) >= 5); // Followed several tiles
    CHECK(glm::distance(r.get<Pose>(fan).position, r.get<Pose>(walk.vip).position) <= kTuning.fans.arm.value);
}

TEST_CASE("a fan gives up on a VIP too far off, out of reach on the paths, or after a while")
{
    SUBCASE("too far")
    {
        VipWalk walk;
        auto& r = walk.park.world().registry;
        REQUIRE(walk.park.run_until([&] { return walk.tile_of(walk.vip) >= 13; }, 120));
        const entt::entity fan = walk.park.guest({ 0, 0 });
        r.emplace<Watching>(fan, Watching { .star = walk.vip, .autograph = true });
        walk.park.run(1);
        CHECK_FALSE(r.all_of<Watching>(fan));
    }
    SUBCASE("no way there")
    {
        VipWalk walk;
        auto& r = walk.park.world().registry;
        walk.park.path({ 0, 3 }, { 2, 3 }); // Apart from the VIP's path
        const entt::entity fan = walk.park.guest({ 0, 3 });
        r.emplace<Watching>(fan, Watching { .star = walk.vip, .autograph = true });
        walk.park.run(1);
        CHECK_FALSE(r.all_of<Watching>(fan));
    }
    SUBCASE("after a while")
    {
        VipWalk walk;
        auto& r = walk.park.world().registry;
        const entt::entity fan = walk.park.guest({ 0, 0 });
        r.emplace<Watching>(fan, Watching { .star = walk.vip, .autograph = true, .waited = kTuning.fans.give_up });
        walk.park.run(1);
        CHECK_FALSE(r.all_of<Watching>(fan));
    }
}
