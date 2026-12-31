// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "park/pools/pools.hpp"
#include "simulation/import_park.hpp"
#include "simulation/sandbox.hpp"
#include "simulation/swimming.hpp"
#include "simulation/tuning.hpp"

#include <cmath>
#include <doctest/doctest.h>
#include <map>
#include <set>
#include <tuple>
#include <vector>

using namespace rct3;
using namespace rct3::simulation;

namespace
{
    /// A path along row 0; a changing room at (5, 1) opening on the paved square below it, a paved square beside
    /// that with `extra` on it, a spa pool on the other side, and three by eight squares of water below.
    const SwimPool* pool_with(Sandbox* park, rct3::park::pools::PoolExtraFit extra)
    {
        park->path({ 0, 0 }, { 5, 0 });
        rct3::park::pools::PoolMap pools;
        pools.squares.push_back({ .col = 5, .row = 2, .kind = rct3::park::pools::PoolKind::Tile });
        pools.squares.push_back({ .col = 6, .row = 2, .kind = rct3::park::pools::PoolKind::Tile });
        pools.squares.push_back({ .col = 4, .row = 2, .kind = rct3::park::pools::PoolKind::Jacuzzi });
        for (i32 row = 3; row < 11; ++row)
            for (i32 col = 4; col < 7; ++col)
                pools.squares.push_back({ .col = col, .row = row });
        pools.extras.push_back({ .symbol = "Extra", .col = 6, .row = 2, .side = rct3::park::Side { 1 }, .fit = extra });
        pools.rooms.push_back({ .col = 5, .row = 1, .side = rct3::park::Side { 0 }, .ticket = 200, .open = true });
        import_pools(&park->world(), &pools);
        const auto& r = park->world().registry;
        const auto rooms = r.view<const PoolDoor>();
        REQUIRE_FALSE(rooms.empty());
        return &r.get<SwimPool>(r.get<PoolDoor>(rooms.front()).pool);
    }
} // namespace

TEST_CASE("swimmers sit in a spa pool half a minute to a minute, and lie on a lounger a hundred seconds")
{
    Sandbox park;
    const SwimPool* pool = pool_with(&park, { .lounger = true });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 24; ++i)
        guests.push_back(park.guest({ 0, 0 }, { .swim = 0.9f, .cash = { 1000 } }));
    // How long each is to stay sitting in the spa or lying down as they get there, and the longest anyone stayed
    // (two stays in a row at one spa pool count as one, and their time in the pool can run out first).
    constexpr f32 kStep = 0.25f;
    std::map<entt::entity, f32> in_spa, lying;
    std::vector<f32> spa_stays, lounger_stays;
    f32 longest_sit = 0;
    for (i32 t = 0; t < static_cast<i32>(3 * kTuning.pools.stay.value / kStep); ++t)
    {
        park.run_seconds(kStep);
        for (const entt::entity g : guests)
        {
            const auto* swimmer = r.try_get<Swimmer>(g);
            const bool sitting = swimmer != nullptr && swimmer->in_water && std::abs(glm::distance(r.get<Pose>(g).position, pool->spa.front()) - kTuning.pools.spa_ring.value) < 0.01f;
            const bool lounging = swimmer != nullptr && swimmer->place >= 0 && swimmer->use == PoolUse::Lounge;
            for (auto [now, since, stays] : { std::tuple { sitting, &in_spa, &spa_stays }, std::tuple { lounging, &lying, &lounger_stays } })
                if (now && !since->contains(g))
                {
                    (*since)[g] = 0;
                    stays->push_back(swimmer->idle.value);
                }
                else if (now)
                    longest_sit = std::max(longest_sit, (*since)[g] += kStep);
                else
                    since->erase(g);
        }
    }
    REQUIRE_FALSE(spa_stays.empty());
    REQUIRE_FALSE(lounger_stays.empty());
    for (const f32 stay : spa_stays)
    {
        CHECK(stay >= kTuning.pools.shortest_spa.value - kStep);
        CHECK(stay <= kTuning.pools.longest_spa.value);
    }
    for (const f32 stay : lounger_stays)
        CHECK(stay == doctest::Approx(kTuning.pools.lounging.value).epsilon(0.01));
    CHECK(longest_sit >= kTuning.pools.shortest_spa.value);
}

TEST_CASE("swimmers at a pool with a shower go under it early in their swim, nearly all of them")
{
    Sandbox park;
    const SwimPool* pool = pool_with(&park, { .shower = true });
    REQUIRE(pool->extras.front().use == PoolUse::Shower);
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 12; ++i)
        guests.push_back(park.guest({ 0, 0 }, { .swim = 0.9f, .cash = { 1000 } }));
    // Who has been under it a minute into their swim.
    std::set<entt::entity> showered, swum;
    for (i32 t = 0; t < static_cast<i32>(2 * kTuning.pools.stay.value); ++t)
    {
        park.run_seconds(1);
        for (const entt::entity g : guests)
            if (const auto* swimmer = r.try_get<Swimmer>(g); swimmer != nullptr && swimmer->changed && swimmer->changing.value <= 0 && swimmer->left.value < kTuning.pools.stay.value - 60)
            {
                swum.insert(g);
                if (swimmer->showered)
                    showered.insert(g);
            }
    }
    REQUIRE(swum.size() >= 6);
    CHECK(showered.size() * 10 >= swum.size() * 8);
}

TEST_CASE("a swimmer treading water now and then splashes someone near them, who stops a moment")
{
    Sandbox park;
    pool_with(&park, { });
    auto& r = park.world().registry;
    std::vector<entt::entity> guests;
    for (i32 i = 0; i < 40; ++i)
        guests.push_back(park.guest({ 0, 0 }, { .swim = 0.9f, .cash = { 1000 } }));
    bool seen = false, stood = true;
    std::map<entt::entity, glm::vec3> splashed_at;
    for (i32 t = 0; t < static_cast<i32>(2 * kTuning.pools.stay.value / 0.1f); ++t)
    {
        park.run_seconds(0.1f);
        for (const entt::entity g : guests)
            if (const auto* swimmer = r.try_get<Swimmer>(g); swimmer != nullptr && swimmer->splashing.value > 0)
            {
                // Someone near them in the water splashed by them, stopped where they are.
                for (const entt::entity o : guests)
                    if (const auto* other = r.try_get<Swimmer>(o); o != g && other != nullptr && other->splashed.value > 0 && glm::distance(r.get<Pose>(o).position, r.get<Pose>(g).position) <= kTuning.pools.splash_reach.value)
                        seen = seen || other->in_water;
            }
        for (const entt::entity g : guests)
        {
            const auto* swimmer = r.try_get<Swimmer>(g);
            if (swimmer == nullptr || swimmer->splashed.value <= 0)
            {
                splashed_at.erase(g);
                continue;
            }
            const glm::vec3 at = r.get<Pose>(g).position;
            stood = stood && (!splashed_at.contains(g) || glm::distance(splashed_at[g], at) < 1e-4f);
            splashed_at.emplace(g, at);
        }
    }
    CHECK(seen);
    CHECK(stood);
}
