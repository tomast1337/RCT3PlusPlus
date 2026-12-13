// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/show_off.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/galleries.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/rides.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

TEST_CASE("show off: idle animals walk up to the front of a viewing gallery, two at most, and face its windows")
{
    // A path along z = 0 to 4, its last tile the gallery's, looking out (+z) into enclosure 0 beyond the fence at z = 4.
    Sandbox park;
    park.path({ 0, 0 }, { 3, 0 });
    auto& r = park.world().registry;
    const entt::entity gallery = park.flat_ride("Gallery", { 3, 0 }, 300);
    r.remove<CycleRide>(gallery);
    r.get<Attraction>(gallery).kind = AttractionKind::Gallery;
    r.emplace<Gallery>(gallery, Gallery { .enclosure = 0, .windows = 3, .window = { 0, 1 } });
    const AnimalGround ground {
        .height = [](glm::vec2) { return 0.0f; },
        .enclosure = [](glm::vec2 p) -> std::optional<i32> {
            if (p.x >= 0 && p.x < 30 && p.y >= 4 && p.y < 20)
                return 0;
            return std::nullopt;
        },
    };
    std::vector<entt::entity> herd;
    for (i32 i = 0; i < 4; ++i)
    {
        const Animal animal { .species = "zebu", .enclosure = std::optional { 0 } };
        herd.push_back(add_animal(&park.world(), &animal, { 5.0f + 4.0f * static_cast<f32>(i), 0, 15 }));
        (void)open_crate(&park.world(), herd.back());
    }

    usize most = 0;
    bool faced = false;
    std::vector<entt::entity> shown;
    rct3::simulation::park::ParkMessages messages;
    for (u32 t = 0; t < ticks(120); ++t)
    {
        (void)step_animals(&park.world(), &ground, { kTickSeconds }, &messages);
        step_show_off(&park.world(), &ground, { kTickSeconds });
        ++park.world().tick;
        usize at_once = 0;
        for (const auto [e, showing] : r.view<const ShowingOff>().each())
        {
            ++at_once;
            CHECK(showing.gallery == gallery);
            CHECK(ground.enclosure({ showing.spot.x, showing.spot.z }) == 0);
            if (!showing.there)
                continue;
            if (!std::ranges::contains(shown, e))
                shown.push_back(e);
            const Pose& pose = r.get<const Pose>(e);
            CHECK(pose.position.z == doctest::Approx(8));
            faced = faced || std::abs(std::remainder(pose.heading.value - math::atan2(0.0f, -1.0f), 6.2831853f)) < 1e-3f;
        }
        most = std::max(most, at_once);
    }
    CHECK(most == 2);
    CHECK(faced);
    CHECK(shown.size() >= 2);
    // Each goes about its day again after its turn.
    CHECK(r.view<const ShowingOff>().size() <= 2);

    // A closed gallery calls none.
    r.clear<ShowingOff>();
    r.get<Attraction>(gallery).open = false;
    for (u32 t = 0; t < ticks(60); ++t)
    {
        (void)step_animals(&park.world(), &ground, { kTickSeconds }, &messages);
        step_show_off(&park.world(), &ground, { kTickSeconds });
        ++park.world().tick;
    }
    CHECK(r.view<const ShowingOff>().empty());
}
