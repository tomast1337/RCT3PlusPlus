// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/terrain.hpp"

#include "park/boundary_fence.hpp"
#include "park/water/fill.hpp"
#include "park/waterfall_making.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || cost <= units::Money { } || *world->park.cash >= cost;
        }

        bool owned(const World* world, save::model::Tile t)
        {
            return world->grid.contains(t) && rct3::park::owned_outright(&world->grid.at(t));
        }

        /// What moving the ground to `cuts` costs: each part of a height unit a corner moves is paid for whole, so
        /// a step of a spray however small is never free.
        units::Money shape_cost(const World* world, std::span<const rct3::park::ground::GroundCut> cuts)
        {
            f32 moved = 0;
            for (const rct3::park::ground::GroundCut& cut : cuts)
                for (usize k = 0; k < 4; ++k)
                    moved += std::abs(cut.corners[k] - world->grid.at(cut.tile).corners[k]);
            return units::Money { static_cast<i64>(std::ceil(moved * rct3::park::ground::kShapeCost)) };
        }

        /// Of the lakes, the one holding `tile`.
        std::optional<usize> lake_at(const World* world, save::model::Tile tile)
        {
            const auto& bodies = world->water.bodies;
            const auto lake = std::ranges::find_if(bodies, [&](const save::model::WaterBody& b) { return rct3::park::water::holds(&b, tile); });
            return lake != bodies.end() ? std::optional(static_cast<usize>(lake - bodies.begin())) : std::nullopt;
        }

        save::model::Tile tile_of(const save::model::TerrainGrid* g, save::model::WorldPoint3 p)
        {
            return { static_cast<i32>(std::floor((p.x - g->origin_x) / g->tile_size_x)), static_cast<i32>(std::floor((p.z - g->origin_z) / g->tile_size_z)) };
        }

        /// Whether nothing standing on the ground keeps it from going to `ground`.
        bool ground_free(const World* world, const save::model::TerrainGrid* ground)
        {
            const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
            for (i32 r = 0; r < ground->height; ++r)
                for (i32 c = 0; c < ground->width; ++c)
                    if (const auto& was = world->grid.at(c, r).corners; was != ground->at(c, r).corners && rct3::park::ground::refuses(&holds, { c, r }, was, ground->at(c, r).corners))
                        return false;
            return true;
        }

        /// Takes on the ground `ground`: the people and paths on it follow and the items standing on it are set on its
        /// height; the lakes settle on it when `settle`. Tells the app what changed, `cost` paid for it.
        void take_ground(World* world, save::model::TerrainGrid ground, GroundChanged::By by, units::Money cost, bool settle)
        {
            const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
            const save::model::TerrainGrid was = std::exchange(world->grid, std::move(ground));
            std::optional<std::array<save::model::Tile, 2>> step;
            for (i32 r = 0; r < was.height; ++r)
                for (i32 c = 0; c < was.width; ++c)
                {
                    if (world->grid.at(c, r).corners == was.at(c, r).corners)
                        continue;
                    if (!step)
                        step = std::array { save::model::Tile { c, r }, save::model::Tile { c, r } };
                    (*step)[0] = { std::min((*step)[0].col, c), std::min((*step)[0].row, r) };
                    (*step)[1] = { std::max((*step)[1].col, c), std::max((*step)[1].row, r) };
                }
            GroundChanged changed { .by = by, .cost = cost, .water = by == GroundChanged::By::Water };
            if (settle)
            {
                // The lakes settle on the new ground from how the stroke found them; waterfalls beside it go.
                save::model::WaterLayer water = world->stroke.water;
                std::vector<save::model::Waterfall> falls = world->stroke.waterfalls;
                rct3::park::water::settle_water(&water, &falls, &world->stroke.grid, &world->grid);
                const auto same = [](const save::model::WaterBody& a, const save::model::WaterBody& b) { return a.level == b.level && std::ranges::equal(a.tris, b.tris, [](const save::model::WaterTri& x, const save::model::WaterTri& y) { return x.col == y.col && x.row == y.row && x.triangle == y.triangle && x.mask == y.mask; }); };
                changed.water = falls.size() != world->waterfalls.size() || !std::ranges::equal(water.bodies, world->water.bodies, same);
                world->water = std::move(water);
                world->waterfalls = std::move(falls);
            }
            if (step)
            {
                changed.first = (*step)[0];
                changed.last = (*step)[1];
                simulation::follow_ground(&world->sim, world->paths, &was, &world->grid, (*step)[0], (*step)[1]);
                changed.seated = rct3::park::ground::seat_followers(world->objects, &holds, &world->models, &world->grid, (*step)[0], (*step)[1]);
            }
            world->changed.ground.push_back(changed);
        }

        /// Fills the lake holding the tile under `top` again at its level, on the ground as it now is, over the tiles
        /// it held and those of `more`; never beyond, so it cannot run out through a gap the ground left.
        void refit_lake(World* world, save::model::WorldPoint3 top, std::span<const save::model::CarvedTile> more)
        {
            const save::model::Tile tile = tile_of(&world->grid, top);
            for (save::model::WaterBody& b : world->water.bodies)
            {
                if (!rct3::park::water::holds(&b, tile))
                    continue;
                const auto within = [&](save::model::Tile t) { return rct3::park::water::holds(&b, t) || std::ranges::any_of(more, [&](const save::model::CarvedTile& c) { return c.tile == t; }); };
                if (auto refilled = rct3::park::water::fill_water(&world->grid, tile, b.level, within))
                    b = std::move(*refilled);
                return;
            }
        }

        /// Where water may go: land the park owns outright with no path on the ground.
        auto water_allowed(const World* world)
        {
            return [world](save::model::Tile t) { return owned(world, t) && std::ranges::none_of(world->paths, [&](const save::model::PathTile& p) { return p.col == t.col && p.row == t.row && !p.elevation; }); };
        }

        /// Whether the ground `fall` was cut from, to go back, is the park's.
        bool fall_owned(const World* world, const save::model::Waterfall* f)
        {
            const save::model::TerrainGrid& g = world->grid;
            const auto col = static_cast<i32>(std::floor(((f->lip_left.x + f->lip_right.x) / 2 - g.origin_x) / g.tile_size_x - f->flow.x / 2));
            const auto row = static_cast<i32>(std::floor(((f->lip_left.z + f->lip_right.z) / 2 - g.origin_z) / g.tile_size_z - f->flow.z / 2));
            const auto ok = [&](save::model::Tile t) { return !g.contains(t) || rct3::park::owned_outright(&g.at(t)); };
            return ok({ col, row }) && std::ranges::all_of(f->carved, [&](const save::model::CarvedTile& c) { return ok(c.tile); });
        }

        /// Widens what `changed` covers to take in `t`; `any` says whether it covered anything yet.
        void cover(GroundChanged* changed, bool* any, save::model::Tile t)
        {
            if (!std::exchange(*any, true))
            {
                changed->first = changed->last = t;
                return;
            }
            changed->first = { std::min(changed->first.col, t.col), std::min(changed->first.row, t.row) };
            changed->last = { std::max(changed->last.col, t.col), std::max(changed->last.row, t.row) };
        }

        bool same_point(save::model::WorldPoint3 a, save::model::WorldPoint3 b)
        {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        }

    } // namespace

    Outcome check(const World* world, const ShapeGround* action)
    {
        if (action->cuts.empty() || !std::ranges::all_of(action->cuts, [&](const rct3::park::ground::GroundCut& c) { return world->grid.contains(c.tile); }))
            return std::unexpected(Refusal::Missing);
        if (!std::ranges::all_of(action->cuts, [&](const rct3::park::ground::GroundCut& c) { return owned(world, c.tile); }))
            return std::unexpected(Refusal::Forbidden);
        save::model::TerrainGrid ground = world->grid;
        for (const rct3::park::ground::GroundCut& c : action->cuts)
            ground.at(c.tile).corners = c.corners;
        if (!ground_free(world, &ground))
            return std::unexpected(Refusal::Forbidden);
        const units::Money cost = shape_cost(world, action->cuts);
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const ShapeGround* action)
    {
        const units::Money cost = shape_cost(world, action->cuts);
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        if (action->stroke == 0 || world->stroke.id != action->stroke)
            world->stroke = GroundStroke { .id = action->stroke, .grid = world->grid, .water = world->water, .waterfalls = world->waterfalls };
        save::model::TerrainGrid ground = world->grid;
        for (const rct3::park::ground::GroundCut& c : action->cuts)
            ground.at(c.tile).corners = c.corners;
        take_ground(world, std::move(ground), GroundChanged::By::Shaped, cost, true);
    }

    Outcome check(const World* world, const PaintGround* action)
    {
        const auto paints = [&](save::model::Tile t) {
            if (!owned(world, t))
                return false;
            const save::model::TerrainCell& cell = world->grid.at(t);
            return (action->cliff ? cell.cliff_style : cell.surface) != action->surface;
        };
        if (std::ranges::none_of(action->tiles, paints))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const PaintGround* action)
    {
        GroundChanged changed { .by = GroundChanged::By::Painted };
        bool any = false;
        for (const save::model::Tile t : action->tiles)
        {
            if (!owned(world, t))
                continue;
            save::model::TerrainCell& cell = world->grid.at(t);
            u8& face = action->cliff ? cell.cliff_style : cell.surface;
            if (face == action->surface)
                continue;
            face = action->surface;
            cover(&changed, &any, t);
        }
        world->changed.ground.push_back(changed);
    }

    Outcome check(const World* world, const BuyLand* action)
    {
        const units::Money price { action->what == rct3::park::LandBuy::Land ? world->model.finance.land_buy_cost : world->model.finance.rights_buy_cost };
        save::model::TerrainGrid trial = world->grid;
        const rct3::park::LandBought bought = rct3::park::buy_land(&trial, action->tiles, action->what, price, world->park.cash);
        if (bought.tiles == 0)
            return std::unexpected(bought.short_of_cash ? Refusal::CannotAfford : Refusal::Missing);
        return Checked { .cost = bought.spent };
    }

    void apply(World* world, const BuyLand* action)
    {
        const units::Money price { action->what == rct3::park::LandBuy::Land ? world->model.finance.land_buy_cost : world->model.finance.rights_buy_cost };
        const rct3::park::LandBought bought = rct3::park::buy_land(&world->grid, action->tiles, action->what, price, world->park.cash);
        if (bought.short_of_cash)
            park::cannot_pay(&world->park);
        // buy_land took no more than the cash could pay for.
        park::book(&world->park, &world->model.finance, &world->ledger_month, bought.spent, park::LedgerLine::LandPurchase, park::Charge::IfAffordable);
        GroundChanged changed { .by = GroundChanged::By::Bought, .cost = bought.spent };
        bool any = false;
        for (const save::model::Tile t : action->tiles)
            cover(&changed, &any, t);
        world->changed.ground.push_back(changed);
        world->changed.land_owned = true;
        keep_staff_in(&world->sim, &world->grid);
    }

    Outcome check(const World* world, PourWater action)
    {
        if (!world->grid.contains(action.tile))
            return std::unexpected(Refusal::Missing);
        const auto poured = rct3::park::water::pour_water(&world->water, &world->grid, action.tile, action.level, water_allowed(world));
        if (!poured)
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kWaterRefused), Refusal::Shown::Message));
        // Water that would take in a lake with waterfalls waits for those to go first.
        if (!rct3::park::water::flooded_falls(&world->water, &*poured, world->waterfalls, &world->grid).empty())
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, PourWater action)
    {
        world->water = *rct3::park::water::pour_water(&world->water, &world->grid, action.tile, action.level, water_allowed(world)); // Checked
        world->changed.ground.push_back(GroundChanged { .by = GroundChanged::By::Water, .first = action.tile, .last = action.tile, .water = true });
    }

    Outcome check(const World* world, RemoveLake action)
    {
        if (!world->grid.contains(action.tile) || !lake_at(world, action.tile))
            return std::unexpected(Refusal::Missing);
        if (!water_allowed(world)(action.tile))
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kWaterRefused), Refusal::Shown::Message));
        return Checked { };
    }

    void apply(World* world, RemoveLake action)
    {
        save::model::TerrainGrid ground = world->grid;
        if (rct3::park::water::remove_lake(&world->water, &world->waterfalls, &ground, action.tile))
            take_ground(world, std::move(ground), GroundChanged::By::Water, { }, false);
    }

    Outcome check(const World* world, MakeWaterfall action)
    {
        const auto upper = world->grid.contains(action.upper) ? lake_at(world, action.upper) : std::nullopt;
        const auto lower = world->grid.contains(action.lower) ? lake_at(world, action.lower) : std::nullopt;
        if (!upper || !lower)
            return std::unexpected(Refusal::Missing);
        const auto fall = rct3::park::make_waterfall(&world->grid, world->water.bodies, *upper, *lower, action.upper, action.lower);
        if (!fall)
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(fall.error()), Refusal::Shown::Message));
        // The spillway is cut where nothing holds the ground.
        save::model::TerrainGrid ground = world->grid;
        rct3::park::cut_spillway(&ground, &*fall);
        if (!ground_free(world, &ground))
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(rct3::park::kWaterfallLandUnsuitable), Refusal::Shown::Message));
        return Checked { };
    }

    void apply(World* world, MakeWaterfall action)
    {
        const save::model::Waterfall fall = *rct3::park::make_waterfall(&world->grid, world->water.bodies, *lake_at(world, action.upper), *lake_at(world, action.lower), action.upper, action.lower); // Checked
        save::model::TerrainGrid ground = world->grid;
        rct3::park::cut_spillway(&ground, &fall);
        take_ground(world, std::move(ground), GroundChanged::By::Water, { }, false);
        // The higher lake spreads into its spillway.
        refit_lake(world, fall.top, fall.carved);
        world->waterfalls.push_back(fall);
    }

    Outcome check(const World* world, const RemoveWaterfalls* action)
    {
        const auto asked = [&](const save::model::Waterfall& f) { return std::ranges::any_of(action->tops, [&](const save::model::WorldPoint3& p) { return same_point(p, f.top); }); };
        if (std::ranges::none_of(world->waterfalls, asked))
            return std::unexpected(Refusal::Missing);
        // The ground their spillways were cut from goes back, so must be the park's.
        if (!std::ranges::all_of(world->waterfalls, [&](const save::model::Waterfall& f) { return !asked(f) || fall_owned(world, &f); }))
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(rct3::park::kWaterfallDeleteNotOwned), Refusal::Shown::Message));
        return Checked { };
    }

    void apply(World* world, const RemoveWaterfalls* action)
    {
        save::model::TerrainGrid ground = world->grid;
        std::vector<save::model::WorldPoint3> gone;
        std::erase_if(world->waterfalls, [&](const save::model::Waterfall& f) {
            if (std::ranges::none_of(action->tops, [&](const save::model::WorldPoint3& p) { return same_point(p, f.top); }))
                return false;
            rct3::park::restore_spillway(&ground, &f);
            gone.push_back(f.top);
            return true;
        });
        take_ground(world, std::move(ground), GroundChanged::By::Water, { }, false);
        // Each lake draws back out of the spillway it had spread into.
        for (const save::model::WorldPoint3& top : gone)
            refit_lake(world, top, { });
    }

} // namespace rct3::simulation::actions
