// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/land_tools.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/boundary_fence.hpp"
#include "park/camera.hpp"
#include "park/ground/brush.hpp"
#include "park/object/pick.hpp"
#include "park/ride/placement.hpp"
#include "park/view_lines.hpp"
#include "park/water/fill.hpp"
#include "park/waterfall_making.hpp"
#include "scene/objects.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/view.hpp"
#include "scene/ride_placing.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/messages.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/land.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace rct3::scene
{

    namespace
    {
        // Prices, in hundredths: painting one tile (moving the ground is rct3::park::ground::kShapeCost).
        constexpr units::Pixels kTravelSample { 11.3f }; ///< The pointer moves before the way it goes over the ground is read again
        constexpr units::Seconds kLongestStep { 0.1f };  ///< A spray counts a frame as this at most, so a hitch does not jolt the ground
        constexpr f32 kSteepestDrag = 0.5f;              ///< Chosen by eye: a tile tool reads a view steeper than this (the part of the pointer's ray along the ground) as this steep
        constexpr f32 kRumbleQuiet = 0.25f;              ///< Chosen by eye: the rumble of a shaping stroke while the ground stays still
        constexpr units::Seconds kRumbleFade { 0.6f };   ///< Chosen by eye: it takes this long to fall back to that once the ground stops moving

        constexpr std::string_view kPanelName = "land_panel";
        constexpr units::Distance kInFront { 0.01f }; ///< Back along the pointer's ray from the ground it meets

        /// A tab's tools by their pictures, `usable` the first of them that work so far.
        ui::screens::build::LandTab tab_of(const ui::StringTable* strings, std::string_view icon, i32 slot, std::initializer_list<std::string_view> tools, usize usable)
        {
            ui::screens::build::LandTab t { std::string(icon), std::u16string(strings->get(std::format("{}Help", icon))), slot, { } };
            for (const std::string_view tool : tools)
                t.tools.push_back({ std::string(tool), std::u16string(strings->get(std::format("{}Help", tool))), t.tools.size() < usable });
            return t;
        }

        /// The shaping tabs, by their place in the panel.
        constexpr usize kModeTab = 4;
        constexpr usize kLowerTab = 3;
        constexpr usize kRaiseTab = 2;
        constexpr usize kSmoothTab = 1;
        constexpr usize kCliffTab = 1; ///< Of painting
        constexpr usize kTileTab = 0;
        /// The tile tools' pairs, in their tab's order.
        constexpr std::array kTileShapings { rct3::park::TileShaping::Snap, rct3::park::TileShaping::Free, rct3::park::TileShaping::Whole };
        constexpr glm::vec4 kMarkColour { 1.0f, 1.0f, 1.0f, 0.85f };
        constexpr units::Distance kRingPiece { 1.0f }; ///< Length of the pieces the brush's ring is drawn in
        constexpr f32 kRingLift = 0.2f;                ///< Of the ring over the ground, enough not to flicker against it from afar
        constexpr f32 kRingWidth = 0.25f;              ///< Of its line

        /// The smoothing tab's tools, in its order, and where a levelling one levels to.
        enum class Level : u8
        {
            None,
            Pointer, ///< The height under the pointer, as it moves
            Press,   ///< The height where the stroke began
        };
        struct SmoothTool
        {
            rct3::park::ground::GroundSmoothing tool;
            Level level = Level::None;
            bool whole = false; ///< Levels to the whole unit of that height: a pad
        };
        constexpr std::array kSmoothTools {
            SmoothTool { rct3::park::ground::GroundSmoothing::Average }, SmoothTool { rct3::park::ground::GroundSmoothing::Level, Level::Pointer }, SmoothTool { rct3::park::ground::GroundSmoothing::Level, Level::Press }, SmoothTool { rct3::park::ground::GroundSmoothing::Level, Level::Press, true }, SmoothTool { rct3::park::ground::GroundSmoothing::JoinEdges }, SmoothTool { rct3::park::ground::GroundSmoothing::TileEdges },
        };
        /// The brushes, in their tabs' order: the raise tab's, then the lower tab's from kFirstLowerBrush.
        constexpr std::array kShapeBrushes { rct3::park::ground::GroundShape::Ridge, rct3::park::ground::GroundShape::Mountain, rct3::park::ground::GroundShape::Mesa, rct3::park::ground::GroundShape::Hill, rct3::park::ground::GroundShape::Canyon, rct3::park::ground::GroundShape::Trough, rct3::park::ground::GroundShape::Crater };
        constexpr usize kFirstLowerBrush = 4;

        /// How far the corners of `grid` moved from `from`, in height units: what the stroke has paid for so far.
        f32 moved_since(const save::model::TerrainGrid* from, const save::model::TerrainGrid* grid)
        {
            f32 moved = 0;
            for (usize i = 0; i < grid->cells.size(); ++i)
                for (usize k = 0; k < 4; ++k)
                    moved += std::abs(grid->cells[i].corners[k] - from->cells[i].corners[k]);
            return moved;
        }

        u32 tile_key(save::model::Tile t)
        {
            return static_cast<u32>(t.row) << 16 | static_cast<u16>(t.col);
        }

        /// Whether a tool may move the ground of `tile` at all this stroke: owned outright and not refused yet.
        bool shapeable(const park::ParkScene* scene, save::model::Tile tile)
        {
            return rct3::park::owned_outright(&scene->grid.at(tile)) && !scene->land.refused.contains(tile_key(tile));
        }

        /// Gathers what stands on the ground as a stroke starts; the ground under a stroke cannot reach it.
        void start_stroke(park::ParkScene* scene)
        {
            LandTools& l = scene->land;
            l.holds = rct3::park::ground::ground_holds(scene->objects, &scene->models, scene->footpaths.paths, &scene->grid);
            l.refused = l.holds.held;
            l.start = scene->grid;
            ++l.strokes;
            if (l.tool == LandTools::Tool::Shape)
                l.rumble = kRumbleQuiet;
        }

        void end_stroke(LandTools* land)
        {
            LandTools& l = *land;
            l.rumble.reset();
            l.cost_at.reset();
            l.start.reset();
        }

        /// Shapes a copy of the ground `from` with `shape` (which returns what it moved) again until what stands on it lets
        /// every tile it moved go, holding those it refuses for the rest of the stroke. Nothing when a tile refused
        /// still moved.
        template<typename Shape> std::optional<std::pair<save::model::TerrainGrid, f32>> try_shape(LandTools* land, const save::model::TerrainGrid* from, Shape&& shape)
        {
            LandTools& l = *land;
            for (;;)
            {
                save::model::TerrainGrid trial = *from;
                const f32 moved = std::max(0.0f, shape(trial) - rct3::park::ground::limit_ground(&trial, from)); // What a limit stopped is not paid for
                bool again = false;
                for (i32 r = 0; r < trial.height; ++r)
                {
                    for (i32 c = 0; c < trial.width; ++c)
                    {
                        const auto& was = from->at(c, r).corners;
                        const auto& now = trial.at(c, r).corners;
                        if (was == now || !rct3::park::ground::refuses(&l.holds, { c, r }, was, now))
                            continue;
                        if (!l.refused.insert(tile_key({ c, r })).second)
                            return std::nullopt;
                        again = true;
                        // A brush's points round it stay where they are too.
                        if (l.before.width == trial.width && !l.before.held.empty())
                        {
                            for (i32 dr = 0; dr < 2; ++dr)
                                for (i32 dc = 0; dc < 2; ++dc)
                                    l.before.held[static_cast<usize>(r + dr) * static_cast<usize>(trial.width + 1) + static_cast<usize>(c + dc)] = true;
                        }
                    }
                }
                if (!again)
                    return std::pair { std::move(trial), moved };
            }
        }

        /// Asks for the ground to be shaped to `trial` as the stroke's next step, its cost shown from `tile`.
        void ask_ground(park::ParkScene* scene, const save::model::TerrainGrid* trial, save::model::Tile tile)
        {
            simulation::actions::ShapeGround step { .stroke = scene->land.strokes };
            for (i32 r = 0; r < trial->height; ++r)
                for (i32 c = 0; c < trial->width; ++c)
                    if (trial->at(c, r).corners != scene->grid.at(c, r).corners)
                        step.cuts.push_back({ .tile = { c, r }, .corners = trial->at(c, r).corners });
            if (step.cuts.empty())
                return;
            if (!scene->land.cost_at)
                scene->land.cost_at = park::tile_point(&scene->grid, tile);
            simulation::actions::ask(&scene->actions, &scene->sim, std::move(step));
        }

        /// The tiles a tile tool works on with the pointer at `spot`, from the first to the last, and the part.
        struct TileTarget
        {
            save::model::Tile first;
            save::model::Tile last;
            rct3::park::TilePart part = rct3::park::TilePart::Whole;
        };
        std::optional<TileTarget> tile_target(const park::ParkScene* scene, std::optional<glm::vec2> spot)
        {
            if (!spot)
                return std::nullopt;
            const save::model::Tile tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
            if (!scene->grid.contains(tile.col, tile.row))
                return std::nullopt;
            // The first of each pair works on one tile, the second on the brush's square.
            if (scene->land.tile_tool % 2 == 0)
                return TileTarget { tile, tile, rct3::park::part_at({ spot->x - static_cast<f32>(tile.col), spot->y - static_cast<f32>(tile.row) }) };
            const auto tiles = rct3::park::ground::brush_tiles(tile, rct3::park::ground::brush_across(scene->land.brush, scene->grid.tile_size_x), scene->grid.width, scene->grid.height);
            TileTarget t { tile, tile };
            for (const save::model::Tile s : tiles)
            {
                t.first = { std::min(t.first.col, s.col), std::min(t.first.row, s.row) };
                t.last = { std::max(t.last.col, s.col), std::max(t.last.row, s.row) };
            }
            return t;
        }

        void shape(park::ParkScene* scene, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            if (!l.tile)
            {
                const auto target = over ? std::nullopt : tile_target(scene, ground_spot(scene, at, size));
                if (!target)
                    return;
                // The stroke's tiles go up and down with the pointer from the point of the ground it pressed on.
                const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y });
                const auto distance = rct3::park::object::ground_hit(ray, &scene->grid);
                if (!distance)
                    return;
                l.press_at = ray.origin + ray.direction * *distance;
                l.press_height = rct3::park::upright_height(ray, l.press_at, kSteepestDrag).value_or(l.press_at.y);
                l.press_camera = scene->camera;
                l.tile = target->first;
                l.amount = 0;
                start_stroke(scene);
                l.stroke = rct3::park::begin_tile_stroke(&scene->grid, target->first.col, target->first.row, target->last.col, target->last.row, target->part);
            }
            // Read through the view as it was at the press: the view rises with the ground it looks at.
            const auto height = size.y > 0 ? rct3::park::upright_height(rct3::park::view_ray(&l.press_camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y }), l.press_at, kSteepestDrag) : std::nullopt;
            if (!height || *height - l.press_height == l.amount)
                return;
            const f32 amount = *height - l.press_height;
            auto trial = try_shape(&scene->land, &scene->grid, [&](save::model::TerrainGrid& g) { return rct3::park::shape_tiles(&g, &l.stroke, kTileShapings[l.tile_tool / 2], amount, [&](save::model::Tile t) { return shapeable(scene, t); }); });
            if (!trial)
                return;
            l.amount = amount;
            ask_ground(scene, &trial->first, *l.tile);
        }

        /// Makes the marks on the ground again when what the tool out works on changed.
        void mark(render::Device* device, park::ParkScene* scene, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            rct3::park::TerrainMesh mesh;
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            const auto whole = [&](save::model::Tile t) { rct3::park::tile_marks(&mesh, &scene->grid, t.col, t.row, t.col, t.row, rct3::park::TilePart::Whole, kMarkColour); };
            const bool tiles = l.tool == LandTools::Tool::Shape && !l.smoothing && !l.shape;
            if (tiles && l.tile)
                rct3::park::tile_marks(&mesh, &scene->grid, l.stroke.col0, l.stroke.row0, l.stroke.col1, l.stroke.row1, l.stroke.part, kMarkColour);
            else if (tiles)
            {
                if (const auto t = tile_target(scene, spot))
                    rct3::park::tile_marks(&mesh, &scene->grid, t->first.col, t->first.row, t->last.col, t->last.row, t->part, kMarkColour);
            }
            else if (l.tool == LandTools::Tool::Shape || l.tool == LandTools::Tool::Paint)
            {
                // The brush: a ring on the ground, as wide as it reaches. A dragged stroke stays where it began;
                // spraying and painting follow the pointer.
                const std::optional<glm::vec2> middle = l.tool == LandTools::Tool::Shape && !l.spray && l.tile ? std::optional(l.middle) : spot;
                const f32 reach = static_cast<f32>(l.brush) / scene->grid.tile_size_x;
                if (middle && l.tool == LandTools::Tool::Paint)
                {
                    for (const save::model::Tile t : rct3::park::ground::round_brush_tiles(*middle, reach, scene->grid.width, scene->grid.height))
                        whole(t);
                }
                if (middle)
                {
                    // Short pieces, each end on the ground and well over it, so slopes between do not swallow them.
                    const auto radius = static_cast<f32>(l.brush);
                    const i32 pieces = std::clamp(static_cast<i32>(glm::two_pi<f32>() * radius / kRingPiece.value), 24, 256);
                    const auto on_ring = [&](i32 i) {
                        const f32 turn = glm::two_pi<f32>() * static_cast<f32>(i) / static_cast<f32>(pieces);
                        const f32 x = scene->grid.world_x(0) + middle->x * scene->grid.tile_size_x + std::cos(turn) * radius;
                        const f32 z = scene->grid.world_z(0) + middle->y * scene->grid.tile_size_z + std::sin(turn) * radius;
                        return scene->grid.height_at(x, z).transform([&](f32 y) { return glm::vec3 { x, y + kRingLift, z }; });
                    };
                    for (i32 i = 0; i < pieces; ++i)
                    {
                        const auto a = on_ring(i);
                        const auto b = on_ring(i + 1);
                        if (a && b)
                            rct3::park::ground_strip(&mesh, *a, *b, kMarkColour, kRingWidth);
                    }
                }
            }
            else if (l.tool != LandTools::Tool::None)
            {
                std::optional<save::model::Tile> middle = l.tool == LandTools::Tool::Water ? l.tile : std::nullopt;
                if (!middle && l.tool == LandTools::Tool::Waterfall && l.upper_lake && !spot)
                    middle = l.upper_tile;
                if (!middle && spot)
                    middle = save::model::Tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
                if (middle && (l.tool == LandTools::Tool::Water || l.tool == LandTools::Tool::Waterfall) && scene->grid.contains(middle->col, middle->row))
                    whole(*middle);
                else if (middle)
                {
                    for (const save::model::Tile t : rct3::park::ground::brush_tiles(*middle, rct3::park::ground::brush_across(l.brush, scene->grid.tile_size_x), scene->grid.width, scene->grid.height))
                        whole(t);
                }
            }
            std::vector<glm::vec3> marked;
            for (const rct3::park::GroundVertex& v : mesh.vertices)
                marked.push_back(v.position);
            if (marked == l.marked && (scene->land_marks.count > 0) == !marked.empty())
                return;
            l.marked = std::move(marked);
            park::set_view_lines(device, &scene->land_marks, &mesh);
        }

        void brush_shape(park::ParkScene* scene, ui::Point at, ui::Point size, bool over, units::Seconds elapsed)
        {
            LandTools& l = scene->land;
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            const f32 reach = static_cast<f32>(l.brush) / scene->grid.tile_size_x;
            if (!l.tile)
            {
                if (!spot || !scene->grid.contains(static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y))))
                    return;
                l.tile = save::model::Tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
                l.middle = *spot;
                l.press_y = at.y;
                l.amount = 0;
                // A ridge or a canyon runs the way the pointer was going over the ground as it pressed; across the
                // view when it had not moved. The camera looks along (sin yaw, cos yaw) over the ground.
                l.along = l.travel.value_or(glm::vec2 { std::cos(scene->camera.yaw), -std::sin(scene->camera.yaw) });
                ++l.passes; // The stroke's own roughness
                start_stroke(scene);
                l.before = rct3::park::ground::ground_before(&scene->grid, [&](save::model::Tile t) { return shapeable(scene, t); });
            }
            if (l.spray)
            {
                // The shape, a little higher (or deeper) every moment, on the ground as it is under the pointer now.
                if (!spot)
                    return;
                const i32 width = scene->grid.width;
                for (i32 r = std::max(static_cast<i32>(std::floor(spot->y - reach)) - 1, 0); r <= std::min(static_cast<i32>(std::ceil(spot->y + reach)), scene->grid.height - 1); ++r)
                    for (i32 c = std::max(static_cast<i32>(std::floor(spot->x - reach)) - 1, 0); c <= std::min(static_cast<i32>(std::ceil(spot->x + reach)), width - 1); ++c)
                        l.before.corners[static_cast<usize>(r) * static_cast<usize>(width) + static_cast<usize>(c)] = scene->grid.at(c, r).corners;
                const f32 amount = static_cast<f32>(l.spray_speed) * rct3::park::ground::kSprayRate * std::min(elapsed, kLongestStep).value;
                auto trial = try_shape(&scene->land, &scene->grid, [&](save::model::TerrainGrid& g) { return rct3::park::ground::shape_ground(&g, &l.before, *l.shape, *spot, reach, l.along, amount, l.passes); });
                if (!trial)
                    return;
                l.amount += trial->second;
                l.middle = *spot;
                ask_ground(scene, &trial->first, { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) });
                return;
            }
            // A lowering brush digs as the pointer goes down; the other way, each brush makes its shape upside down.
            const bool lowers = rct3::park::ground::shape_share(*l.shape, 0) < 0;
            f32 amount = rct3::park::ground::drag_amount(lowers ? at.y - l.press_y : l.press_y - at.y);
            if (amount == l.amount)
                return;
            const auto shaped = [&](save::model::TerrainGrid& g) { return rct3::park::ground::shape_ground(&g, &l.before, *l.shape, l.middle, reach, l.along, amount, l.passes); };
            auto trial = try_shape(&scene->land, &scene->grid, shaped);
            // Short of cash, the step goes as far as the cash pays for, the ground paid for corner by corner as it moves now.
            const f32 allowance = static_cast<f32>(std::max<i64>(scene->park.cash.value_or(units::Money { }).value - 1, 0)) / rct3::park::ground::kShapeCost;
            for (i32 tries = 0; tries < 8 && trial && scene->park.cash && moved_since(&scene->grid, &trial->first) > allowance; ++tries)
            {
                if (tries == 0)
                    simulation::park::cannot_pay(&scene->park);
                amount = l.amount + (amount - l.amount) * std::min(0.95f, allowance / moved_since(&scene->grid, &trial->first));
                trial = try_shape(&scene->land, &scene->grid, shaped);
            }
            if (!trial)
                return;
            l.amount = amount;
            ask_ground(scene, &trial->first, *l.tile);
        }

        void smooth(park::ParkScene* scene, ui::Point at, ui::Point size, bool over, units::Seconds elapsed)
        {
            LandTools& l = scene->land;
            const SmoothTool tool = kSmoothTools[*l.smoothing];
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            const f32 reach = static_cast<f32>(l.brush) / scene->grid.tile_size_x;
            if (!l.tile)
            {
                if (!spot || !scene->grid.contains(static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y))))
                    return;
                l.tile = save::model::Tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
                start_stroke(scene);
                l.middle = *spot;
                l.press_y = at.y;
                l.amount = 0;
                // Levelling works to the height of the ground pressed on.
                const save::model::TerrainGrid& g = scene->grid;
                l.target = g.height_at(g.origin_x + spot->x * g.tile_size_x, g.origin_z + spot->y * g.tile_size_z).value_or(0);
                if (tool.whole)
                    l.target = rct3::park::ground::whole_level(l.target);
            }
            const auto free = [&](save::model::Tile t) { return shapeable(scene, t); };
            if (!l.spray)
            {
                // Dragged: the ground the stroke found, worked further the further the pointer is from its press.
                const f32 share = std::max(std::abs(at.y - l.press_y) - rct3::park::ground::kDragDeadZone.value, 0.0f) * rct3::park::ground::kSmoothDragRate;
                if (share == l.amount || !l.start)
                    return;
                auto trial = try_shape(&scene->land, &*l.start, [&](save::model::TerrainGrid& g) { return rct3::park::ground::smooth_ground(&g, tool.tool, l.middle, reach, share, std::numeric_limits<f32>::infinity(), l.target, 1, free); });
                if (!trial)
                    return;
                l.amount = share;
                ask_ground(scene, &trial->first, *l.tile);
                return;
            }
            // Sprayed: all the way, at an even speed, under the pointer as it is now.
            if (!spot)
                return;
            if (tool.level == Level::Pointer)
                l.target = rct3::park::ground::mean_height(&scene->grid, *spot, 1);
            const f32 most = static_cast<f32>(l.spray_speed) * rct3::park::ground::kSprayRate * rct3::park::ground::kSmoothSprayShare * std::min(elapsed, kLongestStep).value;
            const u64 seed = ++l.passes;
            auto trial = try_shape(&scene->land, &scene->grid, [&](save::model::TerrainGrid& g) { return rct3::park::ground::smooth_ground(&g, tool.tool, *spot, reach, 1, most, l.target, seed, free); });
            if (!trial || trial->second <= 0)
                return;
            l.amount += trial->second;
            ask_ground(scene, &trial->first, { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) });
        }

        void paint(park::ParkScene* scene, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            if (!spot || (l.tile && *spot == l.middle) || (l.cliff ? *l.cliff >= l.cliffs.size() : l.surface >= l.surfaces.size()))
                return;
            l.tile = save::model::Tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
            l.middle = *spot;
            simulation::actions::PaintGround paint { .surface = l.cliff ? l.cliffs[*l.cliff].index : l.surfaces[l.surface].index, .cliff = l.cliff.has_value() };
            for (const save::model::Tile t : rct3::park::ground::round_brush_tiles(*spot, static_cast<f32>(l.brush) / scene->grid.tile_size_x, scene->grid.width, scene->grid.height))
                paint.tiles.push_back(t);
            simulation::actions::ask(&scene->actions, &scene->sim, std::move(paint));
        }

        /// A click with the water tool: takes the lake clicked away, or pours one up to the height clicked.
        void pour(park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            if (l.tile || over || size.x <= 0 || size.y <= 0)
                return; // Once a press
            const save::model::TerrainGrid& g = scene->grid;
            const rct3::park::Ray ray = rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y });
            const auto distance = rct3::park::object::ground_hit(ray, &g);
            if (!distance)
                return;
            // The water starts on the tile the pointer was over just before meeting the ground: the one in front of
            // a cliff wall clicked, else the one clicked.
            const glm::vec3 front = ray.origin + ray.direction * (*distance - kInFront.value);
            const save::model::Tile tile { static_cast<i32>(std::floor((front.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((front.z - g.origin_z) / g.tile_size_z)) };
            if (!g.contains(tile.col, tile.row))
                return;
            l.tile = tile;
            const f32 height = ray.origin.y + ray.direction.y * *distance;
            const auto& paths = scene->footpaths.paths;
            const auto allowed = [&](save::model::Tile t) { return rct3::park::owned_outright(&g.at(t)) && std::ranges::none_of(paths, [&](const save::model::PathTile& p) { return p.col == t.col && p.row == t.row && !p.elevation; }); };
            const auto& bodies = scene->footpaths.water.bodies;
            const auto lake = std::ranges::find_if(bodies, [&](const save::model::WaterBody& b) { return rct3::park::water::holds(&b, *l.tile); });
            if (lake != bodies.end() && height < lake->level)
            {
                // The ground clicked is under the lake: the click was on its surface. A lake with waterfalls goes
                // only once the player said so.
                const auto on_lake = [&](const save::model::WorldPoint3& p) { return rct3::park::water::holds(&*lake, { static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((p.z - g.origin_z) / g.tile_size_z)) }); };
                if (allowed(*l.tile) && std::ranges::any_of(scene->footpaths.waterfalls, [&](const save::model::Waterfall& f) { return on_lake(f.top) || on_lake(f.bottom); }))
                    return park::ask_remove_lake(scene, &*assets->strings, &assets->palette, *l.tile);
                return remove_lake(scene, *l.tile);
            }
            if (auto poured = rct3::park::water::pour_water(&scene->footpaths.water, &g, *l.tile, height, allowed))
            {
                // Water that would take in a lake with waterfalls is not poured: the player is asked whether those
                // falls should go, and pours again once they have.
                const auto& falls = scene->footpaths.waterfalls;
                if (const auto flooded = rct3::park::water::flooded_falls(&scene->footpaths.water, &*poured, falls, &g); !flooded.empty())
                {
                    std::vector<save::model::WorldPoint3> tops;
                    for (const usize i : flooded)
                        tops.push_back(falls[i].top);
                    return park::ask_flood_falls(scene, &*assets->strings, &assets->palette, std::move(tops));
                }
            }
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PourWater { .tile = *l.tile, .level = height });
        }

        /// A click with the waterfall tool: picks the first lake, or makes the waterfall to the second.
        void pick_lake(park::ParkScene* scene, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            if (l.tile)
                return; // Once a press
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            if (!spot)
                return;
            const save::model::Tile tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
            l.tile = tile;
            const auto& bodies = scene->footpaths.water.bodies;
            const auto lake = std::ranges::find_if(bodies, [&](const save::model::WaterBody& b) { return rct3::park::water::holds(&b, tile); });
            if (lake == bodies.end())
                return;
            const auto index = static_cast<usize>(lake - bodies.begin());
            if (!l.upper_lake)
            {
                l.upper_lake = index;
                l.upper_tile = tile;
                return;
            }
            l.upper_lake.reset();
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::MakeWaterfall { .upper = l.upper_tile, .lower = tile });
        }

    } // namespace

    /// shortcut: the old panels stay hidden among the objects; drop them when objects can be taken out.
    void land_owned_changed(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        wait_for_build(scene);
        // A panel that moves (a laser fence's beams) is drawn from its bones, apart from the other objects.
        std::erase_if(scene->boned_rides, [&](const park::ParkScene::BonedRide& b) { return b.ride == entt::null && b.object.value < scene->objects.size() && std::ranges::contains(scene->fence_panels, scene->objects[b.object.value].id); });
        for (save::model::PlacedObject& o : scene->objects)
            if (std::ranges::contains(scene->fence_panels, o.id))
                o.hidden = true;
        scene->fence_panels.clear();
        const save::model::Park& park = scene->park_model.park;
        rct3::park::BoundaryFence fence = rct3::park::boundary_fence(park.fence_symbol, park.fence_overlay, &scene->grid, scene->footpaths.paths, save::model::last_look_id(scene->objects));
        if (!fence.pieces.empty() && load_object_model(scene, &scene->placing.models, assets, &fence.pieces.front()))
        {
            const auto& colours = scene->models.at(rct3::park::object::model_key(&fence.pieces.front())).default_colours;
            for (save::model::PlacedObject& panel : fence.pieces)
            {
                panel.colours = colours;
                scene->fence_panels.push_back(panel.id);
                scene->objects.push_back(std::move(panel));
                park::animate_scenery(device, scene, save::model::PlacedObjectIndex { scene->objects.size() - 1 });
            }
            scene->leans.merge(fence.leans);
        }
        objects_changed(scene);
    }

    void read_ground_surfaces(LandTools* l, const ui::InterfaceAssets* assets)
    {
        if (std::exchange(l->surfaces_read, true) || !assets->install)
            return;
        for (const std::string_view name : rct3::park::ground::kGroundFiles)
        {
            const auto found = assets->install->find(name);
            if (!found)
                continue;
            for (const auto& [paint, into] : { std::pair { rct3::park::GroundPaint::Surface, &l->surfaces }, std::pair { rct3::park::GroundPaint::Cliff, &l->cliffs } })
            {
                auto more = rct3::park::ground::ground_surfaces(&*found, paint);
                if (!more)
                {
                    logging::logger("park").warning("{}: {}", name, more.error());
                    break;
                }
                into->insert(into->end(), std::make_move_iterator(more->begin()), std::make_move_iterator(more->end()));
            }
        }
    }

    namespace
    {
        /// A press with the buying tool: buys what is on sale under the brush, once for each tile the pointer moves to.
        void buy(park::ParkScene* scene, ui::Point at, ui::Point size, bool over)
        {
            LandTools& l = scene->land;
            const auto spot = over ? std::nullopt : ground_spot(scene, at, size);
            if (!spot)
                return;
            const save::model::Tile tile { static_cast<i32>(std::floor(spot->x)), static_cast<i32>(std::floor(spot->y)) };
            if (l.tile == tile || !scene->grid.contains(tile.col, tile.row))
                return;
            l.tile = tile;
            const auto tiles = rct3::park::ground::brush_tiles(tile, rct3::park::ground::brush_across(l.brush, scene->grid.tile_size_x), scene->grid.width, scene->grid.height);
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::BuyLand { .tiles = { tiles.begin(), tiles.end() }, .what = l.buying });
        }

        std::optional<ui::screens::build::LandPanel&> panel_of(const park::ParkScene* scene)
        {
            return scene->desktop->root().find_as<ui::screens::build::LandPanel>(kPanelName);
        }

        /// The panel with the tabs of the tool out: shaping's, or painting's with the surfaces read.
        void open_panel(park::ParkScene* scene, const ui::InterfaceAssets* assets)
        {
            const LandTools& l = scene->land;
            const ui::StringTable& strings = *assets->strings;
            auto panel = panel_of(scene);
            if (!panel)
            {
                // The layout was checked when the program started.
                auto place = ui::screens::build::read_build_panel(scene->layout, ui::screens::build::kLandPanelPart);
                if (!place)
                    return;
                panel = scene->desktop->root().add<ui::screens::build::LandPanel>(std::string(kPanelName), ui::game_skins::land_panel_style(&assets->palette, scene->tool_row_edge, std::move(*place)), &strings);
            }
            std::vector<ui::screens::build::LandTab> tabs;
            ui::screens::build::LandPick chosen;
            if (l.tool == LandTools::Tool::Buy)
            {
                ui::screens::build::LandTab buying { "ParkInfoIcon_BuyLand", std::u16string(strings.get("Park_BuyLandHelp")), 2, { } };
                buying.tools.push_back({ "ParkInfoIcon_BuyLand", std::u16string(strings.get("Park_BuyLandHelp")), true });
                buying.tools.push_back({ "ParkInfoIcon_BuyConstructionRites", std::u16string(strings.get("Park_BuyConstructionRitesHelp")), true });
                tabs.push_back(std::move(buying));
                chosen = { 0, l.buying == rct3::park::LandBuy::Rights ? 1U : 0U };
            }
            else if (l.tool == LandTools::Tool::Paint)
            {
                ui::screens::build::LandTab base { "Land_Brush_Paint_Base", std::u16string(strings.get("Land_Brush_Paint_BaseHelp")), 4, { } };
                for (const rct3::park::ground::GroundSurface& s : l.surfaces)
                    base.tools.push_back({ s.icon, std::u16string(strings.get(s.help)), true });
                tabs.push_back(std::move(base));
                ui::screens::build::LandTab cliff { "Land_Brush_Paint_Cliff", std::u16string(strings.get("Land_Brush_Paint_CliffHelp")), 5, { } };
                for (const rct3::park::ground::GroundSurface& s : l.cliffs)
                    cliff.tools.push_back({ s.icon, std::u16string(strings.get(s.help)), true });
                tabs.push_back(std::move(cliff));
                chosen = l.cliff ? ui::screens::build::LandPick { kCliffTab, *l.cliff } : ui::screens::build::LandPick { 0, l.surface };
            }
            else
            {
                tabs.push_back(tab_of(&strings, "Land_Vertex", 2, { "Land_Vertex_Neighbour", "Land_Vertex_Neighbour2", "Land_Vertex_Freeform", "Land_Vertex_Freeform2", "Land_Vertex_Quantised1", "Land_Vertex_Quantised2" }, kTileShapings.size() * 2));
                tabs.push_back(tab_of(&strings, "Land_Brush_Height_Smooth", 3, { "Land_Brush_Height_Smooth_Average", "Land_Brush_Height_Smooth_FlatMove", "Land_Brush_Height_Smooth_Flat", "Land_Brush_Height_Smooth_Flat1", "Land_Brush_Height_Smooth_Round", "Land_Brush_Height_Smooth_Square" }, kSmoothTools.size()));
                // Each brush still works both ways: a lower brush dragged up raises the ground.
                tabs.push_back(tab_of(&strings, "Land_Brush_Height_Raise", 4, { "Land_Brush_Height_Raise_Ridge", "Land_Brush_Height_Raise_Mountain", "Land_Brush_Height_Raise_Mesa", "Land_Brush_Height_Raise_Hill" }, kFirstLowerBrush));
                tabs.push_back(tab_of(&strings, "Land_Brush_Height_Lower", 5, { "Land_Brush_Height_Lower_Canyon", "Land_Brush_Height_Lower_Ditch", "Land_Brush_Height_Lower_Crater" }, kShapeBrushes.size() - kFirstLowerBrush));
                ui::screens::build::LandTab mode = tab_of(&strings, "Land_Brush_Height_Mode", 0, { "Land_Brush_Height_Mode_Spray", "Land_Brush_Height_Mode_Drag" }, 2);
                mode.setting = true;
                mode.on = l.spray ? 0 : 1;
                mode.number = "Land_Brush_Height_Mode_SpraySpeed";
                mode.number_help = std::u16string(strings.get("Land_Brush_Height_Mode_SpraySpeedHelp"));
                mode.number_value = l.spray_speed;
                mode.number_most = rct3::park::ground::kFastestSpray;
                tabs.push_back(std::move(mode));
                chosen = { kTileTab, l.tile_tool };
                if (l.smoothing)
                    chosen = { kSmoothTab, *l.smoothing };
                else if (l.shape)
                {
                    const auto brush = static_cast<usize>(std::ranges::find(kShapeBrushes, *l.shape) - kShapeBrushes.begin());
                    chosen = brush < kFirstLowerBrush ? ui::screens::build::LandPick { kRaiseTab, brush } : ui::screens::build::LandPick { kLowerTab, brush - kFirstLowerBrush };
                }
            }
            panel->show(std::move(tabs), chosen, l.brush, rct3::park::ground::kLargestBrush);
        }
    } // namespace

    void toggle_land_tool(park::ParkScene* scene, LandTools::Tool tool, const ui::InterfaceAssets* assets)
    {
        const bool out = scene->land.tool == tool;
        stop_land_tools(scene);
        if (out)
            return;
        scene->land.tool = tool;
        if (tool == LandTools::Tool::Paint)
            read_ground_surfaces(&scene->land, assets);
        if (tool != LandTools::Tool::Water && tool != LandTools::Tool::Waterfall)
            open_panel(scene, assets);
    }

    void buy_land_tool(park::ParkScene* scene, rct3::park::LandBuy what, const ui::InterfaceAssets* assets)
    {
        stop_land_tools(scene);
        scene->land.tool = LandTools::Tool::Buy;
        scene->land.buying = what;
        open_panel(scene, assets);
    }

    void stop_land_tools(park::ParkScene* scene)
    {
        LandTools& l = scene->land;
        if (auto panel = panel_of(scene))
            panel->hide();
        l.tool = LandTools::Tool::None;
        end_stroke(&scene->land);
        l.tile.reset();
        l.holds = { };
        l.before = { };
        l.stroke = { };
        l.upper_lake.reset();
    }

    bool land_tool(const park::ParkScene* scene)
    {
        return scene->land.tool != LandTools::Tool::None;
    }

    bool delete_waterfall(park::ParkScene* scene, ui::Point at, ui::Point size)
    {
        if (scene->land.tool != LandTools::Tool::Waterfall)
            return false;
        const auto spot = ground_spot(scene, at, size);
        if (!spot)
            return false;
        const save::model::TerrainGrid& g = scene->grid;
        const auto& falls = scene->footpaths.waterfalls;
        const auto fall = rct3::park::waterfall_at(falls, g.origin_x + spot->x * g.tile_size_x, g.origin_z + spot->y * g.tile_size_z);
        if (!fall)
            return false;
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveWaterfalls { .tops = { falls[*fall].top } });
        return true;
    }

    void remove_lake(park::ParkScene* scene, save::model::Tile tile)
    {
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveLake { .tile = tile });
    }

    void remove_falls(park::ParkScene* scene, std::span<const save::model::WorldPoint3> tops)
    {
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveWaterfalls { .tops = { tops.begin(), tops.end() } });
    }

    void show_changed_ground(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        std::vector<simulation::actions::GroundChanged>& changed = scene->actions.changed.ground;
        if (changed.empty())
            return;
        LandTools& l = scene->land;
        std::optional<rct3::park::TileRect> touched;
        bool everywhere = false;
        bool seated = false;
        for (const simulation::actions::GroundChanged& c : changed)
        {
            const auto at = park::tile_point(&scene->grid, { (c.first.col + c.last.col) / 2, (c.first.row + c.last.row) / 2 });
            if (c.by == simulation::actions::GroundChanged::By::Bought)
            {
                park::float_money(scene, at, -c.cost); // The fence round the land follows (Changed::land_owned)
                continue;
            }
            // A stroke shows one sum, where it first paid, that grows while the stroke goes and floats away once it stops.
            if (c.cost != units::Money { })
            {
                const glm::vec3 sum_at = l.cost_at.value_or(at);
                const auto sum = std::ranges::find_if(scene->money, [&](const park::FloatingMoney& m) { return m.at == sum_at && m.amount < units::Money { }; });
                if (sum == scene->money.end())
                    park::float_money(scene, sum_at, -c.cost);
                else
                {
                    sum->amount -= c.cost;
                    sum->age = { };
                }
            }
            if (c.by == simulation::actions::GroundChanged::By::Shaped && l.rumble)
                l.rumble = 1.0f;
            seated = seated || c.seated;
            // A lake that changed may reach far; a moved corner shades the tiles beside those round it.
            everywhere = everywhere || c.water;
            rct3::park::TileRect rect { c.first.col, c.first.row, c.last.col + 1, c.last.row + 1 };
            if (c.by == simulation::actions::GroundChanged::By::Shaped)
                rect = rect.grown(1);
            touched = !touched ? rect : rct3::park::TileRect { std::min(touched->col, rect.col), std::min(touched->row, rect.row), std::max(touched->end_col, rect.end_col), std::max(touched->end_row, rect.end_row) };
        }
        const bool redraw = everywhere || touched;
        changed.clear();
        if (redraw)
            park::rebuild_ground(device, scene, assets, everywhere ? std::nullopt : touched);
        // Items standing on the ground are drawn at its new height once built again.
        if (seated)
        {
            scene->levels = { };
            scene->since_rebuild = park::kObjectRebuildInterval;
        }
    }

    void update_land_tools(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, units::Seconds elapsed)
    {
        LandTools& l = scene->land;
        if (l.rumble)
            l.rumble = std::max(kRumbleQuiet, *l.rumble - elapsed.value / kRumbleFade.value);
        if (auto panel = panel_of(scene); panel && (l.tool == LandTools::Tool::Shape || l.tool == LandTools::Tool::Paint || l.tool == LandTools::Tool::Buy))
        {
            if (panel->take_closed())
            {
                stop_land_tools(scene); // Closed by the player
                return;
            }
            l.brush = panel->brush();
            if (l.tool == LandTools::Tool::Shape)
                l.spray_speed = panel->number(kModeTab);
            if (const auto pick = panel->take_pick(); pick && l.tool == LandTools::Tool::Buy)
            {
                l.tile.reset();
                l.buying = pick->tool == 1 ? rct3::park::LandBuy::Rights : rct3::park::LandBuy::Land;
            }
            else if (pick && l.tool == LandTools::Tool::Paint)
            {
                l.tile.reset();
                if (pick->tab == kCliffTab)
                    l.cliff = pick->tool;
                else
                {
                    l.cliff.reset();
                    l.surface = pick->tool;
                }
            }
            else if (pick && l.tool == LandTools::Tool::Shape && pick->tab == kModeTab)
                l.spray = pick->tool == 0;
            else if (pick && l.tool == LandTools::Tool::Shape)
            {
                l.tile.reset();
                l.smoothing.reset();
                if (pick->tab == kSmoothTab && pick->tool < kSmoothTools.size())
                    l.smoothing = pick->tool;
                if (pick->tab == kTileTab && pick->tool < kTileShapings.size() * 2)
                    l.tile_tool = pick->tool;
                if (pick->tab == kRaiseTab && pick->tool < kFirstLowerBrush)
                    l.shape = kShapeBrushes[pick->tool];
                else if (pick->tab == kLowerTab && kFirstLowerBrush + pick->tool < kShapeBrushes.size())
                    l.shape = kShapeBrushes[kFirstLowerBrush + pick->tool];
                else
                    l.shape.reset();
            }
        }
        if (l.tool == LandTools::Tool::None || !input.down)
        {
            end_stroke(&scene->land);
            l.tile.reset();
            // Which way the pointer goes over the ground, read again each time it has gone a little way.
            if (l.tool != LandTools::Tool::Shape || !l.shape || input.over_interface)
                l.travel_from.reset();
            else if (!l.travel_from || glm::distance(glm::vec2 { at.x, at.y }, l.travel_from->first) > kTravelSample.value)
            {
                if (const auto spot = ground_spot(scene, at, size))
                {
                    if (l.travel_from && *spot != l.travel_from->second)
                        l.travel = glm::normalize(*spot - l.travel_from->second);
                    l.travel_from = std::pair { glm::vec2 { at.x, at.y }, *spot };
                }
            }
        }
        else if (l.tool == LandTools::Tool::Shape && l.smoothing)
            smooth(scene, at, size, input.over_interface, elapsed);
        else if (l.tool == LandTools::Tool::Shape && l.shape)
            brush_shape(scene, at, size, input.over_interface, elapsed);
        else if (l.tool == LandTools::Tool::Shape)
            shape(scene, at, size, input.over_interface);
        else if (l.tool == LandTools::Tool::Paint)
            paint(scene, at, size, input.over_interface);
        else if (l.tool == LandTools::Tool::Waterfall)
            pick_lake(scene, at, size, input.over_interface);
        else if (l.tool == LandTools::Tool::Buy)
            buy(scene, at, size, input.over_interface);
        else
            pour(scene, assets, at, size, input.over_interface);
        mark(device, scene, at, size, input.over_interface);
    }

} // namespace rct3::scene
