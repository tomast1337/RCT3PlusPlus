// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/paths.hpp"

#include "park/boundary_fence.hpp"
#include "park/edge_walls.hpp"
#include "park/item_category.hpp"
#include "park/path/clearance.hpp"
#include "park/path/decks.hpp"
#include "park/path/drag.hpp"
#include "park/path/styles.hpp"
#include "park/queue_lines.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/scenery.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <string_view>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {

        /// The park's style named `name`, a queue's when `queue`.
        std::optional<const rct3::park::path::PathStyle&> style_named(const World* world, std::string_view name, bool queue)
        {
            const auto found = std::ranges::find_if(world->path_styles, [&](const rct3::park::path::PathStyle& s) { return s.queue == queue && s.name == name; });
            return found != world->path_styles.end() ? std::optional<const rct3::park::path::PathStyle&>(*found) : std::nullopt;
        }

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || cost <= units::Money { } || *world->park.cash >= cost;
        }

        /// Gives the raised paths on `tiles` and beside them the pieces their neighbours call for now.
        void refresh_around(World* world, std::span<const save::model::Tile> tiles)
        {
            const rct3::park::EdgeWalls walls = rct3::park::edge_walls(world->objects, &world->models, &world->grid);
            for (const save::model::Tile t : tiles)
                (void)rct3::park::path::refresh_decks(world->paths, &world->objects, &world->grid, world->path_styles, t.col - 1, t.row - 1, t.col + 1, t.row + 1, walls);
        }

        /// Has the simulation take `gone` away and bring the paths saved under `laid` in.
        void relay(World* world, std::span<const u64> laid, std::span<const save::model::PathTile> gone)
        {
            std::vector<save::model::PathTile> now;
            std::ranges::copy_if(world->paths, std::back_inserter(now), [&](const save::model::PathTile& p) { return std::ranges::contains(laid, p.id); });
            rct3::park::path::SolidTiles obstacles = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
            rct3::park::path::add_path_decks(&obstacles, world->paths, &world->grid);
            change_paths(&world->sim, now, gone, &world->grid, &world->rides, &world->pools, world->pool_extras, world->water.bodies, &obstacles);
        }

        /// What taking paths away pays back and costs: the paths standing among those named, and what guests use on
        /// the tiles they leave without a path.
        struct Removal
        {
            std::vector<u64> paths { };
            std::vector<u64> items { };
            units::Money back { }; ///< For the paths
            units::Money items_cost { };
            bool unowned = false; ///< Some named were left, on land the park does not own
        };

        Removal removal(const World* world, std::span<const u64> ids)
        {
            Removal out;
            std::vector<save::model::Tile> bare;
            for (const u64 id : ids)
            {
                const auto p = std::ranges::find(world->paths, id, &save::model::PathTile::id);
                if (p == world->paths.end() || std::ranges::contains(out.paths, id))
                    continue;
                // As laying them is refused there, so is taking them away.
                if (!world->grid.contains(p->col, p->row) || !rct3::park::owned_outright(&world->grid.at(p->col, p->row)))
                {
                    out.unowned = true;
                    continue;
                }
                out.paths.push_back(id);
                if (const auto style = rct3::park::path::laid_style(world->path_styles, &*p))
                    out.back += rct3::park::laid_price(&*p, &world->grid, style->piece_cost);
                if (std::ranges::all_of(world->paths, [&](const save::model::PathTile& o) { return o.col != p->col || o.row != p->row || std::ranges::contains(ids, o.id); }))
                    bare.push_back({ p->col, p->row });
            }
            for (const save::model::PlacedObject& o : world->objects)
            {
                if (o.hidden || !std::ranges::contains(bare, save::model::Tile { o.col, o.row }))
                    continue;
                const auto model = world->models.find(rct3::park::object::model_ref(&o));
                if (model == world->models.end() || model->second.category < std::to_underlying(rct3::park::ItemCategory::LitterBin) || model->second.category > std::to_underlying(rct3::park::ItemCategory::PathFeature))
                    continue;
                out.items.push_back(o.id);
                out.items_cost += units::Money { model->second.removal_cost };
            }
            return out;
        }

    } // namespace

    Outcome check(const World* world, const LayPath* action)
    {
        const auto style = style_named(world, action->style, action->trail.queue);
        if (!style || action->steps.empty())
            return std::unexpected(Refusal::Missing);
        rct3::park::FootpathBuilder b = action->trail;
        b.heading = action->steps.front().heading;
        b.slope = action->steps.front().slope;
        rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        rct3::park::path::add_enclosures(&solids, &world->enclosures, &world->grid);
        if (rct3::park::lay_problem(&b, &world->grid, world->paths, solids) != rct3::park::LayProblem::None)
            return std::unexpected(Refusal::Forbidden);
        const units::Money cost = rct3::park::path::route_price(action->steps, &action->trail, &world->grid, world->paths, style->piece_cost);
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const LayPath* action)
    {
        const auto named = style_named(world, action->style, action->trail.queue);
        const rct3::park::path::PathStyle& style = *named; // Checked
        rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        rct3::park::path::add_enclosures(&solids, &world->enclosures, &world->grid);
        LaidPaths laid { .by = action->steps.size() > 1 ? LaidPaths::By::Route : LaidPaths::By::Click, .trail = action->trail, .pieces = { }, .changed = { }, .railed = { } };
        rct3::park::FootpathBuilder& b = laid.trail;
        std::vector<save::model::Tile> around;
        for (const rct3::park::path::RouteStep& step : action->steps)
        {
            b.heading = step.heading;
            b.slope = step.slope;
            const auto piece = rct3::park::next_piece(&b, &world->grid);
            if (!piece || rct3::park::lay_problem(&b, &world->grid, world->paths, solids) != rct3::park::LayProblem::None)
                break;
            const bool there = rct3::park::same_piece_at(world->paths, *piece, &b).has_value();
            const units::Money cost = there ? units::Money { } : rct3::park::piece_price(*piece, &world->grid, style.piece_cost);
            // Paid before the ground is cut; walking over the same piece costs nothing.
            if (!there && !park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
                break;
            const u64 id = new_object_id(world);
            if (!there && piece->cut)
                rct3::park::cut_down(&world->grid, *piece, b.heading);
            if (!rct3::park::lay_path(&b, &world->paths, *piece, style.name, id, piece->ground ? 0 : id + 1))
            {
                laid.pieces.push_back({ .piece = *piece, .path = { }, .cost = { } });
                continue;
            }
            laid.pieces.push_back({ .piece = *piece, .path = id, .cost = cost });
            if (!piece->ground)
                world->objects.push_back(rct3::park::path::deck_object(&style, &world->paths.back(), world->paths, &world->grid, id + 1));
            // The queue tile laid before may now open towards this one.
            std::vector<u64> changed { id };
            if (b.trail.size() > 1 && b.trail[b.trail.size() - 2].laid != 0)
                changed.push_back(b.trail[b.trail.size() - 2].laid);
            if (b.queue)
            {
                save::model::PathTile& queue = world->paths.back();
                queue.surface_colours = std::array<i32, 3> { };
                // A line's railing is its ride's fence; a queue of no ride yet has the plain one.
                if (queue.queue->fence_symbol.empty())
                {
                    queue.queue->fence_symbol = rct3::park::kPlainQueueRailing;
                    queue.queue->fence_overlay = rct3::park::kPlainQueueRailingOverlay;
                }
            }
            const rct3::park::LaidJoin joined = rct3::park::join_laid(&world->rides, &world->paths, &world->grid, *piece, new_object_id(world));
            for (const save::model::PathTile& p : world->paths)
                if (joined.line && p.queue && p.queue->queue_line_ref == *joined.line && !std::ranges::contains(changed, p.id))
                    changed.push_back(p.id);
            for (const usize i : joined.turned)
                if (!std::ranges::contains(changed, world->paths[i].id))
                    changed.push_back(world->paths[i].id);
            // Raised queue tiles whose line changed take new pieces too.
            for (const u64 c : changed)
                if (const auto at = std::ranges::find(world->paths, c, &save::model::PathTile::id); at != world->paths.end())
                    around.push_back({ at->col, at->row });
            if (b.queue || !joined.turned.empty())
                for (const u64 c : changed)
                    if (!std::ranges::contains(laid.railed, c))
                        laid.railed.push_back(c);
            for (const u64 c : changed)
                if (!std::ranges::contains(laid.changed, c))
                    laid.changed.push_back(c);
        }
        if (laid.pieces.empty())
            return;
        refresh_around(world, around);
        relay(world, laid.changed, { });
        world->changed.laid_paths.push_back(std::move(laid));
    }

    Outcome check(const World* world, const PaintPaths* action)
    {
        const auto style = style_named(world, action->style, false);
        if (!style)
            return std::unexpected(Refusal::Missing);
        rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        rct3::park::path::add_enclosures(&solids, &world->enclosures, &world->grid);
        const rct3::park::path::DragPlan plan = rct3::park::path::plan_drag(action->area, &world->grid, world->paths, solids);
        if (plan.lay.empty())
            return std::unexpected(Refusal::NothingToDo);
        const units::Money cost { static_cast<i64>(plan.lay.size()) * style->piece_cost.value };
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const PaintPaths* action)
    {
        const auto named = style_named(world, action->style, false);
        const rct3::park::path::PathStyle& style = *named; // Checked
        rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        rct3::park::path::add_enclosures(&solids, &world->enclosures, &world->grid);
        const rct3::park::path::DragPlan plan = rct3::park::path::plan_drag(action->area, &world->grid, world->paths, solids);
        const units::Money cost { static_cast<i64>(plan.lay.size()) * style.piece_cost.value };
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        LaidPaths laid { .by = LaidPaths::By::Stroke, .trail = { }, .pieces = { }, .changed = { }, .railed = { } };
        u64 id = new_object_id(world);
        for (const save::model::Tile spot : plan.lay)
        {
            world->paths.push_back(rct3::park::ground_path(spot, style.name, id));
            laid.pieces.push_back({ .piece = { .spot = spot, .start = 0, .end = 0, .ground = true, .cut = false, .tunnel = false }, .path = id, .cost = style.piece_cost });
            laid.changed.push_back(id++);
        }
        refresh_around(world, plan.lay);
        relay(world, laid.changed, { });
        world->changed.laid_paths.push_back(std::move(laid));
    }

    Outcome check(const World* world, const RemovePaths* action)
    {
        const Removal r = removal(world, action->paths);
        if (r.paths.empty() && r.unowned)
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kPathNotOwnedKey), Refusal::Shown::Message));
        if (r.paths.empty())
            return std::unexpected(Refusal::Missing);
        const units::Money cost = r.items_cost - r.back;
        if (!affordable(world, cost))
            return std::unexpected(Refusal(Refusal::CannotAfford, std::string(park::kCannotPayKey), Refusal::Shown::Box));
        return Checked { .cost = cost };
    }

    void apply(World* world, const RemovePaths* action)
    {
        const Removal r = removal(world, action->paths);
        // The money back first, so what the items cost is paid whenever the sum can be.
        park::book(&world->park, &world->model.finance, &world->ledger_month, -r.back, park::LedgerLine::Landscaping, park::Charge::IfAffordable);
        TakenPaths taken { .paths = { }, .items_paid = { } };
        if (!r.items.empty())
        {
            const RemoveScenery items { .objects = r.items };
            if (check(world, &items))
            {
                apply(world, &items);
                world->changed.taken_scenery.back().by = TakenScenery::By::WithPaths;
                taken.items_paid = r.items_cost;
            }
        }
        std::vector<save::model::PathTile> gone;
        std::vector<save::model::Tile> around;
        for (const u64 id : r.paths)
        {
            const auto at = std::ranges::find(world->paths, id, &save::model::PathTile::id);
            save::model::PathTile p = std::move(*at);
            world->paths.erase(at);
            if (p.elevation)
                if (const auto deck = std::ranges::find(world->objects, p.elevation->scenery_ref, &save::model::PlacedObject::id); deck != world->objects.end())
                    deck->hidden = true;
            if (p.queue && p.queue->queue_line_ref != 0)
                for (save::model::Ride& ride : world->rides.rides)
                    for (save::model::Station& station : ride.stations)
                        if (station.queue_line == p.queue->queue_line_ref)
                            station.queue_tiles = std::max(station.queue_tiles - 1, 0);
            const auto style = rct3::park::path::laid_style(world->path_styles, &p);
            taken.paths.push_back({ .path = p, .back = style ? rct3::park::laid_price(&p, &world->grid, style->piece_cost) : units::Money { } });
            around.push_back({ p.col, p.row });
            gone.push_back(std::move(p));
        }
        // A raised piece beside may lose a joined side.
        refresh_around(world, around);
        relay(world, { }, gone);
        world->changed.taken_paths.push_back(std::move(taken));
    }

} // namespace rct3::simulation::actions
