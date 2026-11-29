// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/scenery.hpp"

#include "park/edge_walls.hpp"
#include "park/item_category.hpp"
#include "park/scenery_fit.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/components.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"

#include <algorithm>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {

        /// Why `objects` may not be set down: one of an item whose model is not read, or one off the land scenery
        /// may go on (the park's own, or in a sandbox the map). Nothing when they may.
        std::optional<Refusal> unfit(const World& world, std::span<const save::model::PlacedObject> objects)
        {
            if (objects.empty() || std::ranges::any_of(objects, [&](const save::model::PlacedObject& o) { return !world.models.contains(rct3::park::object::model_ref(o)); }))
                return Refusal::Missing;
            // With no room taken and no paths, only the land can be in the way.
            if (rct3::park::scenery_problem(objects, world.models, { }, { }, world.grid, world.sandbox ? rct3::park::FitRules::Sandbox : rct3::park::FitRules::Park) != rct3::park::ride::SiteProblem::None)
                return Refusal::Forbidden;
            return std::nullopt;
        }

        /// The object saved under `id` while it stands, not pulled down. (The world lends its objects, so they
        /// change through a world seen as const as well.)
        auto standing(const World& world, u64 id)
        {
            return std::ranges::find_if(world.objects, [&](const save::model::PlacedObject& o) { return o.id == id && !o.hidden; });
        }

        /// Adds `o` to the park as the scenery saved under `id`, with what guests use of it, as `kept_bin` and
        /// `kept_sign` say when it was moved here.
        void put_down(World& world, save::model::PlacedObject o, u64 id, std::optional<save::model::BinState> kept_bin = std::nullopt, std::optional<save::model::SignState> kept_sign = std::nullopt)
        {
            o.id = id;
            o.owner_ref = id;
            world.placed.insert(id);
            world.objects.push_back(std::move(o));
            const save::model::PlacedObject& placed = world.objects.back();
            const rct3::park::object::ObjectModel& model = world.models.find(rct3::park::object::model_ref(placed))->second; // Checked
            if (const auto wall = rct3::park::edge_wall(placed, world.models, world.grid))
            {
                set_wall(world.sim, *wall, true);
                world.changed.walled_tiles.push_back(wall->tile);
            }
            // What guests use on the paths is theirs at once. Bins and signs are kept with the park; benches are
            // found again by their kind when it loads.
            const u32 category = model.category;
            const auto kind = category == std::to_underlying(rct3::park::ItemCategory::LitterBin) ? std::optional(PathItemKind::Bin) : category == std::to_underlying(rct3::park::ItemCategory::Bench) ? std::optional(PathItemKind::Bench) : category == std::to_underlying(rct3::park::ItemCategory::Sign) ? std::optional(PathItemKind::Sign) : sight_of(category, model.feature);
            if (const entt::entity item = kind ? add_path_item(world.sim, placed, *kind) : entt::null; item != entt::null)
            {
                if (*kind == PathItemKind::Bench && !model.seat_places.empty())
                    world.sim.registry.get<PathItem>(item).seats = static_cast<u8>(std::min<usize>(model.seat_places.size(), 255));
                if (*kind == PathItemKind::Bin)
                {
                    world.bins.push_back(kept_bin.value_or(save::model::BinState { .capacity = kNewBinPieces * kSavedBinPiece }));
                    world.bins.back().object_ref = id;
                }
                else if (*kind == PathItemKind::Sign)
                {
                    world.signs.push_back(kept_sign.value_or(save::model::SignState { }));
                    world.signs.back().object_ref = id;
                    if (world.signs.back().kind == 1)
                        world.sim.paths.set_no_entry(world.sim.registry.get<PathItem>(item).node, no_entry_side(placed), true);
                }
            }
            add_scenery(world.sim, placed, scenery_weight(category, model.feature));
            if (model.water_capacity)
                add_flower_bed(world.sim, placed, *model.water_capacity, std::nullopt);
        }

        /// Pulls `o` down: it stays among the objects, hidden, and guests stop using what stood on the path.
        void take_away(World& world, save::model::PlacedObject& o)
        {
            if (const auto model = world.models.find(rct3::park::object::model_ref(o)); model != world.models.end())
                add_scenery(world.sim, o, -scenery_weight(model->second.category, model->second.feature));
            const auto wall = rct3::park::edge_wall(o, world.models, world.grid);
            o.hidden = true;
            auto& r = world.sim.registry;
            std::vector<entt::entity> gone;
            const auto sign = std::ranges::find(world.signs, o.id, &save::model::SignState::object_ref);
            for (const auto [e, item] : r.view<const PathItem>().each())
                if (item.object == o.id)
                {
                    gone.push_back(e);
                    if (sign != world.signs.end() && sign->kind == 1)
                        world.sim.paths.set_no_entry(item.node, no_entry_side(o), false);
                }
            for (const auto [e, bed] : r.view<const FlowerBed>().each())
                if (bed.object == o.id)
                    gone.push_back(e);
            r.destroy(gone.begin(), gone.end());
            std::erase_if(world.bins, [&](const save::model::BinState& b) { return b.object_ref == o.id; });
            std::erase_if(world.signs, [&](const save::model::SignState& s) { return s.object_ref == o.id; });
            if (wall)
            {
                set_wall(world.sim, *wall, false);
                world.changed.walled_tiles.push_back(wall->tile);
            }
        }

        /// What pulling down those of `objects` standing costs, and whether the park's entrance is among them.
        struct Removal
        {
            units::Money cost { };
            usize standing = 0;
            bool entrance = false;
        };

        Removal removal(const World& world, std::span<const u64> objects)
        {
            Removal out;
            for (const u64 id : objects)
            {
                const auto o = standing(world, id);
                if (o == world.objects.end())
                    continue;
                ++out.standing;
                const auto model = world.models.find(rct3::park::object::model_ref(*o));
                if (model != world.models.end() && model->second.category == std::to_underlying(rct3::park::ItemCategory::ParkEntrance))
                    out.entrance = true;
                out.cost += units::Money { model != world.models.end() ? model->second.removal_cost : 0 };
            }
            return out;
        }

        bool affordable(const World& world, units::Money cost)
        {
            return !world.park.cash || cost <= units::Money { } || *world.park.cash >= cost;
        }

    } // namespace

    Outcome check(const World& world, const PlaceScenery& action)
    {
        if (const auto why = unfit(world, action.objects))
            return std::unexpected(*why);
        const units::Money cost { action.each.value * static_cast<i64>(action.objects.size()) };
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World& world, const PlaceScenery& action)
    {
        const units::Money cost { action.each.value * static_cast<i64>(action.objects.size()) };
        if (!park::book(world.park, world.model.finance, world.ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        PutScenery& put = world.changed.put_scenery.emplace_back(PutScenery { .by = PutScenery::By::Item, .objects = { }, .cost = cost });
        u64 id = last_object_id(world.objects, world.rides);
        for (const save::model::PlacedObject& o : action.objects)
        {
            put_down(world, o, ++id);
            put.objects.push_back(id);
        }
    }

    Outcome check(const World& world, const PlaceStructure& action)
    {
        if (const auto why = unfit(world, action.pieces))
            return std::unexpected(*why);
        if (!affordable(world, action.cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = action.cost };
    }

    void apply(World& world, const PlaceStructure& action)
    {
        if (!park::book(world.park, world.model.finance, world.ledger_month, action.cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        PutScenery& put = world.changed.put_scenery.emplace_back(PutScenery { .by = PutScenery::By::Structure, .objects = { }, .cost = action.cost });
        u64 id = last_object_id(world.objects, world.rides);
        for (const save::model::PlacedObject& o : action.pieces)
        {
            put_down(world, o, ++id);
            put.objects.push_back(id);
        }
    }

    Outcome check(const World& world, const MoveScenery& action)
    {
        if (standing(world, action.object) == world.objects.end())
            return std::unexpected(Refusal::Missing);
        if (const auto why = unfit(world, std::span(&action.to, 1)))
            return std::unexpected(*why);
        return Checked { };
    }

    void apply(World& world, const MoveScenery& action)
    {
        const auto from = std::ranges::find(world.objects, action.object, &save::model::PlacedObject::id);
        const auto bin = std::ranges::find(world.bins, action.object, &save::model::BinState::object_ref);
        const auto sign = std::ranges::find(world.signs, action.object, &save::model::SignState::object_ref);
        const std::optional<save::model::BinState> kept_bin = bin != world.bins.end() ? std::optional(*bin) : std::nullopt;
        const std::optional<save::model::SignState> kept_sign = sign != world.signs.end() ? std::optional(*sign) : std::nullopt;
        take_away(world, *from);
        world.changed.taken_scenery.push_back({ .by = TakenScenery::By::Moved, .objects = { action.object }, .paid = { } });
        const u64 id = last_object_id(world.objects, world.rides) + 1;
        put_down(world, action.to, id, kept_bin, kept_sign);
        world.changed.put_scenery.push_back({ .by = PutScenery::By::Move, .objects = { id }, .cost = { } });
    }

    Outcome check(const World& world, const RemoveScenery& action)
    {
        const Removal r = removal(world, action.objects);
        if (r.standing == 0)
            return std::unexpected(Refusal::Missing);
        if (r.entrance)
            return std::unexpected(Refusal(Refusal::Forbidden, std::string(kParkEntranceStays), Refusal::Shown::Box));
        if (!affordable(world, r.cost))
            return std::unexpected(Refusal(Refusal::CannotAfford, std::string(park::kCannotPayKey), Refusal::Shown::Box));
        return Checked { .cost = r.cost };
    }

    void apply(World& world, const RemoveScenery& action)
    {
        const units::Money cost = removal(world, action.objects).cost;
        if (!park::book(world.park, world.model.finance, world.ledger_month, cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            return;
        TakenScenery& taken = world.changed.taken_scenery.emplace_back(TakenScenery { .by = TakenScenery::By::Deleted, .objects = { }, .paid = cost });
        for (const u64 id : action.objects)
            if (const auto o = standing(world, id); o != world.objects.end())
            {
                take_away(world, *o);
                taken.objects.push_back(id);
            }
    }

    Outcome check(const World& world, const TakeBackScenery& action)
    {
        const auto still = std::ranges::count_if(action.objects, [&](u64 id) { return standing(world, id) != world.objects.end(); });
        if (still == 0)
            return std::unexpected(Refusal::Missing);
        return Checked { .cost = units::Money { -action.each.value * still } };
    }

    void apply(World& world, const TakeBackScenery& action)
    {
        TakenScenery& taken = world.changed.taken_scenery.emplace_back(TakenScenery { .by = TakenScenery::By::TakenBack, .objects = { }, .paid = { } });
        for (const u64 id : action.objects)
            if (const auto o = standing(world, id); o != world.objects.end())
            {
                take_away(world, *o);
                taken.objects.push_back(id);
            }
        taken.paid = units::Money { -action.each.value * static_cast<i64>(taken.objects.size()) };
        park::book(world.park, world.model.finance, world.ledger_month, taken.paid, park::LedgerLine::Landscaping, park::Charge::IfAffordable);
    }

} // namespace rct3::simulation::actions
