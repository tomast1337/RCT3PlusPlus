// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/enclosure_tools.hpp"

#include "core/types.hpp"
#include "park/boundary_fence.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/support/columns.hpp"
#include "park/tile_shaping.hpp"
#include "scene/objects.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/ride_placing.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/game_speed.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/systems.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/animal_names.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/build/enclosures.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/screens/park_view/tool_row.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <set>
#include <utility>

namespace rct3::scene
{

    namespace
    {
        constexpr glm::vec4 kMarkColour { 0.45f, 0.9f, 0.4f, 0.9f };
        constexpr glm::vec4 kRefusedColour { 1.0f, 0.35f, 0.3f, 0.9f };
        bool deleting(const park::EnclosureTool* t)
        {
            return t->item && t->item->symbol == rct3::park::kEnclosureDelete;
        }

        /// The area marked, as its least and greatest column and row.
        std::array<i32, 4> marked(save::model::Tile a, save::model::Tile b)
        {
            return { std::min(a.col, b.col), std::min(a.row, b.row), std::max(a.col, b.col), std::max(a.row, b.row) };
        }

        /// What a length of fence `fence` costs and pays back, as the enclosure list prices it; nothing until
        /// the list is read.
        rct3::park::FencePrice fence_price(const BuildMenus* build, std::string_view fence)
        {
            const auto& items = build->items;
            if (items_loaded(build))
                for (const rct3::park::BuildItem& i : items.get())
                    if (i.kind == rct3::park::BuildKind::EnclosureFence && i.symbol == fence)
                        return { .build = i.price, .refund = i.refund };
            return { };
        }

        /// What letting go of the drag now would do, worked out again only once the area marked changes.
        const park::EnclosureTool::Marked& marked_now(park::ParkScene* scene)
        {
            park::EnclosureTool& t = scene->enclosing;
            const auto area = marked(*t.corner, *t.other);
            if (t.marked && t.marked->area == area)
                return *t.marked;
            save::model::EnclosureMap map = scene->enclosures;
            const auto free = [&](save::model::Tile at) { return scene->grid.contains(at.col, at.row) && !t.kept[static_cast<usize>(at.row * scene->grid.width + at.col)]; };
            if (deleting(&t))
                rct3::park::unenclose(&map, *t.corner, *t.other, free);
            else
                (void)rct3::park::enclose(&map, &scene->grid, *t.corner, *t.other, &t.item->symbol, free);
            const auto price = [&](std::string_view fence) { return fence_price(&scene->build, fence); };
            const units::Money cost = rct3::park::fence_cost(&scene->enclosures, &map, price);
            return t.marked.emplace(park::EnclosureTool::Marked { .area = area, .enclosures = std::move(map), .cost = cost });
        }

        /// Whether the park can pay `cost`.
        bool affordable(const park::ParkScene* scene, units::Money cost)
        {
            return !scene->park.cash || *scene->park.cash >= cost;
        }

        /// Whether an animal may come down on `tile`: on the park's own land. Outside every enclosure it gets out as
        /// its crate opens.
        bool crate_allowed(const save::model::TerrainGrid* grid, save::model::Tile tile)
        {
            return grid->contains(tile.col, tile.row) && rct3::park::owned_outright(&grid->at(tile.col, tile.row));
        }

        constexpr std::string_view kPanelName = "enclosure_panel";

        std::optional<ui::screens::build::EnclosurePanel&> panel_of(const park::ParkScene* scene)
        {
            return scene->desktop->root().find_as<ui::screens::build::EnclosurePanel>(kPanelName);
        }

        /// What the enclosure panel offers on each page, in its order; nothing while the build items are still read.
        struct Offered
        {
            std::vector<const rct3::park::BuildItem*> fences; ///< Weakest first, the delete tool last
            std::vector<const rct3::park::BuildItem*> houses;
            std::vector<const rct3::park::BuildItem*> toys;
        };

        Offered offered(const BuildMenus* build)
        {
            Offered out;
            if (!items_loaded(build))
                return out;
            const rct3::park::BuildItem* del = nullptr;
            for (const rct3::park::BuildItem& i : build->items.get())
            {
                if (i.kind == rct3::park::BuildKind::EnclosureFence && i.symbol == rct3::park::kEnclosureDelete)
                    del = &i;
                else if (i.kind == rct3::park::BuildKind::EnclosureFence)
                    out.fences.push_back(&i);
                else if (i.kind == rct3::park::BuildKind::Shelter)
                    out.houses.push_back(&i);
                else if (i.kind == rct3::park::BuildKind::AnimalToy)
                    out.toys.push_back(&i);
            }
            std::ranges::stable_sort(out.fences, { }, &rct3::park::BuildItem::strength);
            if (del != nullptr)
                out.fences.push_back(del);
            return out;
        }

