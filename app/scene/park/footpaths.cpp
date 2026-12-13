// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/footpaths.hpp"

#include "config/game/options.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/camera.hpp"
#include "park/ground/queues.hpp"
#include "park/object/pick.hpp"
#include "park/object/placement.hpp"
#include "park/path/decks.hpp"
#include "park/queue_fences.hpp"
#include "park/queue_lines.hpp"
#include "park/support/columns.hpp"
#include "profiling/profiler.hpp"
#include "scene/ghosts.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/supports.hpp"
#include "scene/park/view.hpp"
#include "scene/track/trains.hpp"
#include "simulation/import_park.hpp"
#include "ui/extra_skins.hpp"
#include "ui/money_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        constexpr std::array<std::string_view, 2> kIconFiles { rct3::park::path::kPathIconFile, rct3::park::path::kQueueIconFile };
        /// Of the next piece over the paths already laid, so the two never fight for the same depth.
        constexpr f32 kGhostLift = 0.02f;
        /// Of the arrow over the next piece, so it shows over the piece's own picture.
        constexpr f32 kArrowLift = 0.04f;
        constexpr std::string_view kNoMoney = "PlaceObject_NotEnoughMoney";
        constexpr std::string_view kPickStart = "Rct3pp_Paths_PickStart";
        constexpr std::string_view kNotOwned = "Rct3pp_Paths_NotOwned";
        constexpr std::string_view kOffMap = "Rct3pp_Paths_OffMap";
        constexpr std::string_view kUnderground = "Rct3pp_Paths_Underground";
        constexpr std::string_view kOccupied = "Rct3pp_Paths_Occupied";
        constexpr std::string_view kBlocked = "Rct3pp_Paths_Blocked";
        /// How fast the following camera closes on the next piece, per second, and how near counts as there.
        constexpr f32 kFollowRate = 6;
        constexpr f32 kFollowNear = 0.05f;
        constexpr std::string_view kNoRoute = "Rct3pp_Paths_NoRoute";

        std::optional<ui::screens::build::FootpathPanel&> panel_of(const ParkScene* scene)
        {
            return scene->desktop->root().find_as<ui::screens::build::FootpathPanel>(kFootpathPanelName);
        }

        bool chosen_queue(const ParkFootpaths* f)
        {
            return f->style && *f->style < f->styles.size() && f->styles[*f->style].queue;
        }

        ui::Currency currency_of(const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
        {
            return ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
        }

        std::u16string name_of(const ui::InterfaceAssets* assets, const rct3::park::path::PathStyle* style)
        {
            const std::u16string_view text = assets->strings->get(style->name_text);
            return text.empty() ? std::u16string(style->name.begin(), style->name.end()) : std::u16string(text);
        }

        /// The price of a piece of `style` on the ground.
        units::Money next_cost(const rct3::park::path::PathStyle* style)
        {
            return rct3::park::piece_cost(style->piece_cost, false, 0);
        }

        /// The price of `piece` in `style`, dearer the higher it is raised.
        units::Money piece_price(const rct3::park::path::PathStyle* style, const rct3::park::NextPiece* piece, const save::model::TerrainGrid* grid)
        {
            return rct3::park::piece_price(*piece, grid, style->piece_cost);
        }

        bool offered(const rct3::park::BuildOffer* offer, const rct3::park::path::PathStyle* style)
        {
            return offer->offers_path(style->name, style->names_category);
        }

        /// The panel's choices: the path styles the park offers, then its queue styles.
        std::pair<std::vector<ui::screens::build::FootpathStyle>, std::vector<ui::screens::build::FootpathStyle>> panel_styles(const ParkFootpaths* f, const rct3::park::BuildOffer* offer, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
        {
            const ui::Currency money = currency_of(assets, options);
            std::pair<std::vector<ui::screens::build::FootpathStyle>, std::vector<ui::screens::build::FootpathStyle>> out;
            for (const rct3::park::path::PathStyle& s : f->styles)
            {
                if (offered(offer, &s))
                    (s.queue ? out.second : out.first).push_back({ s.icon, name_of(assets, &s), ui::money_text(&money, next_cost(&s)) });
            }
            return out;
        }

        std::optional<ui::screens::build::FootpathPick> pick_of(const ParkFootpaths* f, const rct3::park::BuildOffer* offer)
        {
            if (!f->style || *f->style >= f->styles.size())
                return std::nullopt;
            const bool queue = f->styles[*f->style].queue;
            const auto before = std::ranges::count_if(std::span(f->styles).first(*f->style), [&](const rct3::park::path::PathStyle& s) { return s.queue == queue && offered(offer, &s); });
            return ui::screens::build::FootpathPick { queue, static_cast<usize>(before) };
        }

        std::optional<usize> style_of(const ParkFootpaths* f, const rct3::park::BuildOffer* offer, ui::screens::build::FootpathPick pick)
        {
            usize seen = 0;
            for (usize i = 0; i < f->styles.size(); ++i)
            {
                if (f->styles[i].queue != pick.queue || !offered(offer, &f->styles[i]))
                    continue;
                if (seen++ == pick.index)
                    return i;
            }
            return std::nullopt;
        }

    } // namespace

    namespace
    {
        /// The stroke as it would be laid now, or the path a click on the tile pointed at would lay; nothing
        /// when there is neither or a queue is chosen.
        std::optional<rct3::park::path::DragPlan> stroke_plan(const ParkScene* scene)
        {
            const ParkFootpaths& f = scene->footpaths;
            // shortcut: strokes lay paths on the ground only, no queues or raised runs; upgrade with the A-to-B route.
            if (!f.style || *f.style >= f.styles.size() || f.styles[*f.style].queue)
                return std::nullopt;
            if (f.brush.empty() && !f.hover_tile)
                return std::nullopt;
            // Each tile of the stroke paints the brush's square round it.
            std::vector<save::model::Tile> area;
            for (const save::model::Tile spot : f.brush.empty() ? std::span(&*f.hover_tile, 1) : std::span(f.brush))
            {
                for (const save::model::Tile t : rct3::park::path::brush_square(spot, f.brush_size))
                {
                    if (!std::ranges::contains(area, t))
                        area.push_back(t);
                }
            }
            rct3::park::path::DragPlan plan = rct3::park::path::plan_drag(area, &scene->grid, f.paths, f.solids);
            if (!f.brush.empty())
                return plan;
            return plan.lay.empty() ? std::nullopt : std::optional(std::move(plan));
        }

        units::Money stroke_cost(const ParkFootpaths* f, const rct3::park::path::DragPlan* plan)
        {
            return units::Money { static_cast<i64>(plan->lay.size()) * next_cost(&f->styles[*f->style]).value };
        }

        /// The route to the tile pointed at, with routing on, and whether it only goes through what is in the
        /// way: then it is the route that ignores that, shown refused so the player sees what blocks it.
        std::pair<std::optional<std::vector<rct3::park::path::RouteStep>>, bool> route_for(const ParkScene* scene)
        {
            const ParkFootpaths& f = scene->footpaths;
            if (!f.routing || !f.route_goal || !f.builder.start || !f.style || *f.style >= f.styles.size())
                return { };
            const units::Money cost = next_cost(&f.styles[*f.style]);
            // shortcut: routes are one tile wide whatever the brush size; widen them once raised runs beside each
            // other can be checked lane by lane.
            if (auto route = rct3::park::path::find_route(&f.builder, *f.route_goal, &scene->grid, f.paths, cost, f.route_goal_height, f.solids, f.straight))
                return { std::move(route), false };
            auto through = rct3::park::path::find_route(&f.builder, *f.route_goal, &scene->grid, f.paths, cost, f.route_goal_height, std::nullopt, f.straight);
            const bool blocked = through.has_value();
            return { std::move(through), blocked };
        }

        units::Money route_cost(const ParkScene* scene, const std::vector<rct3::park::path::RouteStep>* route)
        {
            const ParkFootpaths& f = scene->footpaths;
            return rct3::park::path::route_price(*route, &f.builder, &scene->grid, f.paths, next_cost(&f.styles[*f.style]));
        }

        u64 unused_id(const ParkScene* scene)
        {
            u64 last = 0;
            for (const save::model::PathTile& p : scene->footpaths.paths)
                last = std::max(last, p.id);
            for (const save::model::PlacedObject& o : scene->objects)
                if (o.id < save::model::kFirstLookId)
                    last = std::max(last, o.id);
            return last + 1;
        }

        /// The tiles of `spots` and those beside them, as a mask over the grid.
        std::vector<bool> around(const save::model::TerrainGrid* grid, std::span<const save::model::Tile> spots)
        {
            std::vector<bool> keep(static_cast<usize>(grid->width) * static_cast<usize>(grid->height), false);
            for (const save::model::Tile spot : spots)
            {
                for (const save::model::Tile near : { spot, rct3::park::step(spot, rct3::park::Side::kNextRow), rct3::park::step(spot, rct3::park::Side::kNextCol), rct3::park::step(spot, rct3::park::Side::kRowBefore), rct3::park::step(spot, rct3::park::Side::kColBefore) })
                {
                    if (grid->contains(near.col, near.row))
                        keep[static_cast<usize>(near.row) * static_cast<usize>(grid->width) + static_cast<usize>(near.col)] = true;
                }
            }
            return keep;
        }

        /// The ground's paths and queues as they would be with `with`, on the tiles of `spots` and beside them:
        /// the new tiles and the neighbours whose edges they change, as the ground will draw them.
        rct3::park::TerrainMesh ground_ghost(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, std::span<const save::model::PathTile> with, std::span<const save::model::Tile> spots, glm::vec4 tint)
        {
            const std::vector<rct3::park::ground::PavedTile> laid = rct3::park::ground::lay_pavings(with, scene->footpaths.pavings, &scene->grid);
            std::vector<save::model::PathTile> paved(with.begin(), with.end());
            for (const rct3::park::ground::PavedTile& t : laid)
                paved.push_back(t.path);
            rct3::park::ground::GroundPathMap map = rct3::park::ground::ground_path_map(paved, &scene->grid);
            map.walls = scene->footpaths.walls;
            rct3::park::ground::seal_pavings(&map, laid, scene->footpaths.pavings);
            picture_styles(device, scene, assets, &map.styles);
            // Built only round the spots: only_tiles keeps them and those beside them.
            std::optional<rct3::park::TileRect> area;
            for (const save::model::Tile spot : spots)
            {
                const rct3::park::TileRect one = rct3::park::TileRect { spot.col, spot.row, spot.col + 1, spot.row + 1 }.grown(1);
                area = !area ? one : rct3::park::TileRect { std::min(area->col, one.col), std::min(area->row, one.row), std::max(area->end_col, one.end_col), std::max(area->end_row, one.end_row) };
            }
            if (!area)
                return { };
            rct3::park::TerrainMesh mesh = rct3::park::ground::ground_path_mesh(&map, &scene->grid, area);
            rct3::park::ground::GroundQueues queues = rct3::park::ground::ground_queues(paved, &scene->grid, area);
            picture_queues(device, scene, assets, &queues.paintings);
            rct3::park::add_ground(&mesh, &queues.mesh);
            const auto tiles_around = around(&scene->grid, spots);
            rct3::park::TerrainMesh ghost = rct3::park::only_tiles(&mesh, &scene->grid, &tiles_around);
            for (rct3::park::GroundVertex& v : ghost.vertices)
            {
                v.colour = tint;
                v.position.y += kGhostLift;
            }
            return ghost;
        }

        /// The paths the remove tab would take away, red over themselves: those a press went over and the one
        /// pointed at.
        void remove_ghost(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            ParkFootpaths& f = scene->footpaths;
            std::vector<save::model::PathTile> ground;
            std::vector<save::model::Tile> spots;
            std::vector<save::model::PlacedObject> decks;
            for (const save::model::PathTile& p : f.paths)
            {
                if (!std::ranges::contains(f.remove_marked, p.id) && p.id != f.remove_hover)
                    continue;
                if (!p.elevation || rct3::park::ground::is_ground_queue(&p))
                {
                    ground.push_back(p);
                    spots.push_back({ p.col, p.row });
                }
                else if (const auto deck = std::ranges::find(scene->objects, p.elevation->scenery_ref, &save::model::PlacedObject::id); deck != scene->objects.end())
                    decks.push_back(*deck);
            }
            f.ghost = ground_ghost(device, scene, assets, ground, spots, kRefusedTint);
            f.raised_ghost = rct3::park::object::object_mesh(decks, &scene->models, &scene->grid);
            for (rct3::park::GroundVertex& v : f.raised_ghost.vertices)
                v.colour *= kRefusedTint;
            ghost_textures(device, scene, &f.raised_ghost);
        }

        /// The route shown as it would be laid: its ground pieces over the ground, its raised ones as their decks
        /// and supports.
        void route_ghost(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            ParkFootpaths& f = scene->footpaths;
            const rct3::park::path::PathStyle& style = f.styles[*f.style];
            const bool affordable = !scene->park.cash || *scene->park.cash >= route_cost(scene, &*f.route);
            const glm::vec4 tint = affordable && !f.route_blocked ? kGhostTint : kRefusedTint;
            std::vector<save::model::PathTile> with = f.paths;
            rct3::park::FootpathBuilder trial = f.builder;
            u64 id = unused_id(scene);
            std::vector<save::model::Tile> ground;
            std::vector<usize> raised;
            for (const rct3::park::path::RouteStep& step : *f.route)
            {
                trial.heading = step.heading;
                trial.slope = step.slope;
                if (!rct3::park::lay_path(&trial, &with, step.piece, style.name, id, step.piece.ground ? 0 : id + 1))
                    continue;
                if (style.queue)
                    with.back().surface_colours = std::array<i32, 3> { };
                if (step.piece.ground)
                    ground.push_back(step.piece.spot);
                else
                    raised.push_back(with.size() - 1);
                id += 2;
            }
            f.ghost = ground_ghost(device, scene, assets, with, ground, tint);
            // shortcut: ground cut away for the route and raised paths beside it that would take new pieces are
            // not shown; show them once routes are laid often enough to need it.
            std::vector<save::model::PlacedObject> shown;
            for (const usize i : raised)
                shown.push_back(rct3::park::path::deck_object(&style, &with[i], with, &scene->grid, with[i].elevation->scenery_ref));
            std::erase_if(shown, [&](const save::model::PlacedObject& o) { return !load_object_model(scene, &f.models, assets, &o); });
            if (const rct3::park::support::SupportSets* sets = support_sets(scene, assets); sets != nullptr && !shown.empty())
            {
                for (save::model::PlacedObject& o : supports_under(scene, shown, sets))
                {
                    if (load_object_model(scene, &f.models, assets, &o))
                        shown.push_back(std::move(o));
                }
            }
            f.raised_ghost = rct3::park::object::object_mesh(shown, &scene->models, &scene->grid);
            for (rct3::park::GroundVertex& v : f.raised_ghost.vertices)
                v.colour *= tint;
            ghost_textures(device, scene, &f.raised_ghost);
        }

        /// The next piece faint, as it will look once laid: its deck and supports when raised, the ground's
        /// pictures when on the ground, and the pieces beside it that it changes. Tinted when it cannot be laid.
        void build_ghost(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, bool allowed)
        {
            ParkFootpaths& f = scene->footpaths;
            // Pointing at a path's edge shows what would go on from there instead of the trail's next piece.
            const rct3::park::FootpathBuilder& b = f.hover ? *f.hover : f.builder;
            if (f.hover)
                allowed = rct3::park::lay_problem(&b, &scene->grid, f.paths, f.solids) == rct3::park::LayProblem::None;
            f.ghost = { };
            f.raised_ghost = { };
            f.arrow = { };
            f.under_ground = false;
            if (const auto next = rct3::park::next_piece(&b, &scene->grid); next && f.brush.empty())
            {
                f.arrow = rct3::park::heading_arrow(*next, b.heading, &scene->grid);
                for (rct3::park::GroundVertex& v : f.arrow.vertices)
                {
                    v.colour = allowed ? glm::vec4(1.0f) : kRefusedTint;
                    v.position.y += kArrowLift;
                }
            }
            if (f.removing)
            {
                remove_ghost(device, scene, assets);
                return;
            }
            if (const auto& plan = f.plan)
            {
                const bool affordable = !scene->park.cash || *scene->park.cash >= stroke_cost(&f, &*plan);
                std::vector<save::model::PathTile> with = f.paths;
                for (const save::model::Tile spot : plan->lay)
                    with.push_back(rct3::park::ground_path(spot, f.styles[*f.style].name, 0));
                f.ghost = ground_ghost(device, scene, assets, with, plan->lay, affordable ? kGhostTint : kRefusedTint);
                return;
            }
            if (f.route && !f.route->empty() && f.style && *f.style < f.styles.size())
            {
                f.under_ground = std::ranges::any_of(*f.route, [](const rct3::park::path::RouteStep& s) { return s.piece.tunnel; });
                route_ghost(device, scene, assets);
                return;
            }
            const auto piece = rct3::park::next_piece(&b, &scene->grid);
            f.under_ground = piece && piece->tunnel;
            if (!piece || !f.style || *f.style >= f.styles.size())
                return;
            const glm::vec4 tint = allowed ? kGhostTint : kRefusedTint;
            const rct3::park::path::PathStyle& style = f.styles[*f.style];
            std::vector<save::model::PathTile> with = f.paths;
            rct3::park::FootpathBuilder trial = b;
            const u64 id = unused_id(scene);
            (void)rct3::park::lay_path(&trial, &with, *piece, style.name, id, piece->ground ? 0 : id + 1);
            if (with.size() == f.paths.size())
                return; // The same piece is already there
            if (style.queue)
                with.back().surface_colours = std::array<i32, 3> { };
            // Joined as laying it would, so its ends and the queues beside turn as they will; a path joins no ride, so
            // only a queue needs the rides, which are a copy here.
            save::model::RideModel rides = style.queue ? scene->rides : save::model::RideModel { };
            (void)rct3::park::join_laid(&rides, &with, &scene->grid, *piece, id + 2);
            if (piece->ground)
            {
                f.ghost = ground_ghost(device, scene, assets, with, std::span(&piece->spot, 1), tint);
                return;
            }

            // The new deck, the decks beside it that take another piece, and the supports under the new one.
            std::vector<save::model::PlacedObject> shown { rct3::park::path::deck_object(&style, &with.back(), with, &scene->grid, id + 1) };
            for (const save::model::PathTile& p : std::span(with).first(with.size() - 1))
            {
                if (!p.elevation || rct3::park::ground::is_ground_queue(&p) || std::abs(p.col - piece->spot.col) > 1 || std::abs(p.row - piece->spot.row) > 1)
                    continue;
                const auto own = rct3::park::path::laid_style(f.styles, &p);
                const auto now = std::ranges::find(scene->objects, p.elevation->scenery_ref, &save::model::PlacedObject::id);
                if (!own || now == scene->objects.end() || now->hidden)
                    continue;
                save::model::PlacedObject next = rct3::park::path::deck_object(&*own, &p, with, &scene->grid, 0);
                if (next.symbol != now->symbol || next.rotation != now->rotation)
                    shown.push_back(std::move(next));
            }
            std::erase_if(shown, [&](const save::model::PlacedObject& o) { return !load_object_model(scene, &f.models, assets, &o); });
            if (shown.empty() || shown.front().owner_ref != id)
                return;
            if (const rct3::park::support::SupportSets* sets = support_sets(scene, assets))
            {
                for (save::model::PlacedObject& o : supports_under(scene, std::span(&shown.front(), 1), sets))
                {
                    if (load_object_model(scene, &f.models, assets, &o))
                        shown.push_back(std::move(o));
                }
            }
            f.raised_ghost = rct3::park::object::object_mesh(shown, &scene->models, &scene->grid);
            for (rct3::park::GroundVertex& v : f.raised_ghost.vertices)
                v.colour *= tint;
            ghost_textures(device, scene, &f.raised_ghost);
        }

        /// Loads the models of the pieces raised paths are drawn with, on the tiles from `low` to `high` and beside them.
        void load_decks(ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Tile low, save::model::Tile high)
        {
            for (const save::model::PlacedObject& o : scene->objects)
            {
                if (o.col >= low.col - 1 && o.col <= high.col + 1 && o.row >= low.row - 1 && o.row <= high.row + 1 && !o.hidden && !o.overlay.empty())
                    (void)load_object_model(scene, &scene->footpaths.models, assets, &o);
            }
        }

        /// Gives the raised pieces on the tiles from `low` to `high` and those beside them the pieces they call for.
        void refresh_area(ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Tile low, save::model::Tile high)
        {
            ParkFootpaths& f = scene->footpaths;
            if (rct3::park::path::refresh_decks(f.paths, &scene->objects, &scene->grid, f.styles, low.col - 1, low.row - 1, high.col + 1, high.row + 1, f.walls) != 0)
                load_decks(scene, assets, low, high);
        }

        void refresh_around(ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Tile spot)
        {
            refresh_area(scene, assets, spot, spot);
        }

        /// Hides `objects` of the scene's objects.
        void hide(ParkScene* scene, std::span<const u64> objects)
        {
            for (save::model::PlacedObject& o : scene->objects)
            {
                if (std::ranges::contains(objects, o.id))
                    o.hidden = true;
            }
        }

        /// Builds the railings along the queue tiles `tiles` (by id) again.
        void rail(ParkScene* scene, const ui::InterfaceAssets* assets, std::span<const u64> tiles)
        {
            ParkFootpaths& f = scene->footpaths;
            for (const u64 id : tiles)
            {
                const auto tile = std::ranges::find(f.paths, id, &save::model::PathTile::id);
                if (tile == f.paths.end() || !tile->queue)
                    continue;
                std::vector<u64>& railings = f.railings[id];
                hide(scene, railings);
                railings.clear();
                rct3::park::QueueFences fences = rct3::park::queue_fences(std::span(&*tile, 1), &scene->grid, save::model::last_look_id(scene->objects));
                for (save::model::PlacedObject& o : fences.pieces)
                {
                    if (!load_object_model(scene, &f.models, assets, &o))
                        continue;
                    if (const auto lean = fences.leans.find(o.id); lean != fences.leans.end())
                        scene->leans[o.id] = lean->second;
                    railings.push_back(o.id);
                    scene->objects.push_back(std::move(o));
                }
            }
        }

        /// Tells the simulation about paths laid (or changed) and taken away, so guests use them at once and
        /// rides find their way in.
        void sim_paths(ParkScene* scene, std::span<const save::model::PathTile> laid, std::span<const save::model::PathTile> gone)
        {
            const auto obstacles = track::boat_obstacles(scene);
            simulation::change_paths(&scene->sim, laid, gone, &scene->grid, &scene->rides, &scene->pools, scene->scenery_pool_extras, scene->footpaths.water.bodies, &obstacles);
        }

        /// Asks for `action`, the panel telling at once when the park cannot pay for it; once applied it shows
        /// (show_changed_paths).
        void ask_paths(ParkScene* scene, const ui::InterfaceAssets* assets, simulation::actions::Action action)
        {
            const auto world = action_world(scene);
            const simulation::actions::Outcome checked = simulation::actions::check(&world, &action);
            if (!checked && checked.error() == simulation::actions::Refusal::CannotAfford)
                scene->footpaths.notice = std::u16string(assets->strings->get(kNoMoney));
            simulation::actions::ask(&scene->actions, &scene->sim, std::move(action));
        }

        /// Lays the paths of the stroke just ended.
        void lay_stroke(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            ParkFootpaths& f = scene->footpaths;
            const auto plan = stroke_plan(scene);
            const std::vector<save::model::Tile> brush = std::exchange(f.brush, { });
            if (!plan || plan->lay.empty())
            {
                // A click where no path can lie picks where the trail starts instead, as raised paths may.
                if (brush.size() == 1)
                    rct3::park::start_at(&f.builder, brush.front());
                return;
            }
            const std::string& style = f.styles[*f.style].name;
            // The trail goes on from the last tile, the way the stroke last went, when the park can pay for it.
            if (!scene->park.cash || *scene->park.cash >= stroke_cost(&f, &*plan))
            {
                const save::model::Tile last = brush.back();
                if (brush.size() > 1)
                {
                    const save::model::Tile before = brush[brush.size() - 2];
                    f.builder.heading = last.row > before.row ? rct3::park::Side::kNextRow : last.col > before.col ? rct3::park::Side::kNextCol : last.row < before.row ? rct3::park::Side::kRowBefore : rct3::park::Side::kColBefore;
                }
                const auto there = rct3::park::ground_path_at(f.paths, last);
                const save::model::PathTile path = there ? f.paths[*there] : rct3::park::ground_path(last, style, 0);
                if ((!there && !std::ranges::contains(plan->lay, last)) || !rct3::park::path::start_from_edge(&f.builder, &path, &scene->grid, f.builder.heading))
                    rct3::park::start_at(&f.builder, last);
            }
            ask_paths(scene, assets, simulation::actions::PaintPaths { .area = plan->lay, .style = style });
        }

        /// Lays the next piece.
        void lay(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            ParkFootpaths& f = scene->footpaths;
            if (rct3::park::lay_problem(&f.builder, &scene->grid, f.paths, f.solids) != rct3::park::LayProblem::None)
                return;
            const rct3::park::NextPiece piece = *rct3::park::next_piece(&f.builder, &scene->grid);
            ask_paths(scene, assets, simulation::actions::LayPath { .trail = f.builder, .style = f.styles[*f.style].name, .steps = { { .heading = f.builder.heading, .slope = f.builder.slope, .piece = piece } } });
        }

        /// Takes paths `ids` away; the trail backs up over its own once they are gone (rct3::park::back_up).
        void take_paths(ParkScene* scene, std::span<const u64> ids)
        {
            // The last stroke or route may be part of it.
            scene->footpaths.stroke.clear();
            scene->footpaths.route_laid = 0;
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemovePaths { .paths = { ids.begin(), ids.end() } });
        }

        std::u16string problem_text(const ui::InterfaceAssets* assets, rct3::park::LayProblem problem)
        {
            switch (problem)
            {
                case rct3::park::LayProblem::NoStart:
                    return std::u16string(assets->strings->get(kPickStart));
                case rct3::park::LayProblem::OffMap:
                    return std::u16string(assets->strings->get(kOffMap));
                case rct3::park::LayProblem::NotOwned:
                    return std::u16string(assets->strings->get(kNotOwned));
                case rct3::park::LayProblem::Underground:
                    return std::u16string(assets->strings->get(kUnderground));
                case rct3::park::LayProblem::Occupied:
                    return std::u16string(assets->strings->get(kOccupied));
                case rct3::park::LayProblem::Blocked:
                    return std::u16string(assets->strings->get(kBlocked));
                case rct3::park::LayProblem::None:
                    break;
            }
            return { };
        }

        /// Lays the route shown, piece by piece as the controls would, so it can be taken away the same way.
        void lay_route(ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            ParkFootpaths& f = scene->footpaths;
            auto route = std::exchange(f.route, std::nullopt);
            if (!route || route->empty())
                return;
            if (f.route_blocked)
            {
                f.notice = std::u16string(assets->strings->get(kBlocked));
                return;
            }
            ask_paths(scene, assets, simulation::actions::LayPath { .trail = f.builder, .style = f.styles[*f.style].name, .steps = std::move(*route) });
        }

    } // namespace

    void wall_changed(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, save::model::Tile tile)
    {
        scene->footpaths.walls = rct3::park::edge_walls(scene->objects, &scene->models, &scene->grid);
        refresh_around(scene, assets, tile);
        objects_changed(scene);
        rebuild_ground(device, scene, assets, rct3::park::TileRect { tile.col, tile.row, tile.col + 1, tile.row + 1 });
    }

    void read_path_styles(ParkFootpaths* f, const ui::InterfaceAssets* assets)
    {
        if (!f->styles.empty() || !assets->install)
            return;
        for (const std::string_view folder : { rct3::park::path::kPathStyleFolder, rct3::park::path::kQueueStyleFolder })
        {
            if (const auto found = assets->install->find(folder))
            {
                std::vector<rct3::park::path::PathStyle> more = rct3::park::path::folder_path_styles(&*found);
                f->styles.insert(f->styles.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
            }
        }
    }

    void toggle_footpath_panel(render::Device* device, ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options)
    {
        auto panel = panel_of(scene);
        if (!panel)
            return;
        if (panel->showing())
        {
            close_footpath_panel(scene);
            return;
        }
        ParkFootpaths& f = scene->footpaths;
        if (!f.loaded)
        {
            f.loaded = true;
            const usize skins = ui::add_extra_skins(device, assets, kIconFiles);
            read_path_styles(&f, assets);
            logging::logger("park").info("{} path and queue styles, {} pictures", f.styles.size(), skins);
            const auto first = std::ranges::find_if(f.styles, [&](const rct3::park::path::PathStyle& s) { return !s.queue && offered(&scene->build.offer, &s); });
            if (first != f.styles.end())
                f.style = static_cast<usize>(first - f.styles.begin());
        }
        // It starts clean: no trail goes on from where the last one was left.
        (void)drop_footpath_trail(scene);
        // Styles invented while the panel is shut show when it opens next.
        auto [paths, queues] = panel_styles(&f, &scene->build.offer, assets, options);
        panel->show(std::move(paths), std::move(queues));
        panel->set_chosen(pick_of(&f, &scene->build.offer));
        panel->set_following(options->flag(config::game::GameOption::PathCameraFollow));
        f.dirty = true;
    }

    void close_footpath_panel(ParkScene* scene)
    {
        if (auto panel = panel_of(scene); panel && panel->showing())
            panel->hide();
        scene->footpaths.ghost = { };
        scene->footpaths.raised_ghost = { };
        scene->footpaths.under_ground = false;
        scene->footpaths.brush.clear();
        scene->footpaths.hover.reset();
        scene->footpaths.hover_edge.reset();
        scene->footpaths.hover_tile.reset();
        scene->footpaths.route_goal.reset();
        scene->footpaths.route_goal_height.reset();
        scene->footpaths.camera_goal.reset();
        scene->footpaths.route.reset();
        scene->footpaths.route_press = false;
        scene->footpaths.slope_press.reset();
        scene->footpaths.arrow = { };
        scene->footpaths.plan.reset();
        scene->footpaths.drop = false;
    }

    bool footpath_panel_open(const ParkScene* scene)
    {
        const auto panel = panel_of(scene);
        return panel && panel->showing();
    }

    void update_footpaths(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
    {
        auto panel = panel_of(scene);
        ParkFootpaths& f = scene->footpaths;
        if (!panel || !panel->showing())
        {
            if (panel && panel->take_closed())
                close_footpath_panel(scene);
            return;
        }
        if (const auto pick = panel->take_style())
        {
            f.style = style_of(&f, &scene->build.offer, *pick);
            f.notice.clear();
            f.dirty = true;
        }
        f.builder.queue = chosen_queue(&f);
        if (std::exchange(f.lay_next, false))
        {
            // Shift held on, the next piece is picked up afresh.
            f.lift.reset();
            f.notice.clear();
            lay(scene, assets);
            f.dirty = true;
        }
        f.took_click = false;
        if (std::exchange(f.drop, false))
        {
            f.notice.clear();
            lay_stroke(scene, assets);
            f.dirty = true;
        }
        if (panel->routing() != f.routing)
        {
            f.routing = panel->routing();
            f.route_goal.reset();
            f.route_goal_height.reset();
            f.dirty = true;
        }
        if (panel->brush() != f.brush_size)
        {
            f.brush_size = panel->brush();
            f.dirty = true;
        }
        if (panel->straight() != f.straight)
        {
            f.straight = panel->straight();
            f.dirty = true;
        }
        if (std::exchange(f.lay_route, false))
        {
            f.notice.clear();
            lay_route(scene, assets);
            f.route_goal.reset();
            f.route_goal_height.reset();
            f.dirty = true;
        }
        if (panel->following() != options->flag(config::game::GameOption::PathCameraFollow))
            f.follow_changed = panel->following();
        if (panel->removing() != f.removing)
        {
            f.removing = panel->removing();
            f.remove_hover.reset();
            f.remove_marked.clear();
            f.hover.reset();
            f.hover_edge.reset();
            f.hover_door.reset();
            f.hover_tile.reset();
            f.dirty = true;
        }
        if (const auto id = std::exchange(f.sell, std::nullopt))
        {
            f.notice.clear();
            take_paths(scene, std::span(&*id, 1));
            f.dirty = true;
        }
        if (std::exchange(f.remove_now, false))
        {
            f.notice.clear();
            take_paths(scene, std::exchange(f.remove_marked, { }));
            f.remove_hover.reset();
            f.dirty = true;
        }
        if (const auto control = panel->take_control(); control && *control < rct3::park::kPathControlCount)
        {
            f.notice.clear();
            const rct3::park::PathStep step = rct3::park::press(&f.builder, static_cast<rct3::park::PathControl>(*control));
            if (step == rct3::park::PathStep::Lay)
                lay(scene, assets);
            else if (step == rct3::park::PathStep::Remove)
            {
                // Right after a route, the whole route goes; right after a stroke, the whole stroke; else the last piece.
                std::vector<u64> ids;
                if (f.route_laid == 0 && !f.stroke.empty())
                    ids = std::exchange(f.stroke, { });
                else
                    for (usize n = std::max<usize>(std::exchange(f.route_laid, 0), 1); n > 0; --n)
                        if (const auto laid = rct3::park::step_back(&f.builder))
                            ids.push_back(*laid);
                if (!ids.empty())
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemovePaths { .paths = std::move(ids) });
            }
            f.dirty = true;
        }

        // shortcut: worked out again only when objects come or go, not when one is moved or hidden; also on
        // those once objects can move while the path panel is open.
        if (f.solids_of != scene->objects.size())
        {
            f.solids = rct3::park::path::solid_tiles(scene->objects, &scene->models, &scene->grid);
            rct3::park::path::add_enclosures(&f.solids, &scene->enclosures, &scene->grid);
            f.solids_of = scene->objects.size();
        }
        const rct3::park::LayProblem problem = rct3::park::lay_problem(&f.builder, &scene->grid, f.paths, f.solids);
        if (const auto next = rct3::park::next_piece(&f.builder, &scene->grid); panel->following() && next && next->spot != f.followed)
        {
            f.followed = next->spot;
            f.camera_goal = glm::vec3 { scene->grid.world_x(next->spot.col) + scene->grid.tile_size_x / 2, static_cast<f32>(next->start), scene->grid.world_z(next->spot.row) + scene->grid.tile_size_z / 2 };
        }
        else if (!panel->following())
            f.camera_goal.reset();
        // Once a trail is started only the controls that lead to a piece that fits; before, any slope may be
        // picked for the first piece.
        std::array<bool, ui::screens::build::kFootpathControls> usable { };
        if (f.builder.start)
            usable = rct3::park::fitting_controls(&f.builder, &scene->grid, f.paths, f.solids);
        else
        {
            usable.fill(true);
            usable.at(static_cast<usize>(rct3::park::PathControl::TurnLeft)) = rct3::park::can_turn(&f.builder);
            usable.at(static_cast<usize>(rct3::park::PathControl::TurnRight)) = rct3::park::can_turn(&f.builder);
            usable.at(static_cast<usize>(rct3::park::PathControl::Straight)) = problem == rct3::park::LayProblem::None;
        }
        usable.at(static_cast<usize>(rct3::park::PathControl::Remove)) = !f.builder.trail.empty() || !f.stroke.empty() || f.route_laid > 0;
        panel->set_controls(usable, static_cast<usize>(rct3::park::slope_control(f.builder.slope)), f.builder.cut_into_ground);

        std::u16string status = f.notice;
        if (status.empty())
            status = problem_text(assets, problem);
        if (f.dirty)
        {
            f.plan = stroke_plan(scene);
            std::tie(f.route, f.route_blocked) = route_for(scene);
        }
        const ui::Currency currency = currency_of(assets, options);
        if (const auto& plan = f.plan)
            status = name_of(assets, &f.styles[*f.style]) + u"  " + ui::money_text(&currency, stroke_cost(&f, &*plan));
        else if (f.route && f.route_blocked)
            status = std::u16string(assets->strings->get(kBlocked));
        else if (f.route)
            status = name_of(assets, &f.styles[*f.style]) + u"  " + ui::money_text(&currency, route_cost(scene, &*f.route));
        else if (f.route_goal && f.routing && f.notice.empty())
            status = std::u16string(assets->strings->get(kNoRoute));
        else if (status.empty() && f.style && *f.style < f.styles.size())
        {
            const auto piece = rct3::park::next_piece(&f.builder, &scene->grid);
            const units::Money cost = piece ? piece_price(&f.styles[*f.style], &*piece, &scene->grid) : next_cost(&f.styles[*f.style]);
            status = name_of(assets, &f.styles[*f.style]) + u"  " + ui::money_text(&currency, cost);
        }
        panel->set_status(std::move(status));

        if (f.dirty)
        {
            build_ghost(device, scene, assets, problem == rct3::park::LayProblem::None);
            f.dirty = false;
        }
    }

    namespace
    {
        /// The view's ray through `at` while the path panel shows its controls.
        std::optional<rct3::park::Ray> controls_ray(const ParkScene* scene, ui::Point at, ui::Point size)
        {
            auto panel = panel_of(scene);
            if (!panel || !panel->showing() || panel->page() != ui::screens::build::FootpathPage::Controls || size.x <= 0 || size.y <= 0)
                return std::nullopt;
            const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
            return rct3::park::view_ray(&scene->camera, size.x / size.y, ndc);
        }

        /// The tile of the ground under `at` while the path panel shows its controls.
        std::optional<save::model::Tile> controls_tile(const ParkScene* scene, ui::Point at, ui::Point size)
        {
            const auto ray_at = controls_ray(scene, at, size);
            if (!ray_at)
                return std::nullopt;
            const rct3::park::Ray& ray = *ray_at;
            const auto distance = rct3::park::object::ground_hit(ray, &scene->grid);
            if (!distance)
                return std::nullopt;
            const glm::vec3 hit = ray.origin + ray.direction * *distance;
            const auto col = static_cast<i32>(std::floor((hit.x - scene->grid.origin_x) / scene->grid.tile_size_x));
            const auto row = static_cast<i32>(std::floor((hit.z - scene->grid.origin_z) / scene->grid.tile_size_z));
            if (!scene->grid.contains(col, row))
                return std::nullopt;
            return save::model::Tile { col, row };
        }

        /// Begins a trail at `tile`: on its ground, or with `control` at the last piece's height.
        void begin_trail(ParkScene* scene, save::model::Tile tile, bool control)
        {
            ParkFootpaths& f = scene->footpaths;
            rct3::park::start_at(&f.builder, tile);
            if (control)
                f.builder.start_height = f.last_height;
            // A queue begun behind a ride's entrance, at its height, goes away from it, so it leads guests there.
            if (const auto first = rct3::park::next_piece(&f.builder, &scene->grid); first && chosen_queue(&f))
            {
                if (const auto entrance = rct3::park::entrance_beside(&scene->rides, tile, first->start))
                    f.builder.heading = entrance->side.opposite();
            }
            f.notice.clear();
            f.dirty = true;
        }

        /// The rides' entrances and exits.
        std::vector<save::model::PlacementSpot> ride_doors(const save::model::RideModel* rides)
        {
            std::vector<save::model::PlacementSpot> doors;
            for (const save::model::Ride& ride : rides->rides)
            {
                for (const save::model::Station& station : ride.stations)
                {
                    for (const auto& door : { station.entrance_spot, station.exit_spot })
                    {
                        if (door)
                            doors.push_back(*door);
                    }
                }
            }
            return doors;
        }
    } // namespace

    void footpath_drag(ParkScene* scene, ui::Point at, ui::Point size, ToolInput input)
    {
        ParkFootpaths& f = scene->footpaths;
        // A press on an arrow picks the slope by moving up or down, and lays the piece when let go.
        if (f.slope_press)
        {
            if (input.cancel)
                f.builder.slope = f.slope_before;
            else if (!input.down)
                f.lay_next = f.took_click = true;
            else
            {
                const auto steps = static_cast<i32>(std::lround((*f.slope_press - at.y) / rct3::park::kSlopeDragStep));
                if (const rct3::park::PathSlope slope = rct3::park::stepped_slope(f.slope_before, steps); slope != f.builder.slope)
                {
                    f.builder.slope = slope;
                    f.dirty = true;
                }
                return;
            }
            f.slope_press.reset();
            f.dirty = true;
            return;
        }
        // With the remove tab on, a press takes away the path pointed at and every path passed over until let go.
        if (f.removing)
        {
            if (input.cancel)
            {
                if (!std::exchange(f.remove_marked, { }).empty())
                    f.dirty = true;
                return;
            }
            const auto ray = input.over_interface ? std::nullopt : controls_ray(scene, at, size);
            const auto under = ray ? rct3::park::path::path_under(*ray, f.paths, &scene->grid, ground_faded(scene)) : std::nullopt;
            const auto id = under ? std::optional(f.paths[under->path_index].id) : std::nullopt;
            if (id != f.remove_hover)
            {
                f.remove_hover = id;
                f.dirty = true;
            }
            if (input.down && id && !std::ranges::contains(f.remove_marked, *id))
            {
                f.remove_marked.push_back(*id);
                f.dirty = true;
            }
            else if (!input.down && !f.remove_marked.empty())
                f.remove_now = true;
            return;
        }
        // Shift raises or sinks the trail's first piece with the pointer; a press lays it, as on the arrow.
        if (!input.shift)
            f.lift.reset();
        else if (f.brush.empty() && !input.cancel)
        {
            const auto ray = input.over_interface ? std::nullopt : controls_ray(scene, at, size);
            if (!f.lift && ray)
            {
                const auto tile = controls_tile(scene, at, size);
                const auto distance = rct3::park::object::ground_hit(*ray, &scene->grid);
                if (tile && distance)
                {
                    // A trail going on is picked up at its next piece, wherever the pointer is: after a lifted
                    // piece the pointer is far above the ground it points at. Without one a trail begins.
                    if (!f.builder.start)
                        begin_trail(scene, *tile, input.control);
                    else if (const auto next = rct3::park::next_piece(&f.builder, &scene->grid))
                    {
                        rct3::park::start_at(&f.builder, next->spot);
                        f.builder.start_height = next->start;
                    }
                    if (const auto first = rct3::park::next_piece(&f.builder, &scene->grid))
                    {
                        f.lift = ParkFootpaths::Lift { ray->origin + ray->direction * *distance, first->start };
                        f.hover.reset();
                        f.hover_edge.reset();
                        f.hover_door.reset();
                        f.hover_tile.reset();
                        f.dirty = true;
                    }
                }
            }
            else if (f.lift && ray)
            {
                // Up and down an upright plane through where Shift went down, facing the camera.
                const glm::vec3 across = glm::normalize(glm::vec3 { ray->direction.x, 0.0f, ray->direction.z });
                const f32 along = glm::dot(ray->direction, across);
                if (along > 1e-4f)
                {
                    const f32 y = ray->origin.y + ray->direction.y * glm::dot(f.lift->at - ray->origin, across) / along;
                    const i32 height = f.lift->height + static_cast<i32>(std::lround(y - f.lift->at.y));
                    if (height != f.builder.start_height)
                    {
                        f.builder.start_height = height;
                        f.dirty = true;
                    }
                }
            }
            if (f.lift)
            {
                if (input.down)
                {
                    f.slope_press = at.y;
                    f.slope_before = f.builder.slope;
                }
                return;
            }
        }
        // With routing on, a click away from the arrow lays the route to where it was.
        if (f.routing && f.builder.start && f.brush.empty())
        {
            auto tile = input.over_interface ? std::nullopt : controls_tile(scene, at, size);
            // A path off the ground pointed at is the goal itself, at its height.
            std::optional<i32> height;
            if (const auto ray = input.over_interface ? std::nullopt : controls_ray(scene, at, size))
            {
                if (const auto under = rct3::park::path::path_under(*ray, f.paths, &scene->grid, ground_faded(scene)))
                {
                    const save::model::PathTile& p = f.paths[under->path_index];
                    tile = save::model::Tile { p.col, p.row };
                    if (p.elevation && !rct3::park::ground::is_ground_queue(&p))
                        height = p.elevation->quantised_height;
                }
            }
            const bool on_arrow = tile && tile == rct3::park::next_spot(&f.builder);
            if (input.cancel)
            {
                f.route_press = false;
                return;
            }
            if (!input.down && std::exchange(f.route_press, false))
            {
                f.lay_route = f.took_click = true;
                return;
            }
            if (input.down && !on_arrow)
            {
                f.route_press = f.route_press || tile.has_value();
                return;
            }
            if (!input.down)
            {
                const auto goal = on_arrow ? std::nullopt : tile;
                if (goal != f.route_goal || height != f.route_goal_height)
                {
                    f.route_goal = goal;
                    f.route_goal_height = goal ? height : std::nullopt;
                    f.dirty = true;
                }
                return;
            }
        }
        if (input.cancel)
        {
            if (!f.brush.empty())
            {
                f.brush.clear();
                f.dirty = true;
            }
            return;
        }
        if (!input.down)
        {
            if (!f.brush.empty())
            {
                f.drop = f.took_click = true;
                return;
            }
            // The path edge pointed at, if any.
            // Or a ride's door, before what is behind it.
            std::optional<std::pair<usize, rct3::park::Side>> edge;
            std::optional<std::array<i32, 4>> door;
            // While a trail goes on its arrow holds still: nothing else pointed at shows.
            const bool held = f.builder.start.has_value();
            if (const auto ray = input.over_interface || held ? std::nullopt : controls_ray(scene, at, size))
            {
                const std::vector<save::model::PlacementSpot> doors = ride_doors(&scene->rides);
                if (const auto d = rct3::park::path::door_under(*ray, doors, &scene->grid, ground_faded(scene)))
                {
                    const save::model::PlacementSpot& spot = doors[*d];
                    door = std::array<i32, 4> { spot.col, spot.row, spot.height, spot.direction };
                }
                else if (const auto under = rct3::park::path::path_under(*ray, f.paths, &scene->grid, ground_faded(scene)); under && under->side)
                    edge = std::pair { under->path_index, *under->side };
            }
            if (edge != f.hover_edge || door != f.hover_door)
            {
                f.hover_edge = edge;
                f.hover_door = door;
                f.hover.reset();
                rct3::park::FootpathBuilder b = f.builder;
                if (edge && rct3::park::path::start_from_edge(&b, &f.paths[edge->first], &scene->grid, edge->second))
                    f.hover = std::move(b);
                else if (door)
                {
                    const save::model::PlacementSpot placement_spot { .col = (*door)[0], .row = (*door)[1], .height = (*door)[2], .direction = static_cast<u8>((*door)[3]) };
                    rct3::park::path::start_from_door(&b, &placement_spot);
                    f.hover = std::move(b);
                }
                f.dirty = true;
            }
            // Bare ground pointed at, away from the trail's next piece, which has its own arrow.
            const std::optional<save::model::Tile> tile = edge || door || input.over_interface || held ? std::nullopt : controls_tile(scene, at, size);
            if (tile != f.hover_tile)
            {
                f.hover_tile = tile;
                f.dirty = true;
            }
            return;
        }
        const auto tile = controls_tile(scene, at, size);
        if (f.brush.empty())
        {
            // Pressing on an arrow: at a path's edge, or over the trail's next piece.
            const bool on_next = f.builder.start && tile && tile == rct3::park::next_spot(&f.builder);
            if (f.hover || on_next)
            {
                if (f.hover)
                    f.builder = *std::exchange(f.hover, std::nullopt);
                f.hover_edge.reset();
                f.hover_door.reset();
                f.slope_press = at.y;
                f.slope_before = f.builder.slope;
                f.dirty = true;
                return;
            }
            // shortcut: queues are not painted, a click picks where one starts; paint them once queue lines
            // can be joined tile by tile in any order.
            if (!tile || chosen_queue(&f))
                return;
            f.brush.push_back(*tile);
            f.dirty = true;
            return;
        }
        if (!tile || *tile == f.brush.back())
            return;
        for (const save::model::Tile spot : rct3::park::path::brush_line(f.brush.back(), *tile))
        {
            if (!std::ranges::contains(f.brush, spot))
                f.brush.push_back(spot);
        }
        f.dirty = true;
    }

    bool footpath_click(ParkScene* scene, ui::Point at, ui::Point size, bool control)
    {
        if (std::exchange(scene->footpaths.took_click, false) || scene->footpaths.removing)
            return true;
        const auto tile = controls_tile(scene, at, size);
        if (!tile)
            return false;
        begin_trail(scene, *tile, control);
        return true;
    }

    void follow_footpaths(ParkScene* scene, units::Seconds elapsed)
    {
        ParkFootpaths& f = scene->footpaths;
        if (!f.camera_goal || scene->dragging || scene->turning)
        {
            f.camera_goal.reset();
            return;
        }
        const glm::vec3 to = *f.camera_goal - scene->camera.target;
        if (glm::length(to) < kFollowNear)
            f.camera_goal.reset();
        scene->camera.target += to * (1 - std::exp(-kFollowRate * elapsed.value));
    }

    bool footpath_sell(ParkScene* scene, ui::Point at, ui::Point size)
    {
        ParkFootpaths& f = scene->footpaths;
        if (!f.brush.empty() || f.slope_press)
            return false;
        // A trail going on lets go of its arrow first, as in the game; the next right click sells.
        if (drop_footpath_trail(scene))
            return true;
        const auto ray = controls_ray(scene, at, size);
        const auto under = ray ? rct3::park::path::path_under(*ray, f.paths, &scene->grid, ground_faded(scene)) : std::nullopt;
        if (!under)
            return false;
        f.sell = f.paths[under->path_index].id;
        return true;
    }

    std::optional<u64> footpath_at(const ParkScene* scene, ui::Point at, ui::Point size)
    {
        if (size.x <= 0 || size.y <= 0)
            return std::nullopt;
        const glm::vec2 ndc { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y };
        const auto under = rct3::park::path::path_under(rct3::park::view_ray(&scene->camera, size.x / size.y, ndc), scene->footpaths.paths, &scene->grid, ground_faded(scene));
        return under ? std::optional(scene->footpaths.paths[under->path_index].id) : std::nullopt;
    }

    void remove_footpaths(ParkScene* scene, const ui::InterfaceAssets* assets, std::span<const u64> ids)
    {
        if (ids.empty())
            return;
        read_path_styles(&scene->footpaths, assets); // To pay them back by
        take_paths(scene, ids);
        scene->footpaths.dirty = true;
    }

    void show_changed_paths(render::Device* device, ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        if (changed.laid_paths.empty() && changed.taken_paths.empty())
            return;
        ParkFootpaths& f = scene->footpaths;
        std::optional<rct3::park::TileRect> ground;
        bool everywhere = false;
        const auto redraw = [&](rct3::park::TileRect r) { ground = !ground ? r : rct3::park::TileRect { std::min(ground->col, r.col), std::min(ground->row, r.row), std::max(ground->end_col, r.end_col), std::max(ground->end_row, r.end_row) }; };
        for (const simulation::actions::LaidPaths& laid : changed.laid_paths)
        {
            // The trail goes on from what was laid, unless another was begun meanwhile.
            if (laid.by != simulation::actions::LaidPaths::By::Stroke && f.builder.start == laid.trail.start)
            {
                f.builder.trail = laid.trail.trail;
                f.builder.on_slope = laid.trail.on_slope;
                f.builder.heading = laid.trail.heading;
            }
            std::vector<u64> stroke;
            units::Money stroke_cost { };
            for (const simulation::actions::LaidPaths::Piece& p : laid.pieces)
            {
                if (!p.path)
                    continue;
                f.stroke.clear();
                f.route_laid = 0;
                if (laid.by == simulation::actions::LaidPaths::By::Stroke)
                {
                    stroke.push_back(*p.path);
                    stroke_cost += p.cost;
                    redraw(rct3::park::TileRect { p.piece.spot.col, p.piece.spot.row, p.piece.spot.col + 1, p.piece.spot.row + 1 });
                    continue;
                }
                f.last_height = p.piece.end;
                const glm::vec3 at = tile_point(&scene->grid, p.piece.spot);
                float_money(scene, { at.x, static_cast<f32>(std::max(p.piece.start, p.piece.end)), at.z }, -p.cost);
                // A ground queue's picture follows its open sides, which laying the next tile changes.
                if (p.piece.ground || p.piece.cut || p.piece.tunnel || laid.trail.queue)
                    redraw(rct3::park::TileRect { p.piece.spot.col, p.piece.spot.row, p.piece.spot.col + 1, p.piece.spot.row + 1 }.grown(1));
            }
            if (laid.by == simulation::actions::LaidPaths::By::Route)
            {
                f.route_laid = laid.pieces.size();
                everywhere = true;
            }
            if (!stroke.empty())
            {
                float_money(scene, tile_point(&scene->grid, laid.pieces.back().piece.spot), -stroke_cost);
                f.stroke = std::move(stroke);
            }
            rail(scene, assets, laid.railed);
            for (const u64 id : laid.changed)
                if (const auto p = std::ranges::find(f.paths, id, &save::model::PathTile::id); p != f.paths.end())
                    load_decks(scene, assets, { p->col, p->row }, { p->col, p->row });
        }
        for (const simulation::actions::TakenPaths& taken : changed.taken_paths)
        {
            units::Money also = -taken.items_paid;
            std::vector<u64> ids;
            for (const auto& [p, back] : taken.paths)
            {
                ids.push_back(p.id);
                glm::vec3 at = tile_point(&scene->grid, { p.col, p.row });
                if (p.elevation && !rct3::park::ground::is_ground_queue(&p))
                    at.y = static_cast<f32>(p.elevation->quantised_height);
                float_money(scene, at, back + std::exchange(also, units::Money { }));
                hide(scene, f.railings[p.id]);
                f.railings.erase(p.id);
                load_decks(scene, assets, { p.col, p.row }, { p.col, p.row });
                if (!p.elevation || rct3::park::ground::is_ground_queue(&p) || p.elevation->underground)
                    redraw(rct3::park::TileRect { p.col, p.row, p.col + 1, p.row + 1 });
            }
            rct3::park::back_up(&f.builder, ids);
            // Indices into the paths may point at what is gone; the objects taken leave their room free.
            f.hover.reset();
            f.hover_edge.reset();
            scene->placing.solids_of.reset();
            f.solids_of.reset();
        }
        changed.laid_paths.clear();
        changed.taken_paths.clear();
        objects_changed(scene);
        if (everywhere)
            rebuild_ground(device, scene, assets);
        else if (ground)
            rebuild_ground(device, scene, assets, ground);
        f.dirty = true;
    }

    void rejoin_queues(ParkScene* scene, const ui::InterfaceAssets* assets, save::model::RideIndex ride)
    {
        ParkFootpaths& f = scene->footpaths;
        save::model::Ride& r = scene->rides.rides.at(ride.value);
        std::vector<u64> railed;
        std::vector<u64> repainted; ///< Tiles of lines already joined, whose railings take the ride's fence again
        for (usize s = 0; s < r.stations.size(); ++s)
        {
            save::model::Station& station = r.stations[s];
            if (!r.base.demolished && station.queue_line != 0 && !r.fence_symbol.empty())
            {
                const std::array<i32, 3> colours { r.fence_colours[0], r.fence_colours[1], r.fence_colours[2] };
                for (save::model::PathTile& p : f.paths)
                {
                    if (!p.queue || p.queue->queue_line_ref != station.queue_line)
                        continue;
                    if (p.queue->fence_symbol == r.fence_symbol && p.queue->fence_overlay == r.fence_overlay && p.queue->fence_colours == colours)
                        continue;
                    p.queue->fence_symbol = r.fence_symbol;
                    p.queue->fence_overlay = r.fence_overlay;
                    p.queue->fence_colours = colours;
                    repainted.push_back(p.id);
                }
            }
            if (r.base.demolished)
            {
                // Its lines go back to plain queues, free to join the next ride put in front of them.
                for (save::model::PathTile& p : f.paths)
                {
                    if (station.queue_line == 0 || !p.queue || p.queue->queue_line_ref != station.queue_line)
                        continue;
                    p.queue->queue_line_ref = 0;
                    p.queue->fence_symbol = rct3::park::kPlainQueueRailing;
                    p.queue->fence_overlay = rct3::park::kPlainQueueRailingOverlay;
                    p.queue->fence_colours = { };
                    railed.push_back(p.id);
                }
                station.queue_line = 0;
                station.queue_tiles = 0;
            }
            else if (const auto line = rct3::park::join_queue_behind(&scene->rides, &f.paths, &scene->grid, ride, s, unused_id(scene)))
            {
                logging::logger("park").info("queue joins ride {} on line {}", ride.value, *line);
                for (const save::model::PathTile& p : f.paths)
                {
                    if (p.queue && p.queue->queue_line_ref == *line)
                        railed.push_back(p.id);
                }
            }
        }
        if (!repainted.empty())
        {
            rail(scene, assets, repainted);
            objects_changed(scene);
        }
        if (railed.empty())
            return;
        rail(scene, assets, railed);
        std::vector<save::model::PathTile> changed;
        for (const u64 id : railed)
        {
            const auto at = std::ranges::find(f.paths, id, &save::model::PathTile::id);
            refresh_around(scene, assets, { at->col, at->row });
            changed.push_back(*at);
        }
        sim_paths(scene, changed, { });
        scene->led_signs.stale = true;
        objects_changed(scene);
    }

    bool drop_footpath_trail(ParkScene* scene)
    {
        ParkFootpaths& f = scene->footpaths;
        if (!f.builder.start)
            return false;
        f.builder.start.reset();
        f.builder.start_height.reset();
        f.builder.trail.clear();
        f.builder.on_slope = false;
        f.lift.reset();
        f.route_goal.reset();
        f.dirty = true;
        return true;
    }

    namespace
    {
        /// Draws `ghost` with the ground's pictures, or all of it with picture `only` when given (none when the scene
        /// has no such picture), as a ghost unless `steady`.
        void draw_ground_ghost(render::Device* device, const ParkScene* scene, const rct3::park::TerrainMesh* ghost, std::optional<std::string_view> only, glm::mat4 transform, const render::SceneLight* light, bool steady = false)
        {
            if (ghost->indices.empty())
                return;
            const auto vertices = device->allocate_transient(std::as_bytes(std::span(ghost->vertices)));
            const auto indices = device->allocate_transient(std::as_bytes(std::span(ghost->indices)));
            if (!vertices || !indices)
                return;
            for (const rct3::park::GroundBatch& batch : ghost->batches)
            {
                const auto texture = only ? scene->ground_textures.find(*only) : scene->ground_textures.find(rct3::park::ground::ground_key(batch.paint, batch.index));
                render::DrawCommand draw;
                draw.pipeline = scene->ground_pipeline;
                draw.vertices = *vertices;
                draw.indices = *indices;
                draw.index_type = render::IndexType::U32;
                draw.first = batch.first;
                draw.count = batch.count;
                draw.transform = transform;
                draw.texture = texture != scene->ground_textures.end() ? texture->second.handle : scene->blank;
                draw.filter = render::Filter::Linear;
                draw.address = render::AddressMode::Repeat;
                draw.light = steady ? *light : ghost_light(*light, scene->clock);
                // A picture drawn whole (an arrow) is a tile of clear pixels round its shape: depth there would hide the
                // raised ghost's deck just under it.
                draw.light.cut_clear = only || batch.paint == rct3::park::GroundPaint::PathA || batch.paint == rct3::park::GroundPaint::PathB || batch.paint == rct3::park::GroundPaint::Queue;
                device->draw(draw);
            }
        }
    } // namespace

    void draw_build_arrow(render::Device* device, const ParkScene* scene, const rct3::park::TerrainMesh* arrow, std::string_view picture, glm::mat4 transform)
    {
        // In its own colours whatever the hour: no sun, no shade, no blinking.
        const render::SceneLight flat { .sky = glm::vec3(1), .ground = glm::vec3(1) };
        draw_ground_ghost(device, scene, arrow, picture, transform, &flat, true);
    }

    bool ground_faded(const ParkScene* scene)
    {
        return scene->see_through_ground || scene->footpaths.under_ground;
    }

    void draw_footpath_ghost(render::Device* device, const ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        draw_ground_ghost(device, scene, &scene->footpaths.ghost, std::nullopt, transform, light);
        if (scene->ground_textures.contains(rct3::park::ground::kPathArrowPicture))
            draw_ground_ghost(device, scene, &scene->footpaths.arrow, rct3::park::ground::kPathArrowPicture, transform, light);
    }

    void draw_raised_footpath_ghost(render::Device* device, const ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        draw_ghost_mesh(device, scene, &scene->footpaths.raised_ghost, transform, light);
    }

} // namespace rct3::scene::park
