// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/pools.hpp"

#include "park/boundary_fence.hpp"
#include "park/build_catalogue.hpp"
#include "simulation/actions/track.hpp"
#include "simulation/components.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/swimming.hpp"

#include <algorithm>
#include <span>
#include <utility>

namespace rct3::simulation::actions
{

    namespace
    {

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || cost <= units::Money { } || *world->park.cash >= cost;
        }

        /// The pool type's price list, from its tools in the build lists; none until they are read.
        std::optional<std::span<const i32, 18>> pool_prices(const World* world)
        {
            if (world->build_items.empty())
                return std::nullopt;
            const auto type = std::ranges::find_if(world->build_items, [](const rct3::park::BuildItem& i) { return i.overlay == rct3::park::kPoolOverlay && i.pool_prices.size() == 18; });
            return type != world->build_items.end() ? std::optional(std::span<const i32, 18>(type->pool_prices.data(), 18)) : std::nullopt;
        }

        /// The changing room at `tile`, by its place among the pools' rooms.
        std::optional<usize> room_at(const rct3::park::pools::PoolMap* map, save::model::Tile tile)
        {
            const auto room = std::ranges::find_if(map->rooms, [&](const rct3::park::pools::PoolRoom& r) { return r.col == tile.col && r.row == tile.row; });
            return room != map->rooms.end() ? std::optional(static_cast<usize>(room - map->rooms.begin())) : std::nullopt;
        }

        /// Whether every tile from `from` to `to` is land the park owns outright.
        bool owned(const World* world, save::model::Tile from, save::model::Tile to)
        {
            for (i32 row = std::min(from.row, to.row); row <= std::max(from.row, to.row); ++row)
                for (i32 col = std::min(from.col, to.col); col <= std::max(from.col, to.col); ++col)
                    if (!world->grid.contains(col, row) || !rct3::park::owned_outright(&world->grid.at(col, row)))
                        return false;
            return true;
        }

        /// The pools with `change` done to a copy, and what that costs.
        template<typename Change> std::pair<rct3::park::pools::PoolMap, units::Money> changed(const World* world, Change&& change)
        {
            rct3::park::pools::PoolMap map = world->pools;
            const units::Money cost = change(map);
            return { std::move(map), cost };
        }

