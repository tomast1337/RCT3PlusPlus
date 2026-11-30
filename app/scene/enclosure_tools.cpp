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
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/game_speed.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/systems.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/animal_names.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <future>
#include <glm/gtc/matrix_transform.hpp>
#include <set>
#include <utility>

namespace rct3::scene
{

    namespace
    {
        constexpr glm::vec4 kMarkColour { 0.45f, 0.9f, 0.4f, 0.9f };
        constexpr glm::vec4 kRefusedColour { 1.0f, 0.35f, 0.3f, 0.9f };
        /// What the park says as an animal is put into an enclosure whose fence is too weak for it, and into one
        /// without the house its species needs; the subject's name is the animal's.
        constexpr std::string_view kFenceTooWeak = "Thought_PI_FenceUnsuitable1";
        constexpr std::string_view kNoAnimalHouse = "Thought_PI_AnimalNeedsHouse1";

        bool deleting(const park::EnclosureTool& t)
        {
            return t.item && t.item->symbol == rct3::park::kEnclosureDelete;
        }

        /// The area marked, as its least and greatest column and row.
        std::array<i32, 4> marked(save::model::Tile a, save::model::Tile b)
        {
            return { std::min(a.col, b.col), std::min(a.row, b.row), std::max(a.col, b.col), std::max(a.row, b.row) };
        }

