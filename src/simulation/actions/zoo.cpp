// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/zoo.hpp"

#include "park/boundary_fence.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/mesh.hpp"
#include "park/ride/placement.hpp"
#include "park/support/columns.hpp"
#include "random/generator.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/animal_release.hpp"
#include "simulation/animal_sale.hpp"
#include "simulation/components.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/game_speed.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/swimming.hpp"
#include "simulation/toys.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {
        /// What the park says as an animal is put into an enclosure whose fence is too weak for it, and into one
        /// without the house its species needs; the subject's name is the animal's.
        constexpr std::string_view kFenceTooWeak = "Thought_PI_FenceUnsuitable1";
        constexpr std::string_view kNoAnimalHouse = "Thought_PI_AnimalNeedsHouse1";
        constexpr std::string_view kReleaseRefused = "ReleaseAnimalFailMessageBoxMessage";

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || *world->park.cash >= cost;
        }

        /// The middle of `tile`, on the ground.
        glm::vec3 tile_point(const save::model::TerrainGrid* grid, save::model::Tile tile)
        {
            const f32 x = grid->world_x(tile.col) + grid->tile_size_x / 2;
            const f32 z = grid->world_z(tile.row) + grid->tile_size_z / 2;
            return { x, grid->height_at(x, z).value_or(0), z };
        }

        const rct3::park::BuildItem* animal_item(const World* world, const BuyAnimal* action)
        {
            if (world->build_items.empty())
                return nullptr;
            const auto item = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::Animal && i.symbol == action->symbol && i.overlay == action->overlay && i.age == action->age; });
            return item != world->build_items.end() ? &*item : nullptr;
        }

        /// Adds `animal`, of the kind `item` lists, at `at`, with the care, hunting and danger of its kind.
        entt::entity add_animal_of(World* world, const rct3::park::BuildItem* item, const Animal* animal, glm::vec3 at)
        {
            const entt::entity added = add_animal(&world->sim, animal, at);
            AnimalCare& care = world->sim.registry.emplace<AnimalCare>(added, care_for(item->care, item->needs, &world->sim.gameplay));
            care.rarity = item->rarity;
            if (!item->prey.empty())
                world->sim.registry.emplace<Hunter>(added, Hunter { .prey = item->prey });
            world->sim.registry.emplace<Danger>(added, Danger { .by_age = item->danger });
            return added;
        }

        /// Whether the fence of `enclosure` is weaker than an animal of `species` needs.
        bool fence_too_weak(const World* world, i32 enclosure, std::string_view species)
        {
            const auto& fences = world->enclosures.fences;
            const std::string_view fence = static_cast<usize>(enclosure) < fences.size() ? std::string_view(fences[static_cast<usize>(enclosure)]) : std::string_view { };
            const auto needs = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::Animal && i.symbol == species; });
            return needs != world->build_items.end() && std::ranges::any_of(world->build_items, [&](const rct3::park::BuildItem& f) { return f.kind == rct3::park::BuildKind::EnclosureFence && f.symbol == fence && f.strength < needs->strength; });
        }

        /// What one of `animal`'s kind (species, age and sex) costs to buy; none when the build lists lack it.
        std::optional<units::Money> buy_price(const World* world, const Animal* animal)
        {
            using ovl::animal::AnimalAge;
            if (world->build_items.empty())
                return std::nullopt;
            const AnimalAge age = animal->adult ? (animal->male ? AnimalAge::AdultMale : AnimalAge::AdultFemale) : (animal->male ? AnimalAge::YoungMale : AnimalAge::YoungFemale);
            for (const rct3::park::BuildItem& item : world->build_items)
                if (item.kind == rct3::park::BuildKind::Animal && item.age == age && strings::equals_ignoring_case(item.symbol, animal->species))
                    return item.price;
            return std::nullopt;
        }

        const Animal* animal_of(const World* world, entt::entity e)
        {
            const entt::registry& r = world->sim.registry;
            return r.valid(e) ? r.try_get<Animal>(e) : nullptr;
        }

        entt::entity house_of(const World* world, u64 house)
        {
            for (const auto [e, h] : world->sim.registry.view<const AnimalHouse>().each())
                if (h.object == house)
                    return e;
            return entt::null;
        }

        /// The enclosures an Enclose leaves, and what they cost over those there are.
        struct Enclosed
        {
            save::model::EnclosureMap map;
            units::Money cost;
        };

        Enclosed enclosed(const World* world, const Enclose* action)
        {
            const std::vector<bool> kept = enclosure_kept_tiles(world, action->fence);
            const save::model::TerrainGrid& g = world->grid;
            Enclosed out { .map = world->enclosures, .cost = { } };
            const auto free = [&](save::model::Tile at) { return g.contains(at.col, at.row) && !kept[static_cast<usize>(at.row * g.width + at.col)]; };
            if (action->fence == rct3::park::kEnclosureDelete)
                rct3::park::unenclose(&out.map, action->from, action->to, free);
            else
                (void)rct3::park::enclose(&out.map, &g, action->from, action->to, &action->fence, free);
            // What a length of each fence costs and pays back, as the enclosure list prices it.
            const auto price = [&](std::string_view fence) -> rct3::park::FencePrice {
                if (!world->build_items.empty())
                    for (const rct3::park::BuildItem& i : world->build_items)
                        if (i.kind == rct3::park::BuildKind::EnclosureFence && i.symbol == fence)
                            return { .build = i.price, .refund = i.refund };
                return { };
            };
            out.cost = rct3::park::fence_cost(&world->enclosures, &out.map, price);
            return out;
        }

        const rct3::park::BuildItem* toy_item(const World* world, const PlaceToy* action)
        {
            const auto item = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::AnimalToy && i.symbol == action->symbol && i.overlay == action->overlay; });
            return item != world->build_items.end() ? &*item : nullptr;
        }

        /// Whether `e` is someone the player may pick up now: a person walking in the park, or an animal out of its
        /// crate's helicopter.
        bool may_pick_up(const World* world, entt::entity e)
        {
            const entt::registry& r = world->sim.registry;
            if (!world->simulating || !r.valid(e) || !r.all_of<Pose>(e) || r.all_of<Held>(e))
                return false;
            if (const auto* a = r.try_get<Animal>(e))
                return a->flying.value <= 0;
            const auto* errand = r.try_get<Errand>(e);
            const auto* swimmer = r.try_get<Swimmer>(e);
            return !r.any_of<Left, Dropped, RideWalk>(e) && r.all_of<Stride, Dice>(e) && errand != nullptr && errand->kind != ErrandKind::Riding && (errand->kind != ErrandKind::Swimming || (swimmer != nullptr && swimmer->changing.value <= 0));
        }
    } // namespace

    std::vector<bool> enclosure_kept_tiles(const World* world, std::string_view fence)
    {
        const bool deleting = fence == rct3::park::kEnclosureDelete;
        const save::model::TerrainGrid& g = world->grid;
        std::vector<bool> kept(static_cast<usize>(g.width) * static_cast<usize>(g.height));
        const auto keep = [&](i32 col, i32 row) {
            if (g.contains(col, row))
                kept[static_cast<usize>(row * g.width + col)] = true;
        };
        const auto keep_at = [&](f32 x, f32 z) { keep(static_cast<i32>(std::floor((x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((z - g.origin_z) / g.tile_size_z))); };
        // Rides, shops, park entrances and the floors and roofs of buildings keep enclosures off the tiles under
        // them; plants, scenery, fences and what stands on paths do not.
        using rct3::park::ItemCategory;
        constexpr std::array kKeepOut { ItemCategory::TrackPiece, ItemCategory::ParkEntrance, ItemCategory::Ride, ItemCategory::RideEntrance, ItemCategory::RideExit, ItemCategory::Stall, ItemCategory::Floor, ItemCategory::Roof };
        for (const save::model::PlacedObject& o : world->objects)
        {
            const auto model = world->models.find(rct3::park::object::model_key(&o));
            if (o.hidden || o.fixture || model == world->models.end() || !std::ranges::contains(kKeepOut, model->second.category, [](ItemCategory c) { return std::to_underlying(c); }))
                continue;
            rct3::park::support::SupportFootprint shape;
            shape.x_squares = model->second.squares[0];
            shape.z_squares = model->second.squares[1];
            for (const auto& [col, row] : rct3::park::support::footprint_tiles(&o, &shape))
                keep(col, row);
        }
        const entt::registry& r = world->sim.registry;
        if (deleting)
        {
            for (const auto [e, house] : r.view<const AnimalHouse>().each())
                for (f32 z = house.low.y + g.tile_size_z / 2; z < house.high.y; z += g.tile_size_z)
                    for (f32 x = house.low.x + g.tile_size_x / 2; x < house.high.x; x += g.tile_size_x)
                        keep_at(x, z);
            for (const auto [e, animal, pose] : r.view<const Animal, const Pose>().each())
                keep_at(pose.position.x, pose.position.z);
            return kept;
        }
        for (i32 row = 0; row < g.height; ++row)
            for (i32 col = 0; col < g.width; ++col)
                if (!rct3::park::owned_outright(&g.at(col, row)))
                    keep(col, row);
        for (const save::model::PathTile& p : world->paths)
            keep(p.col, p.row);
        return kept;
    }

    void house_animals(World* world, u64 house)
    {
        const auto placed = std::ranges::find(world->objects, house, &save::model::PlacedObject::id);
        if (placed == world->objects.end() || world->build_items.empty())
            return;
        const save::model::PlacedObject o = *placed;
        const auto item = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::Shelter && i.symbol == o.symbol && i.overlay == o.overlay; });
        const auto model = world->models.find(rct3::park::object::model_ref(&o));
        if (item == world->build_items.end() || model == world->models.end())
            return;
        const save::model::TerrainGrid& g = world->grid;
        const rct3::park::ModelTurn turn = rct3::park::ModelTurn::from(o.rotation);
        const std::array<i32, 2> span = turn.value % 2 == 0 ? std::array { model->second.squares[0], model->second.squares[1] } : std::array { model->second.squares[1], model->second.squares[0] };
        const std::optional<i32> enclosure = rct3::park::enclosure_under(&world->enclosures, { o.col, o.row }, span);
        // The hut goes on a tile beside the house in the same enclosure that nothing stands on, the side it
        // faces first.
        // shortcut: a tile is taken when an object's corner is on it; check the hut's footprint against solid
        // items if huts end up inside large ones.
        const auto free = [&](save::model::Tile t) { return world->enclosures.at(t.col, t.row) == enclosure && std::ranges::none_of(world->objects, [&](const save::model::PlacedObject& other) { return !other.hidden && !other.fixture && other.col == t.col && other.row == t.row; }); };
        std::optional<save::model::Tile> spot;
        for (i32 side = 0; side < 4 && !spot; ++side)
        {
            // The house's turn counted as sides from the next row, as a pool piece's is.
            const rct3::park::Side way = turn.facing().turned(side);
            const i32 across = way.on_columns() ? span[1] : span[0];
            for (i32 i = across / 2, n = 0; n < across && !spot; ++n, i = (i + 1) % across)
            {
                const save::model::Tile t = way == rct3::park::Side::kNextRow ? save::model::Tile { o.col + i, o.row + span[1] } : way == rct3::park::Side::kNextCol ? save::model::Tile { o.col + span[0], o.row + i } : way == rct3::park::Side::kRowBefore ? save::model::Tile { o.col + i, o.row - 1 } : save::model::Tile { o.col - 1, o.row + i };
                if (free(t))
                    spot = t;
            }
        }
        const save::model::Tile middle { o.col + span[0] / 2, o.row + span[1] / 2 };
        const glm::vec2 low { g.world_x(o.col), g.world_z(o.row) };
        const glm::vec2 high = low + glm::vec2 { static_cast<f32>(span[0]) * g.tile_size_x, static_cast<f32>(span[1]) * g.tile_size_z };
        const std::optional<glm::vec3> door = model->second.door_place ? std::optional(glm::vec3(rct3::park::object::placed_transform(&o, &model->second, &g) * glm::vec4(*model->second.door_place, 1))) : std::nullopt;
        AnimalHouse home { .object = o.id, .enclosure = enclosure, .troughs = tile_point(&g, middle), .low = low, .high = high, .door = door };
        // The hut's model is read before the house is placed (scene/ride_placing.cpp); a house without one has no hut.
        save::model::PlacedObject hut { .symbol = item->scenery, .overlay = item->overlay };
        if (const auto hut_model = world->models.find(rct3::park::object::model_key(&hut)); spot && !item->scenery.empty() && hut_model != world->models.end())
        {
            hut.col = spot->col;
            hut.row = spot->row;
            hut.base_height = rct3::park::ride::ride_site(*spot, { 1, 1 }, turn, &g).height;
            hut.rotation = turn.value;
            hut.id = last_object_id(world->objects, &world->rides) + 1;
            hut.owner_ref = hut.id;
            hut.colours = hut_model->second.default_colours;
            home.hut = hut.id;
            world->placed.insert(hut.id);
            world->objects.push_back(std::move(hut));
        }
        const entt::entity keeper = add_animal_house(&world->sim, &home, tile_point(&g, spot.value_or(middle)));
        const std::optional<glm::vec3> hut_at = home.hut != 0 ? std::optional(tile_point(&g, *spot)) : std::nullopt;
        world->sim.registry.emplace<HouseCare>(world->sim.registry.get<const KeeperDuty>(keeper).house, HouseCare { .kind = o.symbol, .hut = hut_at });
        world->changed.zoo.push_back({ .by = ZooChanged::By::Housed, .hut = home.hut });
    }

    Outcome check(const World* world, const BuyAnimal* action)
    {
        const rct3::park::BuildItem* item = animal_item(world, action);
        if (item == nullptr)
            return std::unexpected(Refusal::Missing);
        // On the park's own land; outside every enclosure it gets out as its crate opens.
        if (!world->grid.contains(action->at.col, action->at.row) || !rct3::park::owned_outright(&world->grid.at(action->at.col, action->at.row)))
            return std::unexpected(Refusal::Forbidden);
        if (!affordable(world, item->price))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = item->price };
    }

    void apply(World* world, const BuyAnimal* action)
    {
        using ovl::animal::AnimalAge;
        const rct3::park::BuildItem& item = *animal_item(world, action);
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, item.price, park::LedgerLine::AnimalPurchaseSale, park::Charge::IfAffordable, item.symbol))
            return;
        const glm::vec3 at = tile_point(&world->grid, action->at);
        const std::optional<i32> enclosure = world->enclosures.at(action->at.col, action->at.row);
        const Animal animal {
            .species = item.symbol,
            .overlay = item.overlay,
            .name = action->names.empty() ? action->plain_name : action->names[random::below(&world->sim.gameplay, action->names.size())],
            .adult = item.age == AnimalAge::AdultMale || item.age == AnimalAge::AdultFemale,
            .male = item.age == AnimalAge::AdultMale || item.age == AnimalAge::YoungMale,
            .enclosure = enclosure,
            .health = action->rescued ? kAnimalRates.rescued : units::Share { 1 },
            .rescued = action->rescued,
            .flying = world->park.speed.speed == Speed::Fastest ? units::Seconds { } : kAnimalRates.delivery,
        };
        const entt::entity added = add_animal_of(world, &item, &animal, at);
        if (enclosure)
        {
            if (fence_too_weak(world, *enclosure, item.symbol))
                park::post(&world->park.messages, { .text_key = std::string(kFenceTooWeak), .subject_name = animal.name });
            const auto houses = world->sim.registry.view<const AnimalHouse>();
            const bool housed = item.needs.empty() || std::ranges::any_of(houses, [&](entt::entity h) {
                                    const AnimalHouse& house = houses.get<const AnimalHouse>(h);
                                    const auto placed = std::ranges::find(world->objects, house.object, &save::model::PlacedObject::id);
                                    return house.enclosure == enclosure && placed != world->objects.end() && strings::equals_ignoring_case(placed->symbol, item.needs);
                                });
            if (!housed)
                park::post(&world->park.messages, { .text_key = std::string(kNoAnimalHouse), .subject_name = animal.name });
        }
        world->changed.zoo.push_back({ .by = ZooChanged::By::Bought, .who = added, .at = at, .cost = item.price });
    }

    Outcome check(const World* world, const Enclose* action)
    {
        if (action->fence != rct3::park::kEnclosureDelete && (world->build_items.empty() || std::ranges::none_of(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::EnclosureFence && i.symbol == action->fence; })))
            return std::unexpected(Refusal::Missing);
        const Enclosed e = enclosed(world, action);
        if (e.map.tiles == world->enclosures.tiles)
            return std::unexpected(Refusal::NothingToDo);
        if (!affordable(world, e.cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = e.cost };
    }

    void apply(World* world, const Enclose* action)
    {
        Enclosed e = enclosed(world, action);
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, e.cost, park::LedgerLine::RideConstruction, park::Charge::IfAffordable))
            return;
        world->enclosures = std::move(e.map);
        world->changed.zoo.push_back({ .by = ZooChanged::By::Enclosed, .at = tile_point(&world->grid, action->to), .cost = e.cost });
    }

    Outcome check(const World* world, SellAnimal action)
    {
        const Animal* a = animal_of(world, action.animal);
        if (a == nullptr || !buy_price(world, a))
            return std::unexpected(Refusal::Missing);
        if (a->job == AnimalJob::Crated)
            return std::unexpected(Refusal::Forbidden); // One still in its crate is not sold
        return Checked { };
    }

    void apply(World* world, SellAnimal action)
    {
        const units::Money price = *buy_price(world, animal_of(world, action.animal));
        if (sell_animal(&world->sim.registry, action.animal, price, &world->park, &world->model.finance, &world->ledger_month))
            world->changed.zoo.push_back({ .by = ZooChanged::By::Sold, .who = action.animal });
    }

    Outcome check(const World* world, ReleaseAnimal action)
    {
        const Animal* a = animal_of(world, action.animal);
        if (a == nullptr)
            return std::unexpected(Refusal::Missing);
        if (!may_release(a))
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kReleaseRefused), Refusal::Shown::Box));
        return Checked { };
    }

    void apply(World* world, ReleaseAnimal action)
    {
        // The rarity of its kind as the catalogue lists the grown animal of its sex: each kind lists its adult male
        // first, then its adult female.
        const Animal& a = *animal_of(world, action.animal);
        f32 rarity = 0;
        usize nth = a.male ? 0 : 1;
        for (const rct3::park::BuildItem& item : world->build_items)
            if (item.kind == rct3::park::BuildKind::Animal && strings::equals_ignoring_case(item.symbol, a.species))
            {
                rarity = item.rarity;
                if (nth-- == 0)
                    break;
            }
        if (release_animal(&world->sim, action.animal, rarity, &world->model.objectives, world->park.time))
            world->changed.zoo.push_back({ .by = ZooChanged::By::Released, .who = action.animal });
    }

    Outcome check(const World* world, TranquiliseAnimal action)
    {
        const Animal* a = animal_of(world, action.animal);
        if (a == nullptr)
            return std::unexpected(Refusal::Missing);
        // An escaped one, awake and out of its crate.
        if (!a->escaped || world->sim.registry.all_of<Held>(action.animal) || a->job == AnimalJob::Crated || a->job == AnimalJob::Tranquilised || a->job == AnimalJob::AwaitingPickup)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, TranquiliseAnimal action)
    {
        if (tranquilise(&world->sim, action.animal))
            world->changed.zoo.push_back({ .by = ZooChanged::By::Darted, .who = action.animal });
    }

    Outcome check(const World* world, OpenCrate action)
    {
        const Animal* a = animal_of(world, action.animal);
        if (a == nullptr)
            return std::unexpected(Refusal::Missing);
        if (a->job != AnimalJob::Crated || world->sim.registry.all_of<Held>(action.animal) || a->flying.value > 0)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, OpenCrate action)
    {
        (void)open_crate(&world->sim, action.animal);
    }

    Outcome check(const World* world, const RenameAnimal* action)
    {
        if (animal_of(world, action->animal) == nullptr)
            return std::unexpected(Refusal::Missing);
        if (action->name.find_first_not_of(' ') == std::string::npos)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, const RenameAnimal* action)
    {
        world->sim.registry.get<Animal>(action->animal).name = action->name;
        world->changed.zoo.push_back({ .by = ZooChanged::By::Renamed, .who = action->animal });
    }

    Outcome check(const World* world, CallKeeper action)
    {
        if (house_of(world, action.house) == entt::null)
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, CallKeeper action)
    {
        (void)call_keeper(&world->sim, house_of(world, action.house));
    }

    Outcome check(const World* world, FeedAnimals action)
    {
        if (house_of(world, action.house) == entt::null)
            return std::unexpected(Refusal::Missing);
        if (std::to_underlying(action.schedule) > std::to_underlying(FeedingSchedule::Often))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, FeedAnimals action)
    {
        world->sim.registry.get<AnimalHouse>(house_of(world, action.house)).schedule = action.schedule;
    }

    Outcome check(const World* world, const PickUp* action)
    {
        if (!world->sim.registry.valid(action->who))
            return std::unexpected(Refusal::Missing);
        if (world->sim.registry.all_of<Outside>(action->who))
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kOutsideParkKey), Refusal::Shown::Message));
        if (!may_pick_up(world, action->who))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const PickUp* action)
    {
        const glm::vec3 from = action->back.value_or(world->sim.registry.get<Pose>(action->who).position);
        if (world->sim.registry.all_of<Animal>(action->who) ? lift_animal(&world->sim, action->who) : pick_up(&world->sim, action->who))
            world->changed.zoo.push_back({ .by = ZooChanged::By::PickedUp, .who = action->who, .at = from });
    }

    Outcome check(const World* world, SetDown action)
    {
        const entt::registry& r = world->sim.registry;
        if (!r.valid(action.who) || !r.all_of<Held, Pose>(action.who))
            return std::unexpected(Refusal::Missing);
        const save::model::TerrainGrid& g = world->grid;
        const save::model::Tile t { static_cast<i32>(std::floor((action.at.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((action.at.z - g.origin_z) / g.tile_size_z)) };
        if (!g.contains(t.col, t.row) || !rct3::park::owned_outright(&g.at(t.col, t.row)))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, SetDown action)
    {
        entt::registry& r = world->sim.registry;
        // Carried, they hang over the spot without the park seeing it; they come down from there.
        Pose& pose = r.get<Pose>(action.who);
        pose.position = pose.was = action.at + glm::vec3 { 0, r.get<Held>(action.who).height.value, 0 };
        const save::model::TerrainGrid& g = world->grid;
        const save::model::Tile t { static_cast<i32>(std::floor((action.at.x - g.origin_x) / g.tile_size_x)), static_cast<i32>(std::floor((action.at.z - g.origin_z) / g.tile_size_z)) };
        // An animal's crate goes into the enclosure of the tile it is set down on, if any.
        const std::optional<i32> enclosure = world->enclosures.at(t.col, t.row);
        const bool down = r.all_of<Animal>(action.who) ? set_down_animal(&world->sim, action.who, action.at, enclosure, world->model.objectives) : let_go(&world->sim, action.who, action.at);
        if (!down)
            return;
        if (const Animal* animal = r.try_get<Animal>(action.who); animal != nullptr && enclosure && fence_too_weak(world, *enclosure, animal->species))
            park::post(&world->park.messages, { .text_key = std::string(kFenceTooWeak), .subject_name = animal->name });
        world->changed.zoo.push_back({ .by = ZooChanged::By::SetDown, .who = action.who, .at = action.at });
    }

    Outcome check(const World* world, const PlaceToy* action)
    {
        const rct3::park::BuildItem* item = toy_item(world, action);
        if (item == nullptr)
            return std::unexpected(Refusal::Missing);
        if (!world->grid.contains(action->at.col, action->at.row) || !world->enclosures.at(action->at.col, action->at.row))
            return std::unexpected(Refusal::Forbidden); // Only into an enclosure
        if (!affordable(world, item->price))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = item->price };
    }

    void apply(World* world, const PlaceToy* action)
    {
        const rct3::park::BuildItem& item = *toy_item(world, action);
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, item.price, park::LedgerLine::OtherAnimalSpending, park::Charge::IfAffordable))
            return;
        const glm::vec3 at = tile_point(&world->grid, action->at);
        const Toy toy { .symbol = item.symbol, .overlay = item.overlay, .fit = item.fit, .wear = { item.wear }, .enclosure = world->enclosures.at(action->at.col, action->at.row) };
        const entt::entity added = add_toy(&world->sim, &toy, at);
        world->changed.zoo.push_back({ .by = ZooChanged::By::Toy, .who = added, .at = at, .cost = item.price });
    }

    Outcome check(const World* world, RemoveToy action)
    {
        if (!world->sim.registry.valid(action.toy) || !world->sim.registry.all_of<Toy>(action.toy))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, RemoveToy action)
    {
        remove_toy(&world->sim, action.toy);
        world->changed.zoo.push_back({ .by = ZooChanged::By::ToyGone, .who = action.toy });
    }

    Outcome check(const World* world, SetAdoptionFee action)
    {
        const entt::registry& r = world->sim.registry;
        if (!r.valid(action.animal) || !r.all_of<Animal>(action.animal))
            return std::unexpected(Refusal::Missing);
        const auto& k = kAnimalLookRates;
        if (action.fee < k.fee_least || action.fee > k.fee_most || (action.fee.value - k.fee_least.value) % k.fee_step.value != 0)
            return std::unexpected(Refusal::Forbidden);
        const auto* adoption = r.try_get<Adoption>(action.animal);
        if ((adoption != nullptr ? adoption->fee : Adoption { }.fee) == action.fee)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, SetAdoptionFee action)
    {
        world->sim.registry.get_or_emplace<Adoption>(action.animal, Adoption { .due = kAnimalMonth }).fee = action.fee;
        world->changed.zoo.push_back({ .by = ZooChanged::By::Fee, .who = action.animal });
    }

    Outcome check(const World* world, SetFenceInspection action)
    {
        const auto& fences = world->enclosures.fences;
        if (action.enclosure < 0 || static_cast<usize>(action.enclosure) >= fences.size() || fences[static_cast<usize>(action.enclosure)].empty())
            return std::unexpected(Refusal::Missing);
        if (action.every >= kInspectionSeconds.size())
            return std::unexpected(Refusal::Forbidden);
        const auto* upkeep = world->sim.registry.ctx().find<FenceUpkeep>();
        const usize now = upkeep != nullptr && static_cast<usize>(action.enclosure) < upkeep->care.size() ? upkeep->care[static_cast<usize>(action.enclosure)].inspect_every : FenceCare { }.inspect_every;
        if (now == action.every)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, SetFenceInspection action)
    {
        fence_care(&world->sim, action.enclosure)->inspect_every = action.every;
    }

    Outcome check(const World* world, CallFenceMechanic action)
    {
        const auto& fences = world->enclosures.fences;
        if (action.enclosure < 0 || static_cast<usize>(action.enclosure) >= fences.size() || fences[static_cast<usize>(action.enclosure)].empty())
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, CallFenceMechanic action)
    {
        fence_care(&world->sim, action.enclosure)->called = true;
    }

    void let_loose(World* world, i32 challenge, std::function_ref<std::vector<std::string>(const rct3::park::BuildItem* kind)> names)
    {
        using ovl::animal::AnimalAge;
        // 1. The kinds that may come: grown animals of every species listed.
        std::vector<const rct3::park::BuildItem*> kinds;
        for (const rct3::park::BuildItem& i : world->build_items)
            if (i.kind == rct3::park::BuildKind::Animal && (i.age == AnimalAge::AdultMale || i.age == AnimalAge::AdultFemale))
                kinds.push_back(&i);
        // 2. Where they may turn up: the park's own open land, where an enclosure could go, outside every enclosure.
        const std::vector<bool> kept = enclosure_kept_tiles(world, { });
        std::vector<save::model::Tile> loose_on;
        for (i32 row = 0; row < world->grid.height; ++row)
            for (i32 col = 0; col < world->grid.width; ++col)
                if (!kept[static_cast<usize>(row * world->grid.width + col)] && !world->enclosures.at(col, row))
                    loose_on.push_back({ .col = col, .row = row });
        // 3. Each goal of the challenge on escaped animals not yet started lets its count of them out, once.
        for (save::model::Condition& g : world->model.objectives.conditions)
        {
            if (g.kind != save::model::ConditionKind::EscapedAnimals || g.challenge != challenge || !g.animals || g.animals->started)
                continue;
            g.animals->started = true;
            for (i64 n = 0; n < g.value.value_or(0) && !kinds.empty() && !loose_on.empty(); ++n)
            {
                const rct3::park::BuildItem& kind = *kinds[random::below(&world->sim.gameplay, kinds.size())];
                const save::model::Tile at = loose_on[random::below(&world->sim.gameplay, loose_on.size())];
                const std::vector<std::string> named = names(&kind);
                const Animal animal {
                    .species = kind.symbol,
                    .overlay = kind.overlay,
                    .name = named.empty() ? kind.symbol : named[random::below(&world->sim.gameplay, named.size())],
                    .adult = true,
                    .male = kind.age == AnimalAge::AdultMale,
                    .escaped = true,
                };
                // Out at once, with no crate to open.
                world->sim.registry.get<Animal>(add_animal_of(world, &kind, &animal, tile_point(&world->grid, at))).job = AnimalJob::Idle;
            }
        }
    }

} // namespace rct3::simulation::actions
