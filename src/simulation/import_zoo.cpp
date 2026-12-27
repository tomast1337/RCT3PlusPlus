// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/import_zoo.hpp"

#include "core/types.hpp"
#include "save/model/park.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    void import_saved_zoo(SimWorld* world, const SavedZoo* zoo)
    {
        const save::model::TerrainGrid& g = *zoo->grid;
        const auto enclosure_at = [&](glm::vec2 p) {
            const auto col = g.tile_size_x > 0 ? static_cast<i32>(std::floor((p.x - g.origin_x) / g.tile_size_x)) : -1;
            const auto row = g.tile_size_z > 0 ? static_cast<i32>(std::floor((p.y - g.origin_z) / g.tile_size_z)) : -1;
            return zoo->enclosures->at(col, row);
        };
        // The middle of a tile, on the ground.
        const auto tile_point = [&](i32 col, i32 row) {
            const f32 x = g.world_x(col) + g.tile_size_x / 2;
            const f32 z = g.world_z(row) + g.tile_size_z / 2;
            return glm::vec3 { x, g.height_at(x, z).value_or(0), z };
        };
        // The park's own animal houses, beside the keepers' huts the park placed with them.
        // shortcut: a house's ground is taken as its model's tiles round the tile it is placed on, with
        // its troughs there too; read the saved troughs' places if animals end up eating off the house.
        constexpr std::string_view kShelters = "Enclosures\\Shelters\\Shelters"; // As the park names it
        constexpr std::string_view kHut = "WardensShed";
        std::vector<AnimalHouse> houses;
        for (const save::model::PlacedObject& o : zoo->objects)
        {
            // The park keeps two records of each house, alike but for their ids.
            if (o.overlay != kShelters || o.symbol == kHut || std::ranges::any_of(houses, [&](const AnimalHouse& h) { return h.troughs == tile_point(o.col, o.row); }))
                continue;
            std::array<i32, 2> span = zoo->squares_of(&o).value_or(std::array<i32, 2> { 1, 1 });
            if (o.rotation % 2 != 0)
                std::swap(span[0], span[1]);
            const glm::vec3 middle = tile_point(o.col, o.row);
            const glm::vec2 half { static_cast<f32>(span[0]) * g.tile_size_x / 2, static_cast<f32>(span[1]) * g.tile_size_z / 2 };
            AnimalHouse house { .object = o.id, .enclosure = enclosure_at({ middle.x, middle.z }), .troughs = middle, .low = glm::vec2 { middle.x, middle.z } - half, .high = glm::vec2 { middle.x, middle.z } + half, .door = zoo->door_of ? zoo->door_of(&o) : std::nullopt };
            const auto hut = std::ranges::min_element(zoo->objects, { }, [&](const save::model::PlacedObject& h) { return h.symbol == kHut ? std::abs(h.col - o.col) + std::abs(h.row - o.row) : std::numeric_limits<i32>::max(); });
            if (hut != zoo->objects.end() && hut->symbol == kHut && std::abs(hut->col - o.col) + std::abs(hut->row - o.row) <= span[0] + span[1])
                house.hut = hut->id;
            // The park keeps the house's feeding apart, by either of its two records, with the time
            // since its keeper filled it in calendar units and what is left in its food trough.
            for (const save::model::AnimalHouseCare& care : zoo->people->animal_houses)
                if (const auto kept_house = std::ranges::find(zoo->objects, care.house.id, &save::model::PlacedObject::id); kept_house != zoo->objects.end() && kept_house->symbol == o.symbol && kept_house->col == o.col && kept_house->row == o.row)
                {
                    if (care.feeding <= std::to_underlying(FeedingSchedule::Often))
                        house.schedule = static_cast<FeedingSchedule>(care.feeding);
                    house.since_fed = units::Seconds { care.since_fed / save::model::GameClock::kUnitsPerMonth * kAnimalMonth.value };
                    if (care.food)
                        house.food = units::Share { *care.food };
                }
            houses.push_back(house);
        }
        // Each keeper keeps the enclosure the park gave them, and the tool in their hands.
        std::vector<KeeperPost> keepers;
        for (usize i = 0; i < zoo->people->staff.size() && i < zoo->staff.size(); ++i)
            if (const auto* work = std::get_if<save::model::KeeperWork>(&zoo->people->staff[i].work); work != nullptr && zoo->staff[i] != entt::null)
            {
                using enum save::model::KeeperTool;
                const auto holding = work->holding == Shovel ? std::optional(KeeperJob::Clearing) : work->holding == Container ? std::optional(KeeperJob::Filling) : std::nullopt;
                keepers.push_back({ .keeper = zoo->staff[i], .enclosure = work->enclosure_id, .holding = holding });
            }
        import_animal_houses(world, houses, keepers);
        // Each house's kind is its symbol, and its keepers fetch their tools from its hut.
        for (const auto [e, house] : world->registry.view<const AnimalHouse>().each())
        {
            const auto placed = std::ranges::find(zoo->objects, house.object, &save::model::PlacedObject::id);
            const auto hut = std::ranges::find(zoo->objects, house.hut, &save::model::PlacedObject::id);
            HouseCare care { .kind = placed != zoo->objects.end() ? placed->symbol : std::string { } };
            if (house.hut != 0 && hut != zoo->objects.end())
                care.hut = tile_point(hut->col, hut->row);
            world->registry.emplace<HouseCare>(e, std::move(care));
        }
        import_animals(world, zoo->people->zoo_animals, enclosure_at, [&](const save::model::ZooAnimal& z) { return zoo->name(&z); }, zoo->now, zoo->people->guests, zoo->guests);
        import_dung(world, zoo->people->litter, enclosure_at);
        // Each fence's upkeep as the park left it. A fence still broken is not reminded of sooner than the park would
        // have, by the reminder last given to any.
        std::optional<units::Seconds> since_reminder;
        for (const save::model::FenceUpkeepState& f : zoo->fence_upkeep)
            if (f.region >= 0 && static_cast<usize>(f.region) < zoo->enclosures->fences.size())
            {
                *fence_care(world, f.region) = {
                    .reliability = units::Share { f.reliability },
                    .inspect_every = f.inspection_interval >= 0 && static_cast<usize>(f.inspection_interval) < kInspectionSeconds.size() ? static_cast<usize>(f.inspection_interval) : kRoomInspection,
                    .since_inspection = units::Seconds { f.since_inspection },
                    .since_breakdown = f.since_breakdown.transform([](f32 s) { return units::Seconds { s }; }),
                    .kept = f.repair,
                };
                if (f.since_reminder && fence_gap(zoo->enclosures, f.region) && (!since_reminder || f.since_reminder->value < since_reminder->value))
                    since_reminder = f.since_reminder;
            }
        if (since_reminder)
            world->registry.ctx().get<FenceUpkeep>().since_told = *since_reminder;
    }

} // namespace rct3::simulation