        /// Puts `map` in place of the pools, paid for by `cost`: the ground a square gone had dug is put back, and
        /// that under every square dug to its floor.
        void lay(World* world, rct3::park::pools::PoolMap map, units::Money cost, PoolsChanged done)
        {
            park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::RideConstruction, park::Charge::IfAffordable);
            for (const rct3::park::pools::PoolSquare& s : world->pools.squares)
                if (const auto now = map.at(s.col, s.row, s.surface); s.ground && (!now || now->surface != s.surface) && world->grid.contains(s.col, s.row))
                    world->grid.at(s.col, s.row).corners = *s.ground;
            world->pools = std::move(map);
            rct3::park::pools::dig_under_pools(&world->pools, &world->grid);
            done.cost = cost;
            world->changed.pools.push_back(done);
            // Pool rides' platforms show steps down the sides the paving now meets, or no longer does.
            for (usize ride = 0; ride < world->rides.rides.size() && ride < world->track_rules.size(); ++ride)
                if (world->track_rules[ride].pool_ride && !world->rides.rides[ride].base.demolished)
                    update_platforms(world, save::model::RideIndex { ride });
        }

        bool same(const rct3::park::pools::PoolMap* a, const rct3::park::pools::PoolMap* b)
        {
            return a->squares.size() == b->squares.size() && a->extras.size() == b->extras.size() && a->rooms.size() == b->rooms.size();
        }

    } // namespace

    Outcome check(const World* world, const LayPool* action)
    {
        const auto prices = pool_prices(world);
        if (!prices || action->squares.empty())
            return std::unexpected(Refusal::Missing);
        if (!owned(world, action->from, action->to))
            return std::unexpected(Refusal::Forbidden);
        const auto [map, cost] = changed(world, [&](rct3::park::pools::PoolMap& m) { return rct3::park::pools::lay_pool(&m, *prices, action->squares); });
        // A high diving board faces water under its boards' tip: beside it at its own level, or below it.
        for (const rct3::park::pools::PoolSquare& s : action->squares)
            if (s.kind == rct3::park::pools::PoolKind::HighDive)
            {
                const auto [dc, dr] = s.side.step();
                const auto faced = map.at(s.col + dc, s.row + dr);
                const auto tower = map.at(s.col, s.row);
                if (!faced || !tower || faced->kind != rct3::park::pools::PoolKind::Water || faced->surface > tower->surface)
                    return std::unexpected(Refusal::Forbidden);
            }
        if (!affordable(world, cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const LayPool* action)
    {
        auto [map, cost] = changed(world, [&](rct3::park::pools::PoolMap& m) { return rct3::park::pools::lay_pool(&m, *pool_prices(world), action->squares); });
        lay(world, std::move(map), cost, { .by = action->by == LayPool::By::Drag ? PoolsChanged::By::Drag : PoolsChanged::By::Trail, .from = action->from, .to = action->to });
    }

    Outcome check(const World* world, const TakeUpPool* action)
    {
        const auto prices = pool_prices(world);
        if (!prices)
            return std::unexpected(Refusal::Missing);
        const auto [map, cost] = changed(world, [&](rct3::park::pools::PoolMap& m) { return rct3::park::pools::take_up_pool(&m, *prices, action->from, action->to, action->level); });
        if (same(&map, &world->pools))
            return std::unexpected(Refusal::NothingToDo);
        return Checked { .cost = cost };
    }

    void apply(World* world, const TakeUpPool* action)
    {
        auto [map, cost] = changed(world, [&](rct3::park::pools::PoolMap& m) { return rct3::park::pools::take_up_pool(&m, *pool_prices(world), action->from, action->to, action->level); });
        lay(world, std::move(map), cost, { .by = PoolsChanged::By::TakenUp, .from = action->from, .to = action->to });
    }

    namespace
    {
        /// The build item of the pool extra or changing room `action` puts in.
        const rct3::park::BuildItem* extra_item(const World* world, const PutPoolExtra* action)
        {
            if (world->build_items.empty())
                return nullptr;
            const auto item = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return (i.kind == rct3::park::BuildKind::PoolExtra || i.kind == rct3::park::BuildKind::PoolRoom) && i.symbol == action->symbol && i.overlay == action->overlay; });
            return item != world->build_items.end() ? &*item : nullptr;
        }
    } // namespace

    Outcome check(const World* world, const PutPoolExtra* action)
    {
        const rct3::park::BuildItem* item = extra_item(world, action);
        if (item == nullptr)
            return std::unexpected(Refusal::Missing);
        const auto [col, row] = action->at;
        if (item->kind == rct3::park::BuildKind::PoolRoom)
        {
            if (!world->grid.contains(col, row) || !rct3::park::owned_outright(&world->grid.at(col, row)) || !rct3::park::pools::pool_room_fits(&world->pools, col, row, action->side))
                return std::unexpected(Refusal::Forbidden);
            return Checked { };
        }
        const auto fit = rct3::park::pools::pool_extra_fit(item->pool_extra);
        if (!rct3::park::pools::pool_extra_fits(&world->pools, col, row, &fit, action->side))
            return std::unexpected(Refusal::Forbidden);
        if (!affordable(world, item->price))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = item->price };
    }

    void apply(World* world, const PutPoolExtra* action)
    {
        const rct3::park::BuildItem& item = *extra_item(world, action);
        const auto [col, row] = action->at;
        if (item.kind == rct3::park::BuildKind::PoolRoom)
        {
            rct3::park::pools::PoolMap* pools = &world->pools;
            pools->rooms.push_back({ .symbol = item.symbol, .overlay = item.overlay, .col = col, .row = row, .side = action->side, .saved = { .build_time = units::Seconds { world->park.time } } });
            // A room on a complex that has one already takes on its settings; on one without, the complex is new and
            // takes the number of complexes the park has with it, so two may come to share one, as in the game's parks.
            // shortcut: the number is guessed from parks where it matched the count when each complex was built, and
            // only complexes with a room are counted; check in game how a new complex is numbered.
            rct3::park::pools::PoolRoom* room = &pools->rooms.back();
            const std::vector<usize> others = rct3::park::pools::pool_complex_rooms(pools, pools->rooms.size() - 1);
            if (others.size() > 1)
            {
                const rct3::park::pools::PoolRoom* first = &pools->rooms[others.front()];
                room->ticket = first->ticket;
                room->open = first->open;
                room->complex_name = first->complex_name;
                room->complex_number = first->complex_number;
                room->fluid = first->fluid;
                room->waves = first->waves;
                room->dirt = first->dirt;
            }
            else
            {
                room->complex_number = 0;
                for (usize i = 0; i < pools->rooms.size(); ++i)
                    if (const std::vector<usize> rooms = rct3::park::pools::pool_complex_rooms(pools, i); !rooms.empty() && rooms.front() == i)
                        ++room->complex_number;
            }
            world->changed.pools.push_back({ .by = PoolsChanged::By::Room, .from = action->at, .to = action->at });
            return;
        }
        park::book(&world->park, &world->model.finance, &world->ledger_month, item.price, park::LedgerLine::RideConstruction, park::Charge::IfAffordable);
        const save::model::PlacedObject placed_object { .symbol = item.symbol, .overlay = item.overlay };
        const auto model = world->models.find(rct3::park::object::model_key(&placed_object));
        world->pools.extras.push_back(
            {
                .symbol = item.symbol,
                .overlay = item.overlay,
                .col = col,
                .row = row,
                .side = action->side,
                .refund = units::Money { model != world->models.end() ? model->second.removal_cost : 0 },
                .fit = rct3::park::pools::pool_extra_fit(item.pool_extra),
            });
        world->changed.pools.push_back({ .by = PoolsChanged::By::Extra, .from = action->at, .to = action->at, .cost = item.price });
    }

    Outcome check(const World* world, RemovePoolRoom action)
    {
        if (!room_at(&world->pools, action.room))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, RemovePoolRoom action)
    {
        world->pools.rooms.erase(world->pools.rooms.begin() + static_cast<std::ptrdiff_t>(*room_at(&world->pools, action.room)));
        world->changed.pools.push_back({ .by = PoolsChanged::By::RoomRemoved, .from = action.room, .to = action.room });
    }

    namespace
    {
        /// The pools with the complex the room at `room` opens on taken up, each square as the delete tool takes it
        /// up; its rooms go with it. None without such a room, or a complex.
        std::optional<std::pair<rct3::park::pools::PoolMap, units::Money>> sold(const World* world, save::model::Tile room)
        {
            const auto prices = pool_prices(world);
            const auto at = room_at(&world->pools, room);
            if (!prices || !at)
                return std::nullopt;
            const std::vector<save::model::Tile> complex = rct3::park::pools::pool_complex(&world->pools, *at);
            if (complex.empty())
                return std::nullopt;
            return changed(world, [&](rct3::park::pools::PoolMap& m) {
                units::Money cost;
                for (const save::model::Tile tile : complex)
                    cost += rct3::park::pools::take_up_pool(&m, *prices, tile, tile);
                return cost;
            });
        }
    } // namespace

    Outcome check(const World* world, SellPoolComplex action)
    {
        const auto done = sold(world, action.room);
        if (!done)
            return std::unexpected(Refusal::Missing);
        return Checked { .cost = done->second };
    }

    void apply(World* world, SellPoolComplex action)
    {
        const save::model::Tile first = rct3::park::pools::pool_complex(&world->pools, *room_at(&world->pools, action.room)).front();
        auto [map, cost] = *sold(world, action.room);
        lay(world, std::move(map), cost, { .by = PoolsChanged::By::Sold, .from = first, .to = first });
    }

    namespace
    {
        /// The changing room's own door in the simulation, which its upkeep goes with; null for none.
        entt::entity door_of(const World* world, save::model::Tile room)
        {
            for (const auto [e, door] : world->sim.registry.view<const PoolDoor>().each())
                if (door.col == room.col && door.row == room.row)
                    return e;
            return entt::null;
        }
    } // namespace

    Outcome check(const World* world, const ChangePoolComplex* action)
    {
        if (!room_at(&world->pools, action->room))
            return std::unexpected(Refusal::Missing);
        if ((action->edit == PoolEdit::Mechanic || action->edit == PoolEdit::Inspection) && door_of(world, action->room) == entt::null)
            return std::unexpected(Refusal::Missing);
        if (action->edit == PoolEdit::Inspection && (action->value < 0 || std::cmp_greater_equal(action->value, kInspectionSeconds.size())))
            return std::unexpected(Refusal::Forbidden);
        if (action->edit == PoolEdit::Name && action->text.find_first_not_of(' ') == std::string::npos)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, const ChangePoolComplex* action)
    {
        const usize room = *room_at(&world->pools, action->room);
        if (action->edit == PoolEdit::Mechanic)
            world->sim.registry.get_or_emplace<Upkeep>(door_of(world, action->room)).called = true;
        else if (action->edit == PoolEdit::Inspection)
            world->sim.registry.get_or_emplace<Upkeep>(door_of(world, action->room)).inspect_every = kInspectionSeconds[static_cast<usize>(action->value)];
        else
            for (const usize r : rct3::park::pools::pool_complex_rooms(&world->pools, room))
            {
                rct3::park::pools::PoolRoom& to = world->pools.rooms[r];
                switch (action->edit)
                {
                    case PoolEdit::Ticket:
                        to.ticket = action->value;
                        break;
                    case PoolEdit::Fluid:
                        to.fluid = static_cast<u8>(std::clamp<i64>(action->value, 0, 2));
                        break;
                    case PoolEdit::WaveHeight:
                        to.waves.height = static_cast<f32>(action->value);
                        break;
                    case PoolEdit::WaveLength:
                        to.waves.frequency = { rct3::park::pools::kLeastWaveFrequency + rct3::park::pools::kMostWaveFrequency - static_cast<f32>(action->value) };
                        break;
                    case PoolEdit::WaveOn:
                        to.waves.on = { static_cast<f32>(action->value) };
                        break;
                    case PoolEdit::WaveEvery:
                        to.waves.every = { static_cast<f32>(action->value) * 60 };
                        break;
                    case PoolEdit::Name:
                        to.complex_name = action->text;
                        break;
                    case PoolEdit::Open:
                        to.open = action->value != 0;
                        break;
                    case PoolEdit::Mechanic:
                    case PoolEdit::Inspection:
                        break;
                }
            }
        world->changed.pools.push_back({ .by = action->edit == PoolEdit::Open ? PoolsChanged::By::Opened : PoolsChanged::By::Settings, .from = action->room, .to = action->room });
    }

} // namespace rct3::simulation::actions
