// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/guests.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3::simulation;
namespace units = rct3::units;

namespace
{
    usize litter(Sandbox* park)
    {
        return park->world().registry.view<Litter>().size();
    }
} // namespace

TEST_CASE("a guest drinks up a bite at a time, then holds their cup a while before pocketing it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    park.shop("Drinks", Product::Drink, { 0, 0 }, 100);
    const auto g = park.guest({ 0, 0 }, { .thirst = 0.9f, .happiness = 1 });
    auto& r = park.world().registry;
    CHECK(park.run_until([&] { return r.all_of<Carried>(g); }, 5));
    CHECK(r.get<Needs>(g).thirst.value > 0.8f); // Not drunk yet
    const f32 drinking = static_cast<f32>(kTuning.eating.bites) * kTuning.eating.bite.value;
    park.run_seconds(drinking / 2);
    CHECK(r.get<Needs>(g).thirst.value < 0.8f);
    CHECK(r.get<Needs>(g).thirst.value > 0.1f);
    CHECK(park.run_until([&] { return r.get<Carried>(g).bites == 0; }, drinking));
    CHECK(r.get<Needs>(g).thirst.value < 0.05f);
    CHECK(r.get<Carried>(g).held);
    CHECK(park.run_until([&] { return !r.get<Carried>(g).held; }, builtin_mood_tuning().carry.value + 5));
    CHECK(r.get<Carried>(g).pocketed == 1);
    CHECK(litter(&park) == 0);
}

TEST_CASE("food takes its own figure off a guest's hunger, however hungry they are, and what makes thirsty adds to their thirst")
{
    for (const f32 hunger : { 0.75f, 0.95f })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        const auto stall = park.shop("Burgers", Product::Food, { 0, 0 }, 100);
        auto& r = park.world().registry;
        r.get<Shop>(stall).menu = { { .product = Product::Food, .price = { 100 }, .effects = std::array { 0.25f, -0.2f } } };
        const auto g = park.guest({ 0, 0 }, { .thirst = 0.1f, .hunger = hunger });
        CHECK(park.run_until([&] { return r.all_of<Carried>(g) && r.get<Carried>(g).bites == 0; }, 60));
        CHECK(r.get<Attraction>(stall).customers == 1);
        CHECK(r.get<Needs>(g).hunger.value == doctest::Approx(hunger - 0.25f).epsilon(0.05));
        CHECK(r.get<Needs>(g).thirst.value == doctest::Approx(0.3f).epsilon(0.05));
    }
}

TEST_CASE("a drink takes away no more thirst than there is")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    const auto stall = park.shop("Drinks", Product::Drink, { 0, 0 }, 100);
    auto& r = park.world().registry;
    r.get<Shop>(stall).menu = { { .product = Product::Drink, .price = { 100 }, .effects = std::array { 0.0f, 0.8f } } };
    const auto g = park.guest({ 0, 0 }, { .thirst = 0.75f });
    CHECK(park.run_until([&] { return r.all_of<Carried>(g) && r.get<Carried>(g).bites == 0; }, 60));
    CHECK(r.get<Needs>(g).thirst.value >= 0);
    CHECK(r.get<Needs>(g).thirst.value < 0.05f);
}

TEST_CASE("a drink whose own figure is nothing leaves a guest as thirsty, one whose figure is not known takes it all")
{
    for (const bool known : { true, false })
    {
        CAPTURE(known);
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        const auto stall = park.shop("Drinks", Product::Drink, { 0, 0 }, 100);
        auto& r = park.world().registry;
        Ware ware { .product = Product::Drink, .price = { 100 } };
        if (known)
            ware.effects = std::array { 0.0f, 0.0f };
        r.get<Shop>(stall).menu = { ware };
        const auto g = park.guest({ 0, 0 }, { .thirst = 0.75f });
        CHECK(park.run_until([&] { return r.all_of<Carried>(g) && r.get<Carried>(g).bites == 0; }, 60));
        CHECK((r.get<Needs>(g).thirst.value >= 0.75f) == known);
    }
}