        /// Follows the enclosure panel: closed, it puts its tool away; a pick takes out the tool for it.
        void follow_panel(park::ParkScene* scene)
        {
            auto panel = panel_of(scene);
            if (!panel)
                return;
            if (panel->take_closed())
            {
                if (scene->placing.item && scene->placing.item->kind == rct3::park::BuildKind::Shelter)
                    stop_ride_placing(scene);
                return stop_enclosing(scene);
            }
            if (!panel->showing())
                return;
            if (panel->take_walking_tiles())
            {
                scene->show_animal_tiles = !scene->show_animal_tiles;
                if (auto tools = scene->desktop->root().find_as<ui::screens::park_view::ToolRow>(park::kToolsName))
                    tools->set_switch(ui::screens::park_view::ToolItem::AnimalTiles, scene->show_animal_tiles);
            }
            panel->set_walking_tiles(scene->show_animal_tiles);
            if (panel->take_turn() && scene->placing.item)
                scene->placing.turn = scene->placing.turn.turned(1);
            const auto pick = panel->picked();
            if (!panel->take_change() || !pick)
                return;
            const Offered offer = offered(&scene->build);
            using enum ui::screens::build::EnclosurePage;
            const auto& from = pick->page == Fences ? offer.fences : pick->page == Houses ? offer.houses : offer.toys;
            if (pick->choice >= from.size())
                return;
            // A house is placed as scenery is; the others are this file's tools.
            if (pick->page == Houses)
            {
                scene->enclosing = park::EnclosureTool { .drawn = scene->enclosing.drawn };
                (void)start_ride_placing(scene, from[pick->choice]);
            }
            else
            {
                stop_ride_placing(scene);
                (void)start_enclosing(scene, from[pick->choice]);
            }
        }
    } // namespace

    bool start_enclosing(park::ParkScene* scene, const rct3::park::BuildItem* item)
    {
        if (item->kind != rct3::park::BuildKind::EnclosureFence && item->kind != rct3::park::BuildKind::Animal && item->kind != rct3::park::BuildKind::AnimalToy)
            return false;
        scene->enclosing.item = *item;
        scene->enclosing.corner.reset();
        scene->enclosing.other.reset();
        return true;
    }

    void stop_enclosing(park::ParkScene* scene)
    {
        if (auto panel = panel_of(scene))
            panel->hide();
        scene->enclosing = park::EnclosureTool { .drawn = scene->enclosing.drawn }; // The marks go on the next frame
    }

    bool enclosure_panel_open(const park::ParkScene* scene)
    {
        const auto panel = panel_of(scene);
        return panel && panel->showing();
    }

    void toggle_enclosure_panel(park::ParkScene* scene, const ui::InterfaceAssets* assets, const ui::Currency* currency)
    {
        auto panel = panel_of(scene);
        if (panel && panel->showing())
            return stop_enclosing(scene);
        if (!panel)
        {
            // The layout was checked when the program started.
            auto place = ui::screens::build::read_build_panel(scene->layout, ui::screens::build::kEnclosurePanelPart);
            if (!place)
                return;
            panel = scene->desktop->root().add<ui::screens::build::EnclosurePanel>(std::string(kPanelName), ui::game_skins::enclosure_panel_style(&assets->palette, scene->tool_row_edge, std::move(*place)), &*assets->strings);
        }
        const Offered offer = offered(&scene->build);
        // Each choice's help is its name, and its price where it has one, as the game's tooltips have them.
        const auto choices = [&](const std::vector<const rct3::park::BuildItem*>& items) {
            std::vector<ui::screens::build::EnclosureChoice> out;
            for (const rct3::park::BuildItem* i : items)
                out.push_back({ i->icon, std::u16string(assets->strings->get(i->name_text)) + (i->price > units::Money { } ? u" : " + ui::money_text(currency, i->price) : std::u16string { }) });
            return out;
        };
        panel->show(choices(offer.fences), choices(offer.houses), choices(offer.toys));
    }

