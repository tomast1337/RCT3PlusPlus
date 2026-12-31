// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/structure_tools.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/camera.hpp"
#include "park/object/pick.hpp"
#include "park/ride/placement.hpp"
#include "park/tile_shaping.hpp"
#include "parkfile/saved_park.hpp"
#include "parkfile/structure_file.hpp"
#include "scene/ghosts.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/view.hpp"
#include "scene/ride_placing.hpp"
#include "simulation/actions/queue.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/delete_area.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>

namespace rct3::scene
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr std::string_view kGrabName = "structure_grab";
        constexpr std::string_view kPlaceName = "structure_place";
        constexpr glm::vec4 kMarkColour { 1.0f, 0.85f, 0.25f, 0.9f };

        /// Whether tile `t` is marked, counting the drag going on.
        bool marked(const StructureTools* t, const save::model::TerrainGrid* grid, save::model::Tile tile)
        {
            if (t->corner && t->other && tile.col >= std::min(t->corner->col, t->other->col) && tile.col <= std::max(t->corner->col, t->other->col) && tile.row >= std::min(t->corner->row, t->other->row) && tile.row <= std::max(t->corner->row, t->other->row))
                return !t->unmarking;
            return t->marks[static_cast<usize>(tile.row) * static_cast<usize>(grid->width) + static_cast<usize>(tile.col)] != 0;
        }

        std::vector<save::model::Tile> marked_tiles(const StructureTools* t, const save::model::TerrainGrid* grid)
        {
            std::vector<save::model::Tile> out;
            if (t->marks.empty())
                return out;
            for (i32 row = 0; row < grid->height; ++row)
                for (i32 col = 0; col < grid->width; ++col)
                    if (marked(t, grid, { col, row }))
                        out.push_back({ col, row });
            return out;
        }

        /// What `symbol` costs, as the build lists price it; nothing until they are read or for one they lack.
        /// shortcut: found by its symbol alone; match the overlay too once items of two overlays share a symbol.
        units::Money price_of(const BuildMenus* build, std::string_view symbol)
        {
            if (!items_loaded(build))
                return { };
            const auto& items = build->items.get();
            const auto item = std::ranges::find(items, symbol, &rct3::park::BuildItem::symbol);
            return item == items.end() ? units::Money { } : item->price;
        }

        std::optional<std::vector<std::byte>> read_bytes(const std::filesystem::path* path)
        {
            std::ifstream in(*path, std::ios::binary);
            if (!in)
                return std::nullopt;
            std::vector<char> chars { std::istreambuf_iterator<char>(in), { } };
            std::vector<std::byte> bytes(chars.size());
            std::ranges::transform(chars, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
            return bytes;
        }

        void close_panels(park::ParkScene* scene)
        {
            for (const std::string_view name : { kGrabName, kPlaceName })
                if (auto panel = scene->desktop->root().find(name))
                    panel->close();
        }

        /// Starts placing `structure`, or moving the items `moving` names when there are any; false when the
        /// layout has no panel for it.
        bool begin_placing(park::ParkScene* scene, save::model::Structure structure, std::vector<u64> moving, const ui::InterfaceAssets* assets)
        {
            // The layout was checked when the program started.
            // shortcut: turning only, without the game's button that recolours the structure; add it to the part once
            // it is known whether that recolours every item or only those with colours of their own.
            auto held = ui::screens::build::build_delete_area_panel(scene->layout, ui::screens::build::kStructurePlacePart, &*assets->strings);
            if (!held)
                return false;
            stop_structure_tools(scene);
            StructureTools& t = scene->structures;
            t.tool = StructureTools::Tool::Place;
            t.structure = std::move(structure);
            t.moving = std::move(moving);
            t.turn = { };
            auto& panel = scene->desktop->root().add<ui::screens::build::DeleteAreaPanel>(std::string(kPlaceName), std::move(*held), skins::over_tool_row(scene->tool_row_edge, 1));
            panel.set_marked(true);
            logging::logger("park").info("structures: {} {} ({} items)", t.moving.empty() ? "placing" : "moving", t.structure->name, t.structure->pieces.size());
            return true;
        }

    } // namespace

    void stop_structure_tools(park::ParkScene* scene)
    {
        close_panels(scene);
        StructureTools& t = scene->structures;
        const bool shown = !t.marks.empty();
        t.tool = StructureTools::Tool::None;
        t.marks.clear();
        t.corner.reset();
        t.other.reset();
        t.structure.reset();
        t.moving.clear();
        t.solids_of.reset();
        t.ghost_items.clear();
        t.ghost_mesh = { };
        t.pointed_tile.reset();
        t.lift_at.reset();
        t.marks_changed = shown; // The marks go on the next frame
    }

    void toggle_structure_tool(park::ParkScene* scene, StructureTools::Tool tool, const ui::InterfaceAssets* assets)
    {
        StructureTools& t = scene->structures;
        const bool out = t.tool == tool;
        stop_structure_tools(scene);
        if (out)
            return;
        if (tool == StructureTools::Tool::Grab)
        {
            t.tool = tool;
            t.marks.assign(static_cast<usize>(scene->grid.width) * static_cast<usize>(scene->grid.height), 0);
            t.marks_changed = true;
            // The layout was checked when the program started. Over the tool row and the scenery menu's
            // smaller menu.
            if (auto held = ui::screens::build::build_delete_area_panel(scene->layout, ui::screens::build::kStructureGrabPart, &*assets->strings))
                scene->desktop->root().add<ui::screens::build::DeleteAreaPanel>(std::string(kGrabName), std::move(*held), skins::over_tool_row(scene->tool_row_edge, 1));
        }
        else if (tool == StructureTools::Tool::Place)
            t.asked = ui::screens::dialogs::FileDialogMode::Load;
    }

    bool start_structure_placing(park::ParkScene* scene, const std::filesystem::path* file, const ui::InterfaceAssets* assets)
    {
        const auto bytes = read_bytes(file);
        if (!bytes)
            return false;
        std::optional<save::model::Structure> read;
        if (parkfile::is_park_file(*bytes))
        {
            if (auto ours = parkfile::read_structure_file(*bytes))
                read = std::move(*ours);
            else
                logging::logger("park").warning("structures: {}: {}", file->filename().string(), ours.error());
        }
        else if (auto original = save::model::read_structure(*bytes))
            read = std::move(*original);
        else
            logging::logger("park").warning("structures: {}: {}", file->filename().string(), save::model::to_string(original.error()));
        return read && begin_placing(scene, std::move(*read), { }, assets);
    }

    void update_structure_tools(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input, std::span<const ui::PlayCommand> commands)
    {
        StructureTools& t = scene->structures;
        if (t.tool == StructureTools::Tool::Grab)
        {
            // A drag marks the tiles it spans, or unmarks them when it starts on a marked one.
            const auto tile = !input.over_interface ? ground_tile(scene, at, size) : std::nullopt;
            if (input.down && (t.corner || tile))
            {
                if (!t.corner)
                {
                    t.corner = tile;
                    t.unmarking = marked(&t, &scene->grid, *tile);
                }
                if (tile && tile != t.other)
                {
                    t.other = tile;
                    t.marks_changed = true;
                }
            }
            else if (t.corner && t.other)
            {
                for (const save::model::Tile m : marked_tiles(&t, &scene->grid))
                    t.marks[static_cast<usize>(m.row) * static_cast<usize>(scene->grid.width) + static_cast<usize>(m.col)] = 2; // Kept through the reset below
                for (u8& m : t.marks)
                    m = m == 2 ? 1 : 0;
                t.corner.reset();
                t.other.reset();
            }
            if (auto panel = scene->desktop->root().find_as<ui::screens::build::DeleteAreaPanel>(kGrabName))
            {
                const bool any = std::ranges::contains(t.marks, u8 { 1 });
                panel->set_marked(any);
                if (const auto asked = panel->take_action(); asked == ui::screens::build::DeleteAreaAction::Clear)
                {
                    std::ranges::fill(t.marks, 0);
                    t.marks_changed = true;
                }
                else if (asked && *asked != ui::screens::build::DeleteAreaAction::Clear && any)
                {
                    std::vector<u64> ids;
                    save::model::Structure s = rct3::park::pick_structure(marked_tiles(&t, &scene->grid), scene->objects, &scene->models, &scene->grid, &ids);
                    logging::logger("park").info("structures: {} items on {} tiles picked out", s.pieces.size(), std::ranges::count(s.tiles, 1));
                    if (!s.pieces.empty() && *asked == ui::screens::build::DeleteAreaAction::Delete)
                    {
                        t.structure = std::move(s);
                        t.asked = ui::screens::dialogs::FileDialogMode::Save;
                    }
                    else if (!s.pieces.empty())
                        (void)begin_placing(scene, std::move(s), *asked == ui::screens::build::DeleteAreaAction::Move ? std::move(ids) : std::vector<u64> { }, assets);
                }
            }
        }
        if (t.marks_changed)
        {
            rct3::park::TerrainMesh mesh;
            for (const save::model::Tile m : marked_tiles(&t, &scene->grid))
                rct3::park::tile_marks(&mesh, &scene->grid, m.col, m.row, m.col, m.row, rct3::park::TilePart::Whole, kMarkColour);
            park::set_view_lines(device, &scene->delete_marks, &mesh);
            t.marks_changed = false;
        }
        if (t.tool != StructureTools::Tool::Place || !t.structure)
            return;

        auto panel = scene->desktop->root().find_as<ui::screens::build::DeleteAreaPanel>(kPlaceName);
        bool turned = panel && panel->take_action() == ui::screens::build::DeleteAreaAction::Clear;
        if (!park::typing(scene))
            for (const ui::PlayCommand c : commands)
            {
                if (c == ui::PlayCommand::TurnItemRight)
                    t.turn = t.turn.turned(1);
                else if (c == ui::PlayCommand::TurnItemLeft)
                    t.turn = t.turn.turned(-1);
            }
        if (turned)
            t.turn = t.turn.turned(1);

        // Raised with Shift it stays on its tiles; otherwise it follows the ground under the pointer.
        const std::optional<rct3::park::Ray> ray = !input.over_interface && size.x > 0 && size.y > 0 ? std::optional(rct3::park::view_ray(&scene->camera, size.x / size.y, { 2 * at.x / size.x - 1, 1 - 2 * at.y / size.y })) : std::nullopt;
        if (input.shift && t.pointed_tile && t.lift_at)
        {
            if (ray)
                if (const auto h = lifted_height(&*ray, *t.lift_at, t.lift_height))
                    t.height = std::max(t.ground, *h);
        }
        else if (ray)
        {
            const auto distance = rct3::park::object::ground_hit(*ray, &scene->grid);
            const auto tile = ground_tile(scene, at, size);
            t.pointed_tile = tile;
            t.lift_at.reset();
            if (tile && distance)
            {
                t.ground = rct3::park::ride::ride_site(*tile, { 1, 1 }, { }, &scene->grid).height;
                t.height = t.ground;
                if (input.shift)
                {
                    t.lift_at = ray->origin + ray->direction * *distance;
                    t.lift_height = t.height;
                }
            }
        }
        if (!t.pointed_tile)
        {
            t.ghost_items.clear();
            t.ghost_mesh = { };
            return;
        }
        if (t.solids_of != scene->objects.size())
        {
            // Items being moved leave their own room free.
            std::vector<save::model::PlacedObject> others;
            if (!t.moving.empty())
            {
                others = scene->objects;
                for (save::model::PlacedObject& o : others)
                    o.hidden = o.hidden || std::ranges::contains(t.moving, o.id);
            }
            t.solids = rct3::park::path::solid_tiles(t.moving.empty() ? scene->objects : others, &scene->models, &scene->grid);
            t.solids_of = scene->objects.size();
        }
        std::vector<save::model::PlacedObject> placed = rct3::park::structure_objects(&*t.structure, *t.pointed_tile, t.turn, t.height, &scene->models);
        std::erase_if(placed, [&](const save::model::PlacedObject& o) { return !load_object_model(scene, &t.models, assets, &o); });
        const bool moved = placed.size() != t.ghost_items.size() || !std::ranges::equal(placed, t.ghost_items, [](const save::model::PlacedObject& a, const save::model::PlacedObject& b) { return a.col == b.col && a.row == b.row && a.base_height == b.base_height && a.rotation == b.rotation; });
        t.ghost_items = std::move(placed);
        const rct3::park::StructureProblem problem = rct3::park::structure_problem(&*t.structure, *t.pointed_tile, t.turn, t.ghost_items, &scene->models, &t.solids, scene->footpaths.paths, &scene->grid);
        t.cost = { };
        for (const save::model::PlacedObject& o : t.ghost_items)
            if (t.moving.empty())
                t.cost += price_of(&scene->build, o.symbol);
        const bool affordable = !scene->park.cash || *scene->park.cash >= t.cost;
        if (!moved && problem == t.problem && affordable == t.affordable && !t.ghost_mesh.vertices.empty())
            return;
        t.problem = problem;
        t.affordable = affordable;
        t.ghost_mesh = rct3::park::object::object_mesh(t.ghost_items, &scene->models, &scene->grid);
        const glm::vec4 tint = problem == rct3::park::StructureProblem::None && affordable ? kGhostTint : kRefusedTint;
        for (rct3::park::GroundVertex& v : t.ghost_mesh.vertices)
            v.colour *= tint;
        ghost_textures(device, scene, &t.ghost_mesh);
    }

    bool structure_tools_click(park::ParkScene* scene)
    {
        StructureTools& t = scene->structures;
        if (t.tool == StructureTools::Tool::Grab)
            return true; // Its drags mark; a click picks nothing
        if (t.tool != StructureTools::Tool::Place || !t.structure)
            return false;
        if (t.ghost_items.empty() || t.problem != rct3::park::StructureProblem::None)
            return true;
        // The tool stays out for another, as in the game; items moved are set down once (show_changed_scenery).
        if (t.moving.empty())
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceStructure { .pieces = t.ghost_items });
        else if (t.moving.size() == t.ghost_items.size())
            simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::MoveScenery { .objects = t.moving, .to = t.ghost_items });
        logging::logger("park").info("structures: {} {} ({} items) at {},{} height {} turned {}", t.moving.empty() ? "building" : "moving", t.structure->name, t.ghost_items.size(), t.pointed_tile->col, t.pointed_tile->row, t.height, t.turn.value);
        t.ghost_mesh = { };
        return true;
    }

    void draw_structure_ghost(render::Device* device, const park::ParkScene* scene, glm::mat4 transform, const render::SceneLight* light)
    {
        if (scene->structures.tool == StructureTools::Tool::Place && !scene->structures.ghost_mesh.vertices.empty())
            draw_ghost_mesh(device, scene, &scene->structures.ghost_mesh, transform, light);
    }

} // namespace rct3::scene