TEST_CASE("an empty in hand goes in a pocket when buying more, and on the path once both are full")
{
    for (const u8 pocketed : { u8 { 0 }, Carried::kPockets })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        park.shop("Drinks", Product::Drink, { 0, 0 }, 100);
        const auto g = park.guest({ 0, 0 }, { .thirst = 0.9f, .happiness = 1 });
        auto& r = park.world().registry;
        r.emplace<Carried>(g, Carried { .kind = 0, .food = true, .pocketed = pocketed });
        CHECK(park.run_until([&] { return r.get<Carried>(g).bites > 0; }, 5));
        CHECK(r.get<Carried>(g).pocketed == (pocketed == 0 ? 1 : Carried::kPockets));
        CHECK(litter(&park) == (pocketed == 0 ? 0 : 1));
    }
}

TEST_CASE("guests with empties and no bin drop them now and then, far less often with guards about")
{
    const auto dropped = [](i32 guards) {
        Sandbox park;
        park.path({ 0, 0 }, { 4, 0 });
        auto& r = park.world().registry;
        for (i32 i = 0; i < 40; ++i)
            r.emplace<Carried>(park.guest({ i % 5, 0 }, { .happiness = 1 }), Carried { .pocketed = Carried::kPockets });
        for (i32 i = 0; i < guards; ++i)
            park.staff(StaffRole::Guard, { i % 5, 0 });
        park.run_seconds(builtin_mood_tuning().drop.value > 0 ? static_cast<f32>(1 / builtin_mood_tuning().drop.value) : 0);
        return litter(&park);
    };
    const usize unguarded = dropped(0);
    CHECK(unguarded > 10);
    CHECK(unguarded > 4 * dropped(20));
}

TEST_CASE("a guest puts every empty they have in a bin on their tile, while it has room")
{
    for (const f32 room : { 40.0f, 2.0f, 0.0f })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        const auto bin = park.item(PathItemKind::Bin, { 0, 0 }, room);
        const auto g = park.guest({ 0, 0 });
        auto& r = park.world().registry;
        r.emplace<Carried>(g, Carried { .pocketed = Carried::kPockets });
        park.run_seconds(1);
        CHECK(r.get<Bin>(bin).contents == std::min(room, 3.0f));
        CHECK(r.all_of<Carried>(g) == (room < 3));
        CHECK(r.all_of<Gesture>(g) == (room > 0));
        CHECK(litter(&park) == 0); // A full bin is passed by
    }
}

TEST_CASE("a handyman sweeps up the litter and empties the bins on their way")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    park.litter({ 5, 0 }, 3).litter({ 2, 0 });
    const auto bin = park.item(PathItemKind::Bin, { 3, 0 });
    auto& r = park.world().registry;
    r.get<Bin>(bin).contents = 30;
    park.staff(StaffRole::Handyman, { 0, 0 });
    CHECK(park.run_until([&] { return litter(&park) == 0 && r.get<Bin>(bin).contents == 0; }, 300));
}

TEST_CASE("a handyman passing a bin with a single piece in it empties it")
{
    Sandbox park;
    park.path({ 0, 0 }, { 5, 0 });
    const auto bin = park.item(PathItemKind::Bin, { 3, 0 });
    auto& r = park.world().registry;
    r.get<Bin>(bin).contents = 1;
    const auto handyman = park.staff(StaffRole::Handyman, { 0, 0 });
    CHECK(park.run_until([&] { return r.get<Bin>(bin).contents == 0; }, 300));
    CHECK(r.get<Staff>(handyman).emptied == 1);
}

TEST_CASE("an angry guest breaks what stands by them unless a guard is near, and a handyman mends it")
{
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        const auto bench = park.item(PathItemKind::Bench, { 0, 0 });
        park.guest({ 0, 0 }, { .happiness = 0 });
        park.staff(StaffRole::Guard, { 0, 0 });
        park.run_seconds(900);
        CHECK_FALSE(park.world().registry.get<PathItem>(bench).broken);
    }
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    std::vector<entt::entity> benches;
    for (i32 i = 0; i < 3; ++i)
        benches.push_back(park.item(PathItemKind::Bench, { 0, 0 }));
    const auto vandal = park.guest({ 0, 0 }, { .happiness = 0 });
    auto& r = park.world().registry;
    const auto broken = [&](entt::entity b) { return r.get<PathItem>(b).broken; };
    CHECK(park.run_until([&] { return std::ranges::all_of(benches, broken); }, 3000));
    // Three broken lately: the player is told, once.
    CHECK(r.ctx().get<Vandalism>().broken == 3);
    CHECK(r.ctx().get<Vandalism>().warnings == 1);
    r.get<Mood>(vandal).happiness.value = 1;
    // A mechanic leaves them be; a handyman mends them, and counts each.
    park.staff(StaffRole::Mechanic, { 0, 0 });
    park.run_seconds(60);
    CHECK(std::ranges::all_of(benches, broken));
    const auto handyman = park.staff(StaffRole::Handyman, { 0, 0 });
    CHECK(park.run_until([&] { return std::ranges::none_of(benches, broken); }, 60));
    CHECK(r.get<Staff>(handyman).mended == 3);
}

