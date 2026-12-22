// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/view.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/camera.hpp"
#include "park/view_lines.hpp"
#include "scene/park/scene.hpp"
#include "scene/track/laying.hpp"
#include "simulation/components.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <span>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {
        constexpr glm::vec4 kGridColour { 0.0f, 0.0f, 0.0f, 0.35f };
        constexpr glm::vec4 kContourColour { 1.0f, 1.0f, 1.0f, 0.45f };
        constexpr glm::vec4 kWalkableColour { 0.25f, 0.55f, 1.0f, 0.45f };   ///< Over an enclosure tile animals walk on
        constexpr glm::vec4 kUnwalkableColour { 1.0f, 0.55f, 0.15f, 0.55f }; ///< And over one they keep off
        /// How far from the middle of the view heights are labelled, in world units: farther, they crowd. Our
        /// own value.
        constexpr f32 kLabelReach = 48.0f;
        constexpr glm::vec4 kTickColour { 1.0f, 1.0f, 1.0f, 0.8f };
        constexpr f32 kTickWidth = 0.08f; ///< World units
        constexpr f32 kLabelLift = 0.6f;  ///< Over the path or track, so the label stands above it.
        /// A float younger than this, and this near, in world units, takes another amount rather than
        /// a new float beginning. A held brush shows a sum a few times a second, while pieces
        /// laid one after another on neighbouring tiles each show their own.
        constexpr units::Seconds kMoneyMerge { 0.3f };
        constexpr f32 kMoneyReach = 1.0f;

        void drop(render::Device* device, ViewLines* lines)
        {
            for (const render::BufferHandle b : { lines->vertices, lines->indices })
            {
                if (b)
                    device->destroy_buffer(b);
            }
            *lines = { .stale = lines->stale };
        }

        void update(render::Device* device, ViewLines* lines, bool shown, auto&& make)
        {
            if (!shown)
            {
                drop(device, lines);
                return;
            }
            if (lines->vertices && !lines->stale)
                return;
            const rct3::park::TerrainMesh mesh = make();
            set_view_lines(device, lines, &mesh);
        }

        std::u16string whole(f32 height)
        {
            const std::string text = std::format("{}", std::lround(height));
            return { text.begin(), text.end() };
        }
    } // namespace

    void set_view_lines(render::Device* device, ViewLines* lines, const rct3::park::TerrainMesh* mesh)
    {
        drop(device, lines);
        lines->stale = false;
        if (mesh->indices.empty())
            return;
        auto vertices = device->create_buffer({ render::BufferUsage::Vertex, std::as_bytes(std::span(mesh->vertices)), "view line vertices" });
        auto indices = device->create_buffer({ render::BufferUsage::Index, std::as_bytes(std::span(mesh->indices)), "view line indices" });
        if (!vertices || !indices)
        {
            logging::logger("park").warning("view lines: {}", !vertices ? vertices.error() : indices.error());
            if (vertices)
                device->destroy_buffer(*vertices);
            if (indices)
                device->destroy_buffer(*indices);
            return;
        }
        lines->vertices = *vertices;
        lines->indices = *indices;
        lines->count = static_cast<u32>(mesh->indices.size());
    }

    void update_view_lines(render::Device* device, ParkScene* scene)
    {
        // The track under construction: a tick down to the ground at each end of each piece, the ghost's too. The
        // ghost moves with the pointer, so these are made again each time.
        if (scene->building.heights && scene->building.ride)
        {
            rct3::park::TerrainMesh ticks;
            for (const rct3::park::HeightMark& m : rct3::park::height_marks(track::track_end_points(scene, &scene->building), &scene->grid))
                rct3::park::height_tick(&ticks, m, kTickColour, kTickWidth);
            set_view_lines(device, &scene->height_ticks, &ticks);
        }
        else
            drop(device, &scene->height_ticks);
        update(device, &scene->grid_lines, scene->show_grid, [&] { return rct3::park::grid_lines(&scene->grid, kGridColour); });
        update(device, &scene->contour_lines, scene->show_contours, [&] { return rct3::park::contour_lines(&scene->grid, rct3::park::kContourStep, kContourColour); });
        update(device, &scene->animal_tiles, scene->show_animal_tiles, [&] {
            rct3::park::TerrainMesh mesh;
            const save::model::EnclosureMap& map = scene->enclosures;
            for (i32 row = 0; row < map.rows; ++row)
                for (i32 col = 0; col < map.cols; ++col)
                    if (const auto k = static_cast<usize>(row * map.cols + col); map.at(col, row) && scene->grid.contains(col, row))
                    {
                        // Each tile filled, a little in from its edges so the tiles stay apart, just over the ground.
                        constexpr f32 kInset = 0.06f; ///< Of a tile
                        constexpr f32 kLift = 0.04f;  ///< World units
                        const glm::vec4 colour = k < scene->animal_walkable.size() && scene->animal_walkable[k] ? kWalkableColour : kUnwalkableColour;
                        const auto first = static_cast<u32>(mesh.vertices.size());
                        for (const glm::vec2 corner : { glm::vec2 { kInset, kInset }, glm::vec2 { 1 - kInset, kInset }, glm::vec2 { 1 - kInset, 1 - kInset }, glm::vec2 { kInset, 1 - kInset } })
                        {
                            const f32 x = scene->grid.origin_x + (static_cast<f32>(col) + corner.x) * scene->grid.tile_size_x;
                            const f32 z = scene->grid.origin_z + (static_cast<f32>(row) + corner.y) * scene->grid.tile_size_z;
                            mesh.vertices.push_back({ .position = { x, scene->grid.height_at(x, z).value_or(0.0f) + kLift, z }, .colour = colour, .normal = { 0, 1, 0 } });
                        }
                        for (const u32 i : { 0u, 1u, 2u, 0u, 2u, 3u, 0u, 2u, 1u, 0u, 3u, 2u })
                            mesh.indices.push_back(first + i);
                    }
            return mesh;
        });
    }

    void draw_view_lines(render::Device* device, const ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        for (const ViewLines* lines : { &scene->grid_lines, &scene->contour_lines, &scene->animal_tiles, &scene->land_marks, &scene->delete_marks, &scene->enclosure_marks, &scene->pool_marks, &scene->height_ticks, &scene->tutorial_tiles })
        {
            if (lines->count == 0)
                continue;
            render::DrawCommand draw;
            draw.pipeline = scene->ground_pipeline;
            draw.vertices = { lines->vertices };
            draw.indices = { lines->indices };
            draw.index_type = render::IndexType::U32;
            draw.first = 0;
            draw.count = lines->count;
            draw.transform = transform;
            draw.texture = scene->blank;
            draw.light = *light;
            device->draw(draw);
        }
    }

    void drop_view_lines(render::Device* device, ParkScene* scene)
    {
        drop(device, &scene->grid_lines);
        drop(device, &scene->contour_lines);
        drop(device, &scene->animal_tiles);
        drop(device, &scene->land_marks);
        drop(device, &scene->pool_marks);
        drop(device, &scene->height_ticks);
        drop(device, &scene->tutorial_tiles);
        scene->tutorial_tiles_drawn.reset();
    }

    glm::vec3 tile_point(const save::model::TerrainGrid* grid, save::model::Tile tile)
    {
        const f32 x = grid->world_x(tile.col) + grid->tile_size_x / 2;
        const f32 z = grid->world_z(tile.row) + grid->tile_size_z / 2;
        return { x, grid->height_at(x, z).value_or(0), z };
    }

    void float_money(ParkScene* scene, glm::vec3 at, units::Money amount, bool zero)
    {
        if (!scene->show_money || (amount == units::Money { } && !zero))
            return;
        const auto near = std::ranges::find_if(scene->money, [&](const FloatingMoney& m) { return m.age < kMoneyMerge && (m.amount > units::Money { }) == (amount > units::Money { }) && glm::distance(m.at, at) <= kMoneyReach; });
        if (near != scene->money.end())
            near->amount += amount;
        else
            scene->money.push_back({ at, amount, units::Seconds { } });
    }

    std::vector<ui::widgets::MoneyFloat> money_floats(ParkScene* scene, ui::Point size, const ui::Currency* currency, units::Seconds elapsed)
    {
        // Every attraction's takings are followed, shown or not, so switching them on shows only what comes after.
        for (const auto [e, attraction] : scene->sim.registry.view<const simulation::Attraction>().each())
        {
            i64& seen = scene->income_seen[e];
            const i64 paid = std::exchange(seen, attraction.income.value);
            const auto& nodes = scene->sim.paths.nodes();
            if (!scene->show_guest_payments || attraction.income.value <= paid || !attraction.entrance || attraction.entrance->value >= nodes.size())
                continue;
            const simulation::PathNode& n = nodes[attraction.entrance->value];
            float_money(scene, { scene->grid.world_x(n.tile.col) + scene->grid.tile_size_x / 2, n.height, scene->grid.world_z(n.tile.row) + scene->grid.tile_size_z / 2 }, attraction.income - units::Money { paid });
        }
        for (FloatingMoney& m : scene->money)
            m.age += elapsed;
        std::erase_if(scene->money, [](const FloatingMoney& m) { return m.age >= ui::widgets::kMoneyFloatLife; });
        if (size.x <= 0 || size.y <= 0)
            return { };
        const glm::mat4 view = rct3::park::view_projection(&scene->camera, size.x / size.y);
        std::vector<ui::widgets::MoneyFloat> shown;
        const auto show = [&](const FloatingMoney& m) {
            // Off the screen it waits unseen, as a label would.
            const glm::vec4 clip = view * glm::vec4(m.at.x, m.at.y + kLabelLift, m.at.z, 1.0f);
            if (clip.w <= 0)
                return;
            const glm::vec2 ndc = glm::vec2(clip) / clip.w;
            if (std::abs(ndc.x) > 1 || std::abs(ndc.y) > 1)
                return;
            shown.push_back({ { (ndc.x + 1) / 2 * size.x, (1 - ndc.y) / 2 * size.y }, ui::money_text(currency, units::Money { std::abs(m.amount.value) }), m.amount > units::Money { }, m.age });
        };
        if (scene->show_money)
            for (const FloatingMoney& m : scene->money)
                show(m);
        // What letting go of an enclosure drag would cost stands at the pointer's end of it, still, until then.
        if (const EnclosureTool& t = scene->enclosing; t.marked && t.other && t.marked->cost != units::Money { })
            show({ tile_point(&scene->grid, *t.other), -t.marked->cost, units::Seconds { } });
        // So does what the pool tool's work costs, or pays back.
        if (const PoolTool& t = scene->pooling; t.item && t.working && t.ok && t.cost != units::Money { })
            show({ tile_point(&scene->grid, t.working->second), -t.cost, units::Seconds { } });
        // And what the scenery or structure whose ghost shows would cost, over the ghost.
        if (const RidePlacing& p = scene->placing; p.item && p.step == RidePlacing::Step::Scenery && p.site && !p.ghost_mesh.vertices.empty() && p.item->price != units::Money { })
        {
            const glm::vec3 ground = tile_point(&scene->grid, { p.site->col, p.site->row });
            // A drag shows what its whole run costs; one item, with the ground levelled under it.
            // shortcut: a run's ground levelling is paid but not shown, show it once runs preview their levelling.
            const auto count = static_cast<i64>(p.drag ? std::max<usize>(1, p.drag->fitting.size()) : 1);
            const units::Money levelling = p.drag ? units::Money { } : p.levelling_cost;
            show({ { ground.x, static_cast<f32>(p.site->height), ground.z }, units::Money { -p.item->price.value * count } - levelling, units::Seconds { } });
        }
        if (const StructureTools& t = scene->structures; t.tool == StructureTools::Tool::Place && t.pointed_tile && !t.ghost_mesh.vertices.empty() && t.cost != units::Money { })
            show({ tile_point(&scene->grid, *t.pointed_tile), -t.cost, units::Seconds { } });
        return shown;
    }

    std::vector<ui::widgets::WorldLabel> height_labels(const ParkScene* scene, ui::Point size, ui::screens::info::DistanceUnits units)
    {
        // The construction panel shows the heights of the ride it builds, the view menu every ride's.
        const std::optional<save::model::RideIndex> built = scene->building.heights ? scene->building.ride : std::nullopt;
        if ((!scene->show_path_heights && !scene->show_ride_heights && !built) || size.x <= 0 || size.y <= 0)
            return { };
        const glm::mat4 view = rct3::park::view_projection(&scene->camera, size.x / size.y);
        const glm::vec3 middle = scene->camera.target;
        std::vector<std::pair<f32, ui::widgets::WorldLabel>> found;
        const auto add = [&](glm::vec3 at, std::u16string text) {
            if (glm::distance(glm::vec2(at.x, at.z), glm::vec2(middle.x, middle.z)) > kLabelReach)
                return;
            const glm::vec4 clip = view * glm::vec4(at.x, at.y + kLabelLift, at.z, 1.0f);
            if (clip.w <= 0)
                return;
            const glm::vec2 ndc = glm::vec2(clip) / clip.w;
            if (std::abs(ndc.x) > 1 || std::abs(ndc.y) > 1)
                return;
            found.push_back({ clip.w, { { (ndc.x + 1) / 2 * size.x, (1 - ndc.y) / 2 * size.y }, std::move(text) } });
        };
        const save::model::TerrainGrid& g = scene->grid;
        if (scene->show_path_heights)
        {
            for (const simulation::PathNode& n : scene->sim.paths.nodes())
            {
                if (!n.removed)
                    add({ g.world_x(n.tile.col) + g.tile_size_x / 2, n.height, g.world_z(n.tile.row) + g.tile_size_z / 2 }, whole(n.height));
            }
        }
        if (scene->show_ride_heights)
        {
            for (usize r = 0; r < scene->rides.rides.size(); ++r)
            {
                const save::model::Ride& ride = scene->rides.rides[r];
                if (!ride.track || ride.base.demolished || save::model::RideIndex { r } == built)
                    continue;
                for (const save::model::TrackPiece& p : ride.track->pieces)
                {
                    const auto height = static_cast<f32>(p.height);
                    add({ g.world_x(p.tile_x) + g.tile_size_x / 2, height, g.world_z(p.tile_z) + g.tile_size_z / 2 }, whole(height));
                }
            }
        }
        // The ride under construction: the height over the ground at each end of each piece, and of the ghost.
        if (built)
        {
            for (const rct3::park::HeightMark& m : rct3::park::height_marks(track::track_end_points(scene, &scene->building), &g))
                add(m.at, ui::screens::info::distance_text(m.above, units));
        }
        std::ranges::sort(found, std::greater { }, &std::pair<f32, ui::widgets::WorldLabel>::first);
        std::vector<ui::widgets::WorldLabel> labels;
        labels.reserve(found.size());
        for (auto& [_, label] : found)
            labels.push_back(std::move(label));
        return labels;
    }

} // namespace rct3::scene::park