    void update_enclosing(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets, ui::Point at, ui::Point size, ToolInput input)
    {
        follow_panel(scene);
        park::EnclosureTool& t = scene->enclosing;
        // An animal or a toy goes on the one tile clicked.
        const bool toy = t.item && t.item->kind == rct3::park::BuildKind::AnimalToy;
        const bool animal = t.item && (t.item->kind == rct3::park::BuildKind::Animal || toy);
        const auto allowed = [&](save::model::Tile at) { return toy ? scene->grid.contains(at.col, at.row) && scene->enclosures.at(at.col, at.row).has_value() : crate_allowed(&scene->grid, at); };
        const auto tile = t.item && !input.over_interface ? ground_tile(scene, at, size) : std::nullopt;
        if (t.item && input.down && (t.corner || tile))
        {
            if (!t.corner)
            {
                t.corner = tile;
                if (!animal)
                {
                    const simulation::actions::World world = park::action_world(scene);
                    t.kept = simulation::actions::enclosure_kept_tiles(&world, t.item->symbol);
                }
            }
            if (tile)
                t.other = tile;
        }
        else if (t.corner && t.other && animal)
        {
            // Let go: the animal comes down in its crate when paid for, and the tool stays out for the next. It is
            // named at random among the first names its kind may have.
            if (toy && allowed(*t.other))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::PlaceToy { .symbol = t.item->symbol, .overlay = t.item->overlay, .at = *t.other });
            else if (allowed(*t.other))
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::BuyAnimal { .symbol = t.item->symbol, .overlay = t.item->overlay, .age = t.item->age, .at = *t.other, .rescued = scene->build.animals.rescued, .names = ui::animal_name_choices(&*assets->strings, t.item->symbol, t.item->age), .plain_name = strings::to_utf8(ui::species_word(&*assets->strings, t.item->symbol)) });
            t.corner.reset();
            t.other.reset();
        }
        else if (t.corner && t.other)
        {
            // Let go: the tiles go in or out, the fence put up paid for and the fence taken down paid back.
            if (marked_now(scene).enclosures.tiles != scene->enclosures.tiles)
                simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::Enclose { .fence = t.item->symbol, .from = *t.corner, .to = *t.other });
            t.corner.reset();
            t.other.reset();
            t.marked.reset();
            t.kept.clear();
        }
        // The marks: the tiles letting go would take in or out, red when the park cannot pay; else the tile
        // under the pointer.
        std::optional<std::array<i32, 4>> marks;
        if (animal && (t.other || tile))
        {
            const save::model::Tile spot = t.other ? *t.other : *tile;
            marks = marked(spot, spot);
        }
        else if (t.corner && t.other)
            marks = marked(*t.corner, *t.other);
        else if (tile)
            marks = marked(*tile, *tile);
        const bool dragging = !animal && t.corner && t.other;
        const bool moved = dragging && (!t.marked || t.marked->area != *marks);
        if (marks != t.drawn || moved)
        {
            rct3::park::TerrainMesh mesh;
            if (animal && marks)
                rct3::park::tile_marks(&mesh, &scene->grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, allowed({ (*marks)[0], (*marks)[1] }) && affordable(scene, scene->enclosing.item->price) ? kMarkColour : kRefusedColour);
            else if (dragging)
            {
                const park::EnclosureTool::Marked& m = marked_now(scene);
                const glm::vec4 colour = affordable(scene, m.cost) ? kMarkColour : kRefusedColour;
                for (i32 row = m.area[1]; row <= m.area[3]; ++row)
                    for (i32 col = m.area[0]; col <= m.area[2]; ++col)
                        if (m.enclosures.at(col, row).has_value() != scene->enclosures.at(col, row).has_value())
                            rct3::park::tile_marks(&mesh, &scene->grid, col, row, col, row, rct3::park::TilePart::Whole, colour);
            }
            else if (marks)
                rct3::park::tile_marks(&mesh, &scene->grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, kMarkColour);
            park::set_view_lines(device, &scene->enclosure_marks, &mesh);
            t.drawn = marks;
        }
    }

    void show_changed_zoo(render::Device* device, park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        using By = simulation::actions::ZooChanged::By;
        constexpr std::string_view kSoldText = "SellAnimalSoldMessage";
        constexpr std::string_view kReleased = "ReleaseAnimalReleasedMessage";
        std::vector<simulation::actions::ZooChanged>& changed = scene->actions.changed.zoo;
        bool animals = false;
        for (const simulation::actions::ZooChanged& done : changed)
        {
            // An animal gone closes its window.
            if ((done.by == By::Sold || done.by == By::Released) && scene->shown_animal == done.who)
            {
                if (auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kInfoName))
                    info->hide();
                scene->shown_animal.reset();
            }
            if (done.by == By::Toy)
                park::float_money(scene, done.at, -done.cost);
            else if (done.by == By::ToyGone && scene->shown_animal == done.who)
            {
                if (auto info = scene->desktop->root().find_as<ui::screens::info::InfoPanel>(park::kInfoName))
                    info->hide();
                scene->shown_animal.reset();
            }
            else if (done.by == By::Bought)
            {
                park::float_money(scene, done.at, -done.cost);
                animals = true;
            }
            else if (done.by == By::Enclosed)
            {
                park::float_money(scene, done.at, -done.cost);
                enclosures_changed(scene, assets);
            }
            else if (done.by == By::Housed && done.hut != 0)
                objects_changed(scene);
            else if (done.by == By::Sold)
                scene->challenge_notes.emplace_back(assets->strings->get(kSoldText));
            else if (done.by == By::Released)
                scene->prizes.emplace_back(kReleased);
            else if (done.by == By::Darted)
                ++scene->darts_hit;
            else if (done.by == By::Renamed && scene->shown_animal == done.who)
                scene->info_after_actions = true;
            else if (done.by == By::PickedUp && !scene->holding)
                scene->holding = park::HeldPerson { .who = done.who, .from = done.at };
            else if (done.by == By::SetDown && scene->holding && scene->holding->who == done.who)
                scene->holding.reset();
        }
        changed.clear();
        if (!animals)
            return;
        // A crate comes down from a helicopter, and darts may be fired at what gets out.
        for (const save::model::PlacedObject& o : { animal_crate(), animal_helicopter(), animal_dart(false), animal_dart(true) })
            (void)load_object_model(scene, &scene->placing.models, assets, &o);
        animals_changed(device, scene);
    }

    std::vector<u8> fence_crossings(const park::ParkScene* scene)
    {
        std::vector<u8> crossed;
        for (usize i = 0; i < scene->rides.rides.size() && i < scene->courses.size() && i < scene->track_rules.size(); ++i)
            if (scene->track_rules[i].crosses_enclosures && !scene->rides.rides[i].base.demolished && scene->courses[i])
                rct3::park::mark_crossings(&crossed, &scene->enclosures, &scene->grid, scene->courses[i]->points);
        return crossed;
    }

    void enclosures_changed(park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        wait_for_build(scene);
        for (save::model::PlacedObject& o : scene->objects)
            if (std::ranges::contains(scene->enclosure_panels, o.id))
                o.hidden = true;
        scene->enclosure_panels.clear();
        rct3::park::BoundaryFence fence = rct3::park::enclosure_fences(&scene->enclosures, &scene->grid, fence_crossings(scene), save::model::last_look_id(scene->objects));
        for (save::model::PlacedObject& panel : fence.pieces)
        {
            if (!load_object_model(scene, &scene->placing.models, assets, &panel))
                continue;
            panel.colours = scene->models.at(rct3::park::object::model_key(&panel)).default_colours;
            scene->enclosure_panels.push_back(panel.id);
            scene->objects.push_back(std::move(panel));
        }
        scene->leans.merge(fence.leans);
        scene->stepped_panels = std::move(fence.stepped);
        scene->gates_stale = true;
        (void)fence_wear_changed(scene);
        objects_changed(scene);
        // Enclosures joined or cut in two may have moved to other places in the map: the houses and dung take
        // the place of the ground under them now. The animals do so as they next move.
        const save::model::TerrainGrid& g = scene->grid;
        const auto under = [&](f32 x, f32 z) { return scene->enclosures.at(static_cast<i32>(std::floor((x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((z - g.origin_z) / g.tile_size_z))); };
        auto& r = scene->sim.registry;
        for (const auto [e, house] : r.view<simulation::AnimalHouse>().each())
            house.enclosure = under((house.low.x + house.high.x) / 2, (house.low.y + house.high.y) / 2);
        for (const auto [e, dung, pose] : r.view<simulation::Dung, const simulation::Pose>().each())
            dung.enclosure = under(pose.position.x, pose.position.z);
    }

    bool fence_wear_changed(park::ParkScene* scene)
    {
        rct3::park::object::Broken broken;
        rct3::park::object::Broken damaged;
        const std::set<u64> panels(scene->enclosure_panels.begin(), scene->enclosure_panels.end());
        for (const save::model::PlacedObject& o : scene->objects)
            if (!o.hidden && panels.contains(o.id))
                switch (rct3::park::piece_wear(&scene->enclosures, &o))
                {
                    case save::model::FenceWear::Damaged:
                        damaged.insert(o.id);
                        break;
                    case save::model::FenceWear::Broken:
                        broken.insert(o.id);
                        break;
                    case save::model::FenceWear::Sound:
                        break;
                }
        if (broken == scene->broken_panels && damaged == scene->damaged_panels)
            return false;
        scene->broken_panels = std::move(broken);
        scene->damaged_panels = std::move(damaged);
        return true;
    }

} // namespace rct3::scene