TEST_CASE("a handyman steps over to a broken bench beside them, whichever side")
{
    for (const i32 side : { -1, 1 })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 6, 0 });
        auto& r = park.world().registry;
        const auto bench = park.item(PathItemKind::Bench, { 3 + side, 0 });
        r.get<PathItem>(bench).broken = true;
        park.staff(StaffRole::Handyman, { 3, 0 });
        CHECK(park.run_until([&] { return !r.get<PathItem>(bench).broken; }, 15));
    }
}

TEST_CASE("a handyman told to leave broken things does, and still sweeps; replacing puts all back at their price")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    auto& r = park.world().registry;
    std::vector<entt::entity> benches;
    for (u64 i = 1; i <= 3; ++i)
    {
        benches.push_back(park.item(PathItemKind::Bench, { 0, 0 }));
        r.get<PathItem>(benches.back()).broken = true;
        r.get<PathItem>(benches.back()).object = i;
    }
    park.litter({ 0, 0 }, 2);
    const auto handyman = park.staff(StaffRole::Handyman, { 0, 0 });
    r.get<Staff>(handyman).tasks |= kLeaveBrokenTask;
    CHECK(park.run_until([&] { return litter(&park) == 0; }, 60));
    park.run_seconds(60);
    CHECK(std::ranges::all_of(benches, [&](entt::entity b) { return r.get<PathItem>(b).broken; }));
    CHECK(r.get<Staff>(handyman).mended == 0);

    const Replacement due = replacement(&park.world(), [](u64 object) { return units::Money { static_cast<i64>(object) * 100 }; });
    CHECK(due.items == 3);
    CHECK(due.cost == units::Money { 600 });
    replace_broken(&park.world());
    CHECK(std::ranges::none_of(benches, [&](entt::entity b) { return r.get<PathItem>(b).broken; }));
    CHECK(replacement(&park.world(), [](u64) { return units::Money { 1 }; }).items == 0);
}

TEST_CASE("a guest looking round on a dirty path thinks so and loses a step of happiness, sick there as much")
{
    for (const bool sick : { false, true })
    {
        Sandbox park;
        park.path({ 0, 0 }, { 0, 0 });
        park.litter({ 0, 0 }, 5);
        auto& r = park.world().registry;
        if (sick)
            r.get<Litter>(r.view<Litter>().front()).vomit = true;
        const auto g = park.guest({ 0, 0 }, { .happiness = 0.5f });
        const auto happiness = [&] { return r.get<Mood>(g).happiness.value; };
        const ThoughtKind kind = sick ? ThoughtKind::Vomit : ThoughtKind::Litter;
        const auto thought = [&] {
            const auto* thoughts = r.try_get<Thoughts>(g);
            return thoughts != nullptr && std::ranges::contains(thoughts->recent, kind, &Thought::kind);
        };
        // Standing on it does nothing to them until they look round; then it takes one step at once.
        f32 was = happiness();
        REQUIRE(park.run_until(
            [&] {
                if (thought())
                    return true;
                was = happiness();
                return false;
            },
            2 * kTuning.surroundings.look.value + 60));
        CHECK(was - happiness() == doctest::Approx(kTuning.surroundings.dirt_gloom.value).epsilon(0.05));
        // Until the next look, standing there takes no more for the dirt.
        const f32 after = happiness();
        park.run_seconds(kTuning.surroundings.look.value / 2);
        CHECK(after - happiness() < kTuning.surroundings.dirt_gloom.value / 2);
    }
}

TEST_CASE("litter counts against the rating once it has lain a while")
{
    Sandbox park;
    park.path({ 0, 0 }, { 0, 0 });
    park.litter({ 0, 0 }, 2);
    auto& r = park.world().registry;
    CHECK(old_litter(&park.world()) == 0);
    r.get<Litter>(r.view<Litter>().front()).age.value = 1000;
    CHECK(old_litter(&park.world()) == 1);
}