        /// What a length of fence `fence` costs and pays back, as the enclosure list prices it; nothing until
        /// the list is read.
        rct3::park::FencePrice fence_price(const park::ParkScene& scene, std::string_view fence)
        {
            const auto& items = scene.build.items;
            if (items.valid() && items.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                for (const rct3::park::BuildItem& i : items.get())
                    if (i.kind == rct3::park::BuildKind::EnclosureFence && i.symbol == fence)
                        return { .build = i.price, .refund = i.refund };
            return { };
        }

        /// Whether an item of `category` keeps enclosures off the tiles under it: rides, shops, park entrances
        /// and the floors and roofs of buildings do; plants, scenery, fences and what stands on paths do not.
        bool keeps_out(u32 category) noexcept
        {
            using rct3::park::ItemCategory;
            return std::ranges::contains(std::array { ItemCategory::TrackPiece, ItemCategory::ParkEntrance, ItemCategory::Ride, ItemCategory::RideEntrance, ItemCategory::RideExit, ItemCategory::Stall, ItemCategory::Floor, ItemCategory::Roof }, category, [](ItemCategory c) { return std::to_underlying(c); });
        }

        /// The tiles a drag may not take into enclosures, or with `deleting`, out of them, row by row. Into:
        /// land the park does not own outright, paths, and what keeps enclosures out. Out of: what keeps
        /// enclosures out, animal houses and the animals.
        /// shortcut: lakes and the rest of an item over several tiles are not kept whole; keep them so once
        /// enclosures may hold water.
        std::vector<bool> kept_tiles(const park::ParkScene& scene, bool deleting)
        {
            const save::model::TerrainGrid& g = scene.grid;
            std::vector<bool> kept(static_cast<usize>(g.width) * static_cast<usize>(g.height));
            const auto keep = [&](i32 col, i32 row) {
                if (g.contains(col, row))
                    kept[static_cast<usize>(row * g.width + col)] = true;
            };
            const auto keep_at = [&](f32 x, f32 z) { keep(static_cast<i32>(std::floor((x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((z - g.origin_z) / g.tile_size_z))); };
            for (const save::model::PlacedObject& o : scene.objects)
            {
                const auto model = scene.models.find(rct3::park::object::model_key(o));
                if (o.hidden || o.fixture || model == scene.models.end() || !keeps_out(model->second.category))
                    continue;
                rct3::park::support::SupportFootprint shape;
                shape.x_squares = model->second.squares[0];
                shape.z_squares = model->second.squares[1];
                for (const auto& [col, row] : rct3::park::support::footprint_tiles(o, shape))
                    keep(col, row);
            }
            const auto& r = scene.sim.registry;
            if (deleting)
            {
                for (const auto [e, house] : r.view<const simulation::AnimalHouse>().each())
                    for (f32 z = house.low.y + g.tile_size_z / 2; z < house.high.y; z += g.tile_size_z)
                        for (f32 x = house.low.x + g.tile_size_x / 2; x < house.high.x; x += g.tile_size_x)
                            keep_at(x, z);
                for (const auto [e, animal, pose] : r.view<const simulation::Animal, const simulation::Pose>().each())
                    keep_at(pose.position.x, pose.position.z);
                return kept;
            }
            for (i32 row = 0; row < g.height; ++row)
                for (i32 col = 0; col < g.width; ++col)
                    if (!rct3::park::owned_outright(g.at(col, row)))
                        keep(col, row);
            for (const save::model::PathTile& p : scene.footpaths.paths)
                keep(p.col, p.row);
            return kept;
        }

        /// What letting go of the drag now would do, worked out again only once the area marked changes.
        const park::EnclosureTool::Marked& marked_now(park::ParkScene& scene)
        {
            park::EnclosureTool& t = scene.enclosing;
            const auto area = marked(*t.corner, *t.other);
            if (t.marked && t.marked->area == area)
                return *t.marked;
            save::model::EnclosureMap map = scene.enclosures;
            const auto free = [&](save::model::Tile at) { return scene.grid.contains(at.col, at.row) && !t.kept[static_cast<usize>(at.row * scene.grid.width + at.col)]; };
            if (deleting(t))
                rct3::park::unenclose(map, *t.corner, *t.other, free);
            else
                (void)rct3::park::enclose(map, scene.grid, *t.corner, *t.other, t.item->symbol, free);
            const auto price = [&](std::string_view fence) { return fence_price(scene, fence); };
            const units::Money cost = rct3::park::fence_cost(scene.enclosures, map, price);
            return t.marked.emplace(park::EnclosureTool::Marked { .area = area, .enclosures = std::move(map), .cost = cost });
        }

        /// Whether the park can pay `cost`.
        bool affordable(const park::ParkScene& scene, units::Money cost)
        {
            return !scene.park.cash || *scene.park.cash >= cost;
        }

        /// Whether an animal may come down on `tile`: on the park's own land. Outside every enclosure it gets out as
        /// its crate opens.
        bool crate_allowed(const park::ParkScene& scene, save::model::Tile tile)
        {
            return scene.grid.contains(tile.col, tile.row) && rct3::park::owned_outright(scene.grid.at(tile.col, tile.row));
        }

        /// The animal of `item` on `tile`, paid for: the helicopter lowers its crate, unless the game runs at its
        /// fastest. The park says when the enclosure's fence is too weak for it or it has no house of its kind.
        void put_animal(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets, const rct3::park::BuildItem& item, save::model::Tile tile)
        {
            using ovl::animal::AnimalAge;
            const glm::vec3 at = park::tile_point(scene.grid, tile);
            if (!simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, item.price, simulation::park::LedgerLine::AnimalPurchaseSale, simulation::park::Charge::IfAffordable, item.symbol))
                return;
            const std::optional<i32> enclosure = scene.enclosures.at(tile.col, tile.row);
            const bool rescued = scene.build.animals.rescued;
            const simulation::Animal animal {
                .species = item.symbol,
                .overlay = item.overlay,
                .name = ui::new_animal_name(*assets.strings, item.symbol, item.age, scene.sim.gameplay),
                .adult = item.age == AnimalAge::AdultMale || item.age == AnimalAge::AdultFemale,
                .male = item.age == AnimalAge::AdultMale || item.age == AnimalAge::YoungMale,
                .enclosure = enclosure,
                .health = rescued ? simulation::kAnimalRates.rescued : units::Share { 1 },
                .rescued = rescued,
                .flying = scene.park.speed.speed == simulation::Speed::Fastest ? units::Seconds { } : simulation::kAnimalRates.delivery,
            };
            const entt::entity added = simulation::add_animal(scene.sim, animal, at);
            scene.sim.registry.emplace<simulation::AnimalCare>(added, simulation::care_for(item.care, item.needs, scene.sim.gameplay));
            if (!item.prey.empty())
                scene.sim.registry.emplace<simulation::Hunter>(added, simulation::Hunter { .prey = item.prey });
            scene.sim.registry.emplace<simulation::Danger>(added, simulation::Danger { .by_age = item.danger });
            park::float_money(scene, at, -item.price);
            if (enclosure)
            {
                const auto& fences = scene.enclosures.fences;
                const std::string_view fence = static_cast<usize>(*enclosure) < fences.size() ? std::string_view(fences[static_cast<usize>(*enclosure)]) : std::string_view { };
                const auto& items = scene.build.items;
                const bool weak = items.valid() && items.wait_for(std::chrono::seconds(0)) == std::future_status::ready && std::ranges::any_of(items.get(), [&](const rct3::park::BuildItem& f) { return f.kind == rct3::park::BuildKind::EnclosureFence && f.symbol == fence && f.strength < item.strength; });
                if (weak)
                    simulation::park::post(scene.park.messages, { .text_key = std::string(kFenceTooWeak), .subject_name = animal.name });
                const auto houses = scene.sim.registry.view<const simulation::AnimalHouse>();
                const bool housed = item.needs.empty() || std::ranges::any_of(houses, [&](entt::entity h) {
                                        const simulation::AnimalHouse& house = houses.get<const simulation::AnimalHouse>(h);
                                        const auto placed = std::ranges::find(scene.objects, house.object, &save::model::PlacedObject::id);
                                        return house.enclosure == enclosure && placed != scene.objects.end() && strings::equals_ignoring_case(placed->symbol, item.needs);
                                    });
                if (!housed)
                    simulation::park::post(scene.park.messages, { .text_key = std::string(kNoAnimalHouse), .subject_name = animal.name });
            }
            (void)load_object_model(scene, scene.placing.models, assets, animal_crate());
            (void)load_object_model(scene, scene.placing.models, assets, animal_helicopter());
            (void)load_object_model(scene, scene.placing.models, assets, animal_dart());
            animals_changed(device, scene);
        }
    } // namespace

    bool start_enclosing(park::ParkScene& scene, const rct3::park::BuildItem& item)
    {
        if (item.kind != rct3::park::BuildKind::EnclosureFence && item.kind != rct3::park::BuildKind::Animal)
            return false;
        scene.enclosing.item = item;
        scene.enclosing.corner.reset();
        scene.enclosing.other.reset();
        return true;
    }

    void stop_enclosing(park::ParkScene& scene)
    {
        scene.enclosing = park::EnclosureTool { .drawn = scene.enclosing.drawn }; // The marks go on the next frame
    }

    void update_enclosing(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets, ui::Point at, ui::Point size, ToolInput input)
    {
        park::EnclosureTool& t = scene.enclosing;
        const bool animal = t.item && t.item->kind == rct3::park::BuildKind::Animal;
        const auto tile = t.item && !input.over_interface ? ground_tile(scene, at, size) : std::nullopt;
        if (t.item && input.down && (t.corner || tile))
        {
            if (!t.corner)
            {
                t.corner = tile;
                if (!animal)
                    t.kept = kept_tiles(scene, deleting(t));
            }
            if (tile)
                t.other = tile;
        }
        else if (t.corner && t.other && animal)
        {
            // Let go: the animal comes down in its crate when paid for, and the tool stays out for the next.
            if (crate_allowed(scene, *t.other))
                put_animal(device, scene, assets, *t.item, *t.other);
            t.corner.reset();
            t.other.reset();
        }
        else if (t.corner && t.other)
        {
            // Let go: the tiles go in or out, the fence put up paid for and the fence taken down paid back.
            const park::EnclosureTool::Marked& m = marked_now(scene);
            if (m.enclosures.tiles != scene.enclosures.tiles && simulation::park::book(scene.park, scene.park_model.finance, scene.ledger_month, m.cost, simulation::park::LedgerLine::RideConstruction, simulation::park::Charge::IfAffordable))
            {
                scene.enclosures = m.enclosures;
                park::float_money(scene, park::tile_point(scene.grid, *t.other), -m.cost);
                enclosures_changed(scene, assets);
            }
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
                rct3::park::tile_marks(mesh, scene.grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, crate_allowed(scene, { (*marks)[0], (*marks)[1] }) && affordable(scene, scene.enclosing.item->price) ? kMarkColour : kRefusedColour);
            else if (dragging)
            {
                const park::EnclosureTool::Marked& m = marked_now(scene);
                const glm::vec4 colour = affordable(scene, m.cost) ? kMarkColour : kRefusedColour;
                for (i32 row = m.area[1]; row <= m.area[3]; ++row)
                    for (i32 col = m.area[0]; col <= m.area[2]; ++col)
                        if (m.enclosures.at(col, row).has_value() != scene.enclosures.at(col, row).has_value())
                            rct3::park::tile_marks(mesh, scene.grid, col, row, col, row, rct3::park::TilePart::Whole, colour);
            }
            else if (marks)
                rct3::park::tile_marks(mesh, scene.grid, (*marks)[0], (*marks)[1], (*marks)[2], (*marks)[3], rct3::park::TilePart::Whole, kMarkColour);
            park::set_view_lines(device, scene.enclosure_marks, mesh);
            t.drawn = marks;
        }
    }

    void house_placed(park::ParkScene& scene, const ui::InterfaceAssets& assets, const save::model::PlacedObject& house, const rct3::park::BuildItem& item, const rct3::park::ride::RideSite& site)
    {
        const std::optional<i32> enclosure = rct3::park::enclosure_under(scene.enclosures, { site.col, site.row }, site.span);
        // The hut goes on a tile beside the house in the same enclosure that nothing stands on, the side it
        // faces first.
        // shortcut: a tile is taken when an object's corner is on it; check the hut's footprint against solid
        // items if huts end up inside large ones.
        const auto free = [&](save::model::Tile t) { return scene.enclosures.at(t.col, t.row) == enclosure && std::ranges::none_of(scene.objects, [&](const save::model::PlacedObject& o) { return !o.hidden && !o.fixture && o.col == t.col && o.row == t.row; }); };
        std::optional<save::model::Tile> spot;
        for (i32 side = 0; side < 4 && !spot; ++side)
        {
            // The house's turn counted as sides from the next row, as a pool piece's is.
            const rct3::park::Side way = site.turn.facing().turned(side);
            const i32 across = way.on_columns() ? site.span[1] : site.span[0];
            for (i32 i = across / 2, n = 0; n < across && !spot; ++n, i = (i + 1) % across)
            {
                const save::model::Tile t = way == rct3::park::Side::kNextRow ? save::model::Tile { site.col + i, site.row + site.span[1] } : way == rct3::park::Side::kNextCol ? save::model::Tile { site.col + site.span[0], site.row + i } : way == rct3::park::Side::kRowBefore ? save::model::Tile { site.col + i, site.row - 1 } : save::model::Tile { site.col - 1, site.row + i };
                if (free(t))
                    spot = t;
            }
        }
        const save::model::Tile middle { site.col + site.span[0] / 2, site.row + site.span[1] / 2 };
        const save::model::TerrainGrid& g = scene.grid;
        const glm::vec2 low { g.world_x(site.col), g.world_z(site.row) };
        const glm::vec2 high = low + glm::vec2 { static_cast<f32>(site.span[0]) * g.tile_size_x, static_cast<f32>(site.span[1]) * g.tile_size_z };
        simulation::AnimalHouse home { .object = house.id, .enclosure = enclosure, .troughs = park::tile_point(g, middle), .low = low, .high = high };
        if (spot && !item.scenery.empty())
        {
            save::model::PlacedObject hut;
            hut.symbol = item.scenery;
            hut.overlay = item.overlay;
            hut.col = spot->col;
            hut.row = spot->row;
            hut.base_height = rct3::park::ride::ride_site({ spot->col, spot->row }, { 1, 1 }, site.turn, scene.grid).height;
            hut.rotation = site.turn.value;
            hut.id = last_id(scene) + 1;
            hut.owner_ref = hut.id;
            if (load_object_model(scene, scene.placing.models, assets, hut))
            {
                hut.colours = scene.models.at(rct3::park::object::model_key(hut)).default_colours;
                home.hut = hut.id;
                scene.placed.insert(hut.id);
                scene.objects.push_back(std::move(hut));
                objects_changed(scene);
            }
        }
        const entt::entity keeper = simulation::add_animal_house(scene.sim, home, park::tile_point(scene.grid, spot.value_or(middle)));
        const std::optional<glm::vec3> hut = home.hut != 0 ? std::optional(park::tile_point(scene.grid, *spot)) : std::nullopt;
        scene.sim.registry.emplace<simulation::HouseCare>(scene.sim.registry.get<const simulation::KeeperDuty>(keeper).house, simulation::HouseCare { .kind = house.symbol, .hut = hut });
    }

    std::vector<u8> fence_crossings(const park::ParkScene& scene)
    {
        std::vector<u8> crossed;
        for (usize i = 0; i < scene.rides.rides.size() && i < scene.courses.size() && i < scene.track_rules.size(); ++i)
            if (scene.track_rules[i].crosses_enclosures && !scene.rides.rides[i].base.demolished && scene.courses[i])
                rct3::park::mark_crossings(crossed, scene.enclosures, scene.grid, scene.courses[i]->points);
        return crossed;
    }

    void enclosures_changed(park::ParkScene& scene, const ui::InterfaceAssets& assets)
    {
        wait_for_build(scene);
        for (save::model::PlacedObject& o : scene.objects)
            if (std::ranges::contains(scene.enclosure_panels, o.id))
                o.hidden = true;
        scene.enclosure_panels.clear();
        rct3::park::BoundaryFence fence = rct3::park::enclosure_fences(scene.enclosures, scene.grid, fence_crossings(scene), save::model::last_look_id(scene.objects));
        for (save::model::PlacedObject& panel : fence.pieces)
        {
            if (!load_object_model(scene, scene.placing.models, assets, panel))
                continue;
            panel.colours = scene.models.at(rct3::park::object::model_key(panel)).default_colours;
            scene.enclosure_panels.push_back(panel.id);
            scene.objects.push_back(std::move(panel));
        }
        scene.leans.merge(fence.leans);
        scene.stepped_panels = std::move(fence.stepped);
        scene.gates_stale = true;
        (void)fence_wear_changed(scene);
        objects_changed(scene);
        // Enclosures joined or cut in two may have moved to other places in the map: the houses and dung take
        // the place of the ground under them now. The animals do so as they next move.
        const save::model::TerrainGrid& g = scene.grid;
        const auto under = [&](f32 x, f32 z) { return scene.enclosures.at(static_cast<i32>(std::floor((x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((z - g.origin_z) / g.tile_size_z))); };
        auto& r = scene.sim.registry;
        for (const auto [e, house] : r.view<simulation::AnimalHouse>().each())
            house.enclosure = under((house.low.x + house.high.x) / 2, (house.low.y + house.high.y) / 2);
        for (const auto [e, dung, pose] : r.view<simulation::Dung, const simulation::Pose>().each())
            dung.enclosure = under(pose.position.x, pose.position.z);
    }

    bool fence_wear_changed(park::ParkScene& scene)
    {
        rct3::park::object::Broken broken;
        rct3::park::object::Broken damaged;
        const std::set<u64> panels(scene.enclosure_panels.begin(), scene.enclosure_panels.end());
        for (const save::model::PlacedObject& o : scene.objects)
            if (!o.hidden && panels.contains(o.id))
                switch (rct3::park::piece_wear(scene.enclosures, o))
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
        if (broken == scene.broken_panels && damaged == scene.damaged_panels)
            return false;
        scene.broken_panels = std::move(broken);
        scene.damaged_panels = std::move(damaged);
        return true;
    }

} // namespace rct3::scene
