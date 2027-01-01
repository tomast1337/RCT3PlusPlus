// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/scenery.hpp"

#include "park/edge_walls.hpp"
#include "park/ground/holds.hpp"
#include "park/item_category.hpp"
#include "park/object/placement.hpp"
#include "park/path/clearance.hpp"
#include "park/path/furniture.hpp"
#include "park/scenery_fit.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/zoo.hpp"
#include "simulation/components.hpp"
#include "simulation/import_park.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/ride_events.hpp"

#include <algorithm>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {

        rct3::park::FitRules fit_rules(const World* world)
        {
            return world->sandbox ? rct3::park::FitRules::Sandbox : rct3::park::FitRules::Park;
        }

        /// Whether every one of `objects` is of an item whose model is read.
        bool known(const World* world, std::span<const save::model::PlacedObject> objects)
        {
            return !objects.empty() && std::ranges::all_of(objects, [&](const save::model::PlacedObject& o) { return world->models.contains(rct3::park::object::model_ref(&o)); });
        }

        const rct3::park::object::ObjectModel& model_of(const World* world, const save::model::PlacedObject* o)
        {
            return world->models.find(rct3::park::object::model_ref(o))->second; // Known
        }

        /// Whether `o` has room among `standing`, whose solid items fill `room`: on the land scenery may stand on,
        /// and a path item on a path with its side free, other items clear of solid items and paths.
        bool fits(const World* world, const save::model::PlacedObject* o, std::span<const save::model::PlacedObject> standing, const rct3::park::path::SolidTiles* room)
        {
            const auto positioning = static_cast<rct3::park::object::Positioning>(model_of(world, o).positioning);
            const std::span one(o, 1);
            if (!rct3::park::path::on_paths(positioning))
                return rct3::park::scenery_problem(one, &world->models, room, world->paths, &world->grid, fit_rules(world)) == rct3::park::ride::SiteProblem::None;
            // With no room taken and no paths, only the land can be in the way.
            const rct3::park::path::SolidTiles no_room;
            return rct3::park::scenery_problem(one, &world->models, &no_room, { }, &world->grid, fit_rules(world)) == rct3::park::ride::SiteProblem::None && std::ranges::any_of(world->paths, [&](const save::model::PathTile& p) { return p.col == o->col && p.row == o->row; }) && !rct3::park::path::furniture_taken(standing, &world->models, o, positioning);
        }

        /// What `o`'s item costs to build; nothing for one whose model is not read.
        units::Money price_of(const World* world, const save::model::PlacedObject* o)
        {
            const auto model = world->models.find(rct3::park::object::model_ref(o));
            return units::Money { model != world->models.end() ? model->second.price : 0 };
        }

        /// The object saved under `id` while it stands, not pulled down. (The world lends its objects, so they
        /// change through a world seen as const as well.)
        auto standing(const World* world, u64 id)
        {
            return std::ranges::find_if(world->objects, [&](const save::model::PlacedObject& o) { return o.id == id && !o.hidden; });
        }

        /// Adds `o` to the park as the scenery saved under `id`, with what guests use of it, as `kept_bin` and
        /// `kept_sign` say when it was moved here.
        void put_down(World* world, save::model::PlacedObject o, u64 id, std::optional<save::model::BinState> kept_bin = std::nullopt, std::optional<save::model::SignState> kept_sign = std::nullopt)
        {
            o.id = id;
            o.owner_ref = id;
            world->placed.insert(id);
            world->objects.push_back(std::move(o));
            const save::model::PlacedObject& placed = world->objects.back();
            const rct3::park::object::ObjectModel& model = world->models.find(rct3::park::object::model_ref(&placed))->second; // Checked
            if (const auto wall = rct3::park::edge_wall(&placed, &world->models, &world->grid))
            {
                set_wall(&world->sim, &*wall, true);
                world->changed.walled_tiles.push_back(wall->tile);
            }
            // What guests use on the paths is theirs at once. Bins and signs are kept with the park; benches are
            // found again by their kind when it loads.
            const u32 category = model.category;
            const auto kind = category == std::to_underlying(rct3::park::ItemCategory::LitterBin) ? std::optional(PathItemKind::Bin) : category == std::to_underlying(rct3::park::ItemCategory::Bench) ? std::optional(PathItemKind::Bench) : category == std::to_underlying(rct3::park::ItemCategory::Sign) ? std::optional(PathItemKind::Sign) : sight_of(category, model.feature);
            if (const entt::entity item = kind ? add_path_item(&world->sim, &placed, *kind) : entt::null; item != entt::null)
            {
                if (*kind == PathItemKind::Bench && !model.seat_places.empty())
                    world->sim.registry.get<PathItem>(item).seats = static_cast<u8>(std::min<usize>(model.seat_places.size(), 255));
                if (*kind == PathItemKind::Bin)
                {
                    world->bins.push_back(kept_bin.value_or(save::model::BinState { .capacity = kNewBinPieces * kSavedBinPiece }));
                    world->bins.back().object_ref = id;
                }
                else if (*kind == PathItemKind::Sign)
                {
                    world->signs.push_back(kept_sign.value_or(save::model::SignState { }));
                    world->signs.back().object_ref = id;
                    if (world->signs.back().kind == 1)
                        world->sim.paths.set_no_entry(world->sim.registry.get<PathItem>(item).node, no_entry_side(&placed), true);
                }
            }
            add_scenery(&world->sim, &placed, scenery_weight(category, model.feature));
            if (model.water_capacity)
                add_flower_bed(&world->sim, &placed, *model.water_capacity, std::nullopt);
        }

        /// Pulls `o` down: it stays among the objects, hidden, and guests stop using what stood on the path.
        void take_away(World* world, save::model::PlacedObject* o)
        {
            if (const auto model = world->models.find(rct3::park::object::model_ref(o)); model != world->models.end())
                add_scenery(&world->sim, o, -scenery_weight(model->second.category, model->second.feature));
            const auto wall = rct3::park::edge_wall(o, &world->models, &world->grid);
            o->hidden = true;
            auto& r = world->sim.registry;
            std::vector<entt::entity> gone;
            const auto sign = std::ranges::find(world->signs, o->id, &save::model::SignState::object_ref);
            for (const auto [e, item] : r.view<const PathItem>().each())
                if (item.object == o->id)
                {
                    gone.push_back(e);
                    if (sign != world->signs.end() && sign->kind == 1)
                        world->sim.paths.set_no_entry(item.node, no_entry_side(o), false);
                }
            for (const auto [e, bed] : r.view<const FlowerBed>().each())
                if (bed.object == o->id)
                    gone.push_back(e);
            for (const auto [e, event] : r.view<const RideEvent>().each())
                if (event.object == o->id)
                    gone.push_back(e);
            r.destroy(gone.begin(), gone.end());
            std::erase_if(world->bins, [&](const save::model::BinState& b) { return b.object_ref == o->id; });
            std::erase_if(world->signs, [&](const save::model::SignState& s) { return s.object_ref == o->id; });
            if (wall)
            {
                set_wall(&world->sim, &*wall, false);
                world->changed.walled_tiles.push_back(wall->tile);
            }
        }

        /// What pulling down those of `objects` standing costs, and whether the park's entrance is among them.
        struct Removal
        {
            units::Money cost { };
            usize standing = 0;
            bool entrance = false;
        };

        Removal removal(const World* world, std::span<const u64> objects)
        {
            Removal out;
            for (const u64 id : objects)
            {
                const auto o = standing(world, id);
                if (o == world->objects.end())
                    continue;
                ++out.standing;
                const auto model = world->models.find(rct3::park::object::model_ref(&*o));
                if (model != world->models.end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance))
                    out.entrance = true;
                out.cost += units::Money { model != world->models.end() ? model->second.removal_cost : 0 };
            }
            return out;
        }

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || cost <= units::Money { } || *world->park.cash >= cost;
        }

        /// The ground levelled under `o` as `flatten` asks, when it stands on the ground, its item levels it
        /// (park/item_category.hpp) and that ground may move.
        std::optional<rct3::park::ground::GroundCuts> levelling(const World* world, const save::model::PlacedObject* o, rct3::park::ride::Flatten flatten)
        {
            if (flatten == rct3::park::ride::Flatten::Off || !rct3::park::object::on_ground(o) || !o->base_height || !rct3::park::levels_ground(model_of(world, o).category))
                return std::nullopt;
            const std::array squares = model_of(world, o).squares;
            const rct3::park::ride::RideSite site { .col = o->col, .row = o->row, .turn = rct3::park::ModelTurn::from(o->rotation), .height = *o->base_height, .span = o->rotation % 2 == 0 ? squares : std::array { squares[1], squares[0] } };
            rct3::park::ground::GroundCuts cuts = rct3::park::ride::levelled_ground(&site, flatten, &world->grid);
            const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
            if (!rct3::park::ground::allow_cuts(&cuts, &world->grid, &holds, world->water.bodies) || cuts.footprint.empty())
                return std::nullopt;
            return cuts;
        }

    } // namespace

    Outcome check(const World* world, const PlaceScenery* action)
    {
        if (!known(world, action->objects) || action->picture.size() > save::model::kLongestPictureName)
            return std::unexpected(Refusal::Missing);
        const rct3::park::path::SolidTiles room = rct3::park::scenery_room(world->objects, &world->models, &world->grid, fit_rules(world));
        const auto first = std::ranges::find_if(action->objects, [&](const save::model::PlacedObject& o) { return fits(world, &o, world->objects, &room); });
        if (first == action->objects.end())
            return std::unexpected(Refusal::Forbidden);
        const auto levelled = levelling(world, &*first, action->flatten);
        const units::Money cost = price_of(world, &*first) + (levelled ? rct3::park::ground::cuts_cost(&*levelled, &world->grid) : units::Money { });
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const PlaceScenery* action)
    {
        const rct3::park::path::SolidTiles room = rct3::park::scenery_room(world->objects, &world->models, &world->grid, fit_rules(world));
        PutScenery put { .by = PutScenery::By::Item, .objects = { }, .cost = { } };
        u64 id = last_object_id(world->objects, &world->rides);
        for (const save::model::PlacedObject& o : action->objects)
        {
            if (!fits(world, &o, world->objects, &room))
                continue;
            // As a click each: the run stops where the money does, the park told it cannot pay.
            const units::Money price = price_of(world, &o);
            const auto levelled = levelling(world, &o, action->flatten);
            const units::Money levelling_cost = levelled ? rct3::park::ground::cuts_cost(&*levelled, &world->grid) : units::Money { };
            if (!park::book(&world->park, &world->model.finance, &world->ledger_month, price + levelling_cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
                break;
            if (levelled)
            {
                // The items already standing on that ground are seated on it again.
                rct3::park::ground::make_cuts(&world->grid, &*levelled);
                const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
                const std::array squares = model_of(world, &o).squares;
                const std::array span = o.rotation % 2 == 0 ? squares : std::array { squares[1], squares[0] };
                const save::model::Tile first_tile { o.col - 1, o.row - 1 };
                const save::model::Tile last_tile { o.col + span[0], o.row + span[1] };
                const bool seated = rct3::park::ground::seat_followers(world->objects, &holds, &world->models, &world->grid, first_tile, last_tile);
                world->changed.ground.push_back(GroundChanged { .by = GroundChanged::By::Shaped, .first = first_tile, .last = last_tile, .cost = levelling_cost, .water = false, .seated = seated });
            }
            save::model::PlacedObject board = o;
            if (!action->picture.empty())
                board.advert = save::model::own_advert(&world->adverts, action->picture);
            put_down(world, std::move(board), ++id);
            put.objects.push_back(id);
            put.cost += price;
        }
        // An animal house brings its keeper's hut and troughs.
        for (const u64 placed : put.objects)
            house_animals(world, placed);
        if (!put.objects.empty())
            world->changed.put_scenery.push_back(std::move(put));
    }

    Outcome check(const World* world, const PlaceStructure* action)
    {
        if (!known(world, action->pieces))
            return std::unexpected(Refusal::Missing);
        // Only on land the park owns, sandbox or not, and clear of every solid item and path.
        const rct3::park::path::SolidTiles none_solid;
        if (rct3::park::scenery_problem(action->pieces, &world->models, &none_solid, { }, &world->grid, rct3::park::FitRules::Park) != rct3::park::ride::SiteProblem::None)
            return std::unexpected(Refusal::Forbidden);
        const rct3::park::path::SolidTiles placed = rct3::park::path::solid_tiles(action->pieces, &world->models, &world->grid);
        const rct3::park::path::SolidTiles standing = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        if (rct3::park::path::clash(&placed, &standing, world->paths, &world->grid) != rct3::park::path::Clash::None)
            return std::unexpected(Refusal::Forbidden);
        units::Money cost { };
        for (const save::model::PlacedObject& o : action->pieces)
            cost += price_of(world, &o);
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const PlaceStructure* action)
    {
        units::Money cost { };
        for (const save::model::PlacedObject& o : action->pieces)
            cost += price_of(world, &o);
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        PutScenery& put = world->changed.put_scenery.emplace_back(PutScenery { .by = PutScenery::By::Structure, .objects = { }, .cost = cost });
        u64 id = last_object_id(world->objects, &world->rides);
        for (const save::model::PlacedObject& o : action->pieces)
        {
            put_down(world, o, ++id);
            put.objects.push_back(id);
        }
    }

    Outcome check(const World* world, const MoveScenery* action)
    {
        if (action->objects.size() != action->to.size() || !known(world, action->to))
            return std::unexpected(Refusal::Missing);
        // Picked up, they leave their own room free.
        std::vector<save::model::PlacedObject> others = world->objects;
        for (const u64 id : action->objects)
        {
            const auto from = standing(world, id);
            if (from == world->objects.end())
                return std::unexpected(Refusal::Missing);
            others[static_cast<usize>(from - world->objects.begin())].hidden = true;
        }
        const auto room = rct3::park::scenery_room(others, &world->models, &world->grid, fit_rules(world));
        if (!std::ranges::all_of(action->to, [&](const save::model::PlacedObject& to) { return fits(world, &to, others, &room); }))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const MoveScenery* action)
    {
        TakenScenery taken { .by = TakenScenery::By::Moved, .objects = action->objects, .paid = { } };
        PutScenery put { .by = PutScenery::By::Move, .objects = { }, .cost = { } };
        for (usize i = 0; i < action->objects.size(); ++i)
        {
            const u64 object = action->objects[i];
            const auto bin = std::ranges::find(world->bins, object, &save::model::BinState::object_ref);
            const auto sign = std::ranges::find(world->signs, object, &save::model::SignState::object_ref);
            const std::optional<save::model::BinState> kept_bin = bin != world->bins.end() ? std::optional(*bin) : std::nullopt;
            const std::optional<save::model::SignState> kept_sign = sign != world->signs.end() ? std::optional(*sign) : std::nullopt;
            // A photo spot or a speaker keeps its name and music.
            std::optional<ItemSetup> kept_setup;
            for (const auto [e, item, setup] : world->sim.registry.view<const PathItem, const ItemSetup>().each())
                if (item.object == object)
                    kept_setup = setup;
            take_away(world, &*std::ranges::find(world->objects, object, &save::model::PlacedObject::id));
            const u64 id = last_object_id(world->objects, &world->rides) + 1;
            put_down(world, action->to[i], id, kept_bin, kept_sign);
            for (auto [e, item, setup] : world->sim.registry.view<const PathItem, ItemSetup>().each())
                if (kept_setup && item.object == id)
                    setup = *kept_setup;
            put.objects.push_back(id);
        }
        world->changed.taken_scenery.push_back(std::move(taken));
        world->changed.put_scenery.push_back(std::move(put));
    }

    Outcome check(const World* world, const RemoveScenery* action)
    {
        const Removal r = removal(world, action->objects);
        if (r.standing == 0)
            return std::unexpected(Refusal::Missing);
        if (r.entrance)
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kParkEntranceStays), Refusal::Shown::Box));
        if (!affordable(world, r.cost))
            return std::unexpected(Refusal(Refusal::CannotAfford, std::string(park::kCannotPayKey), Refusal::Shown::Box));
        return Checked { .cost = r.cost };
    }

    void apply(World* world, const RemoveScenery* action)
    {
        const units::Money cost = removal(world, action->objects).cost;
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        TakenScenery& taken = world->changed.taken_scenery.emplace_back(TakenScenery { .by = TakenScenery::By::Deleted, .objects = { }, .paid = cost });
        for (const u64 id : action->objects)
            if (const auto o = standing(world, id); o != world->objects.end())
            {
                take_away(world, &*o);
                taken.objects.push_back(id);
            }
    }

    Outcome check(const World* world, const TakeBackScenery* action)
    {
        units::Money back { };
        bool any = false;
        for (const u64 id : action->objects)
            if (const auto o = standing(world, id); o != world->objects.end())
            {
                any = true;
                back -= price_of(world, &*o);
            }
        if (!any)
            return std::unexpected(Refusal::Missing);
        return Checked { .cost = back };
    }

    void apply(World* world, const TakeBackScenery* action)
    {
        TakenScenery& taken = world->changed.taken_scenery.emplace_back(TakenScenery { .by = TakenScenery::By::TakenBack, .objects = { }, .paid = { } });
        for (const u64 id : action->objects)
            if (const auto o = standing(world, id); o != world->objects.end())
            {
                taken.paid -= price_of(world, &*o);
                take_away(world, &*o);
                taken.objects.push_back(id);
            }
        park::book(&world->park, &world->model.finance, &world->ledger_month, taken.paid, park::LedgerLine::Landscaping, park::Charge::IfAffordable);
    }

} // namespace rct3::simulation::actions