TEST_CASE("a handyman given a patrol keeps to it and sweeps it, and leaves the litter outside")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    park.litter({ 2, 0 }, 3).litter({ 8, 0 }, 3);
    auto& r = park.world().registry;
    const auto handyman = park.staff(StaffRole::Handyman, { 0, 0 });
    r.emplace<staff::Patrol>(handyman, staff::Patrol { { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 } } });
    const auto& nodes = park.world().paths.nodes();
    i32 furthest = 0;
    park.run_until(
        [&] {
            furthest = std::max(furthest, nodes[r.get<Stride>(handyman).to.value].tile.col);
            return false;
        },
        600);
    CHECK(furthest <= 3);
    const auto view = r.view<const Litter>();
    CHECK(std::ranges::none_of(view, [&](entt::entity e) { return nodes[view.get<const Litter>(e).node.value].tile.col == 2; }));
    CHECK(std::ranges::count_if(view, [&](entt::entity e) { return nodes[view.get<const Litter>(e).node.value].tile.col == 8; }) == 3);
}

TEST_CASE("paths no handyman patrols are counted once every handyman has a patrol")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    auto& r = park.world().registry;
    const auto a = park.staff(StaffRole::Handyman, { 0, 0 });
    const auto b = park.staff(StaffRole::Handyman, { 9, 0 });
    CHECK(staff::uncovered_paths(&park.world(), StaffRole::Handyman) == 0);
    r.emplace<staff::Patrol>(a, staff::Patrol { { { 0, 0 }, { 1, 0 }, { 2, 0 } } });
    CHECK(staff::uncovered_paths(&park.world(), StaffRole::Handyman) == 0); // b still walks everywhere
    r.emplace<staff::Patrol>(b, staff::Patrol { { { 8, 0 }, { 9, 0 } } });
    CHECK(staff::uncovered_paths(&park.world(), StaffRole::Handyman) == 5);
    CHECK(staff::uncovered_paths(&park.world(), StaffRole::Mechanic) == 0);
}

TEST_CASE("a patrol is painted a brush at a time, filled to its box, and shared by those on one zone")
{
    Sandbox park;
    park.path({ 0, 0 }, { 9, 0 });
    auto& r = park.world().registry;
    const auto a = park.staff(StaffRole::Handyman, { 0, 0 });
    const auto b = park.staff(StaffRole::Handyman, { 9, 0 });
    const auto c = park.staff(StaffRole::Handyman, { 5, 0 });

    staff::paint_patrol(&r, a, { 5, 5 }, 3, true);
    CHECK(r.get<staff::Patrol>(a).tiles.size() == 9);
    staff::paint_patrol(&r, a, { 5, 5 }, 1, false);
    CHECK(r.get<staff::Patrol>(a).tiles.size() == 8);
    CHECK_FALSE(r.get<staff::Patrol>(a).covers({ 5, 5, 0 }));
    staff::fill_patrol(&r, a);
    CHECK(r.get<staff::Patrol>(a).tiles.size() == 9);
    staff::paint_patrol(&r, a, { 5, 5 }, 5, false);
    CHECK_FALSE(r.all_of<staff::Patrol>(a)); // Nothing left: the whole park again

    // Two on one zone: painting either paints both; one more joining takes its tiles; leaving keeps their own.
    staff::join_zone(&r, a, 1);
    staff::join_zone(&r, b, 1);
    staff::paint_patrol(&r, b, { 2, 0 }, 1, true);
    CHECK(r.get<staff::Patrol>(a).covers({ 2, 0, 0 }));
    staff::join_zone(&r, c, 1);
    CHECK(r.get<staff::Patrol>(c).tiles == r.get<staff::Patrol>(b).tiles);
    staff::join_zone(&r, c, 0);
    staff::paint_patrol(&r, a, { 3, 0 }, 1, true);
    CHECK(r.get<staff::Patrol>(b).covers({ 3, 0, 0 }));
    CHECK_FALSE(r.get<staff::Patrol>(c).covers({ 3, 0, 0 }));

    // On a zone not painted yet, a handyman still sweeps the whole park.
    const auto d = park.staff(StaffRole::Handyman, { 7, 0 });
    staff::join_zone(&r, d, 2);
    for (const auto e : { a, b, c })
        r.remove<staff::Patrol>(e);
    park.litter({ 7, 0 }, 2);
    CHECK(park.run_until([&] { return r.view<Litter>().empty(); }, 120));
}
