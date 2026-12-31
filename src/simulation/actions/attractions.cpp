// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/attractions.hpp"

#include "park/attraction_objects.hpp"
#include "park/build_catalogue.hpp"
#include "park/demolish_refund.hpp"
#include "park/ground/holds.hpp"
#include "park/path/clearance.hpp"
#include "park/track/ground.hpp"
#include "park/track/rules.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/track.hpp"
#include "simulation/components.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <format>
#include <set>
#include <string_view>

namespace rct3::simulation::actions
{

    namespace
    {

        bool affordable(const World* world, units::Money cost)
        {
            return !world->park.cash || cost <= units::Money { } || *world->park.cash >= cost;
        }

        /// The ride placed whole, stall or facility of the build lists named `item` in `overlay`.
        std::optional<const rct3::park::BuildItem&> whole_item(const World* world, std::string_view item, std::string_view overlay)
        {
            const auto found = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return (i.kind == rct3::park::BuildKind::FlatRide || i.kind == rct3::park::BuildKind::Shop) && i.symbol == item && i.overlay == overlay; });
            return found != world->build_items.end() && !found->scenery.empty() && found->width > 0 && found->length > 0 ? std::optional<const rct3::park::BuildItem&>(*found) : std::nullopt;
        }

        /// Where a placing comes down, and what it takes: its site, the ground's height there, and the ground
        /// levelled for it when it stands on that.
        struct Placing
        {
            rct3::park::BuildItem item;
            save::model::PlacedObject object;
            rct3::park::ride::RideSite site;
            bool levels = false;
            rct3::park::ground::GroundCuts levelling;
            rct3::park::ground::GroundHolds holds;
            rct3::park::ride::SiteProblem problem = rct3::park::ride::SiteProblem::None;
            units::Money cost;
        };

        /// How `action` comes down, as the placing tool shows it; none when its item or its model is not read.
        std::optional<Placing> placing(const World* world, const PlaceAttraction* action)
        {
            const auto item = whole_item(world, action->item, action->overlay);
            if (!item)
                return std::nullopt;
            Placing p { .item = *item, .object = { }, .site = { }, .levelling = { }, .holds = { }, .cost = { } };
            save::model::PlacedObject& o = p.object;
            o.symbol = item->scenery;
            o.overlay = item->overlay;
            o.col = action->col;
            o.row = action->row;
            o.rotation = action->turn.value;
            o.base_height = action->height;
            o.force_absolute_height = true;
            if (!world->models.contains(rct3::park::object::model_ref(&o)))
                return std::nullopt;
            // The ground as the tool reads it: under the footprint's middle, or as high as it rises when not levelled.
            const std::array squares { static_cast<i32>(item->width), static_cast<i32>(item->length) };
            const std::array span = action->turn.value % 2 == 0 ? squares : std::array { squares[1], squares[0] };
            p.site = rct3::park::ride::ride_site({ action->col + (span[0] - 1) / 2, action->row + (span[1] - 1) / 2 }, squares, action->turn, &world->grid);
            p.site.col = action->col;
            p.site.row = action->row;
            p.site.turn = action->turn;
            p.site.span = span;
            const i32 ground = action->flatten == rct3::park::ride::Flatten::Off ? rct3::park::ride::clear_height(&p.site, &world->grid) : p.site.height;
            p.site.height = action->height;
            p.levels = action->height == ground;
            const rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
            p.problem = rct3::park::ride::site_problem(&p.site, &world->grid, world->paths, &solids);
            if (p.problem == rct3::park::ride::SiteProblem::None)
                p.problem = rct3::park::ride::water_problem(&p.site, item->water_only, world->water.bodies);
            if (p.levels)
            {
                // Levelled for it, unless a tile of its footprint may not be; then the ground may not rise over its base.
                p.levelling = item->water_only ? rct3::park::ground::GroundCuts { } : rct3::park::ride::levelled_ground(&p.site, action->flatten, &world->grid);
                p.holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
                (void)rct3::park::ground::allow_cuts(&p.levelling, &world->grid, &p.holds, world->water.bodies);
                if (p.problem == rct3::park::ride::SiteProblem::None && p.levelling.footprint.empty())
                    p.problem = rct3::park::ride::ground_problem(&p.site, &world->grid);
            }
            // Raised, it stands over the ground as it is, so none may rise into it; lowered, it lies wholly under it.
            else if (p.problem == rct3::park::ride::SiteProblem::None && action->height > ground)
                p.problem = rct3::park::ride::ground_problem(&p.site, &world->grid);
            else if (p.problem == rct3::park::ride::SiteProblem::None && !rct3::park::track::lies_buried(std::span(&o, 1), &world->models, &world->grid))
                p.problem = rct3::park::ride::SiteProblem::IntoGround;
            p.cost = item->price + (p.levels ? rct3::park::ground::cuts_cost(&p.levelling, &world->grid) : units::Money { });
            return p;
        }

        /// The site the ride saved as `ride`'s doors go round or beside, and the ground's height under it.
        struct DoorSite
        {
            rct3::park::ride::RideSite site;
            i32 ground = 0;
        };

        std::optional<DoorSite> door_site(const World* world, const save::model::Ride* ride, rct3::park::ride::DoorSpot door)
        {
            if (ride->kind != save::model::RideKind::Flat)
            {
                const rct3::park::ride::RideSite site { .col = door.col, .row = door.row, .height = door.height };
                return DoorSite { .site = site, .ground = rct3::park::ride::ride_site({ door.col, door.row }, { 1, 1 }, { }, &world->grid).height };
            }
            const auto item = built_from(world, &ride->base);
            if (!ride->base.spot || !item)
                return std::nullopt;
            const save::model::PlacementSpot& spot = *ride->base.spot;
            const std::array squares { static_cast<i32>(item->width), static_cast<i32>(item->length) };
            const rct3::park::ride::RideSite site { .col = spot.col, .row = spot.row, .turn = rct3::park::ride::spot_turn(&spot), .height = spot.height, .span = spot.direction % 2 == 0 ? squares : std::array { squares[1], squares[0] } };
            return DoorSite { .site = site, .ground = rct3::park::ride::ride_site({ spot.col + (site.span[0] - 1) / 2, spot.row + (site.span[1] - 1) / 2 }, squares, site.turn, &world->grid).height };
        }

        /// The door `action` places, as an object; none when the ride, its item or the door's model is not known.
        std::optional<save::model::PlacedObject> door_object(const World* world, const save::model::Ride* ride, const PlaceRideDoor* action)
        {
            save::model::PlacedObject o;
            if (!action->symbol.empty())
            {
                o.symbol = action->symbol;
                o.overlay = action->overlay;
            }
            else
            {
                const auto item = built_from(world, &ride->base);
                if (!item || item->entrance.empty() || item->exit.empty())
                    return std::nullopt;
                o.symbol = action->exit ? item->exit : item->entrance;
                o.overlay = item->door_overlay;
            }
            o.col = action->door.col;
            o.row = action->door.row;
            o.rotation = action->door.turn.value;
            o.base_height = action->door.height;
            o.force_absolute_height = true;
            if (!world->models.contains(rct3::park::object::model_ref(&o)))
                return std::nullopt;
            return o;
        }

        /// Adds `o` to the park under a new id, in the colours its model gives, and returns the id.
        u64 add_object(World* world, save::model::PlacedObject o)
        {
            o.id = new_object_id(world);
            o.owner_ref = o.id;
            o.colours = world->models.find(rct3::park::object::model_ref(&o))->second.default_colours; // Checked
            world->objects.push_back(std::move(o));
            return world->objects.back().id;
        }

        /// What the attraction `base` of the ride or stall is worth when pulled down: its track's pieces' prices for a
        /// tracked ride, else its item's price.
        units::Money worth(const World* world, const save::model::AttractionCommon* base, std::optional<const save::model::Ride&> ride)
        {
            if (ride && ride->kind == save::model::RideKind::Tracked)
                return track_cost(world, save::model::RideIndex { static_cast<usize>(&*ride - world->rides.rides.data()) });
            // shortcut: a flat ride or a stall gives back its item's price by the tracked rides' rule; use what its
            // kind's data says it is worth once that is read.
            const auto main = base->spot ? std::ranges::find(world->objects, base->spot->object, &save::model::PlacedObject::id) : world->objects.end();
            const auto model = main != world->objects.end() ? world->models.find(rct3::park::object::model_ref(&*main)) : world->models.end();
            return units::Money { model != world->models.end() ? model->second.price : 0 };
        }

    } // namespace

    std::optional<const rct3::park::BuildItem&> built_from(const World* world, const save::model::AttractionCommon* base)
    {
        const std::string_view kind = std::string_view(base->symbol).substr(0, base->symbol.find(':'));
        const auto found = std::ranges::find_if(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind != rct3::park::BuildKind::Scenery && strings::equals_ignoring_case(i.symbol, kind) && strings::equals_ignoring_case(i.overlay, base->overlay_path); });
        return found != world->build_items.end() ? std::optional<const rct3::park::BuildItem&>(*found) : std::nullopt;
    }

    Outcome check(const World* world, const PlaceAttraction* action)
    {
        const auto p = placing(world, action);
        if (!p)
            return std::unexpected(Refusal::Missing);
        if (p->problem != rct3::park::ride::SiteProblem::None)
            return std::unexpected(Refusal::Forbidden);
        if (!affordable(world, p->cost))
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = p->cost };
    }

    void apply(World* world, const PlaceAttraction* action)
    {
        Placing p = *placing(world, action); // Checked
        if (!park::book(&world->park, &world->model.finance, &world->ledger_month, p.cost, park::LedgerLine::RideConstruction, park::Charge::IfAffordable))
            return;
        // Set on the ground, it stands on it levelled, the scenery standing there seated again.
        if (p.levels)
        {
            rct3::park::ground::make_cuts(&world->grid, &p.levelling);
            (void)rct3::park::ground::seat_followers(world->objects, &p.holds, &world->models, &world->grid, { p.site.col - 1, p.site.row - 1 }, { p.site.col + p.site.span[0], p.site.row + p.site.span[1] });
        }
        const u64 object = add_object(world, p.object);
        const rct3::park::BuildItem& item = p.item;
        save::model::AttractionCommon base;
        base.id = new_object_id(world);
        base.overlay_path = item.overlay;
        // Built closed, as in the game: the player tests it and opens it from its window.
        base.state = save::model::AttractionState::Closed;
        base.flags = save::model::AttractionCommon::kNeverOpened;
        base.build_time = units::Seconds { world->park.time };
        base.placement = object;
        base.spot = save::model::PlacementSpot { object, action->col, action->row, action->height, static_cast<u8>(action->turn.value) };
        base.facing = static_cast<u8>(action->turn.value); // A stall serves the tile it faces
        BuiltAttraction built { .kind = BuiltAttraction::Kind::FlatRide, .attraction = base.id, .cost = p.cost };
        if (item.stall)
        {
            save::model::Stall& stall = world->rides.stalls.emplace_back();
            stall.base = std::move(base);
            stall.base.symbol = std::format("{}:sta", item.symbol);
            stall.base.name = rct3::park::ride::numbered_name(world->rides.stalls, stall.base.symbol);
            // Everything its kind sells that the park has invented, each named after its item.
            // shortcut: at the stall's own price for it; the game lowers a price over what guests would pay,
            // cap it so once carried items' price limits are read.
            for (const rct3::park::BuildItem::Goods& g : rct3::park::BuildOffer(&world->model.content).goods(&item))
                stall.items.push_back({ .kind_symbol = std::format("{}:cid", g.item), .price = { g.price }, .name = "%ME%" });
            // And the extras those take, at the usual amount, on none of them yet.
            rct3::park::ride::offer_extras(&stall, world->carried.items);
            // It joins the paths once one reaches its front (scene join_placed_rides).
            world->unjoined_stalls.push_back(save::model::StallIndex { world->rides.stalls.size() - 1 });
            built.kind = BuiltAttraction::Kind::Stall;
            world->changed.built_attractions.push_back(built);
            return;
        }
        save::model::Ride& ride = world->rides.rides.emplace_back();
        ride.base = std::move(base);
        if (item.kind == rct3::park::BuildKind::Shop)
        {
            // A facility (a toilet, a cash machine and the like): a special attraction, opening onto every side.
            ride.kind = save::model::RideKind::Special;
            ride.base.symbol = std::format("{}:sat", item.symbol);
            ride.base.name = rct3::park::ride::numbered_name(world->rides.rides, ride.base.symbol);
            ride.base.running_cost = kTuning.charges.facility_running_cost;
            built.kind = BuiltAttraction::Kind::Facility;
            world->changed.built_attractions.push_back(built);
            return;
        }
        ride.kind = save::model::RideKind::Flat;
        ride.base.symbol = std::format("{}:anr", item.symbol);
        // Its kind's name and a number, as the game names a new ride.
        ride.base.name = rct3::park::ride::numbered_name(world->rides.rides, ride.base.symbol);
        ride.base.running_cost = park::running_cost(item.price, false);
        // It waits for a load as every flat ride in the saved parks checked does, with no setting to change it.
        ride.options.min_wait = 10;
        ride.options.max_wait = 120;
        // A show ride puts on the first two of the tricks its kind knows after its idle that the park has researched,
        // until its window changes them.
        const rct3::park::object::ObjectModel& model = world->models.find(rct3::park::object::model_ref(&p.object))->second; // Checked
        if (auto tricks = rct3::park::ride::show_tricks(item.symbol, world->show_tricks, model.animation_names, model.animation_seconds); !tricks.empty())
        {
            // Each trick as far as the park has researched it; one it does not list stays offered.
            for (save::model::ShowTrick& t : tricks)
                if (const auto known = std::ranges::find_if(world->model.content.tricks, [&](const save::model::ShowTrick& k) { return strings::equals_ignoring_case(k.name, t.name); }); known != world->model.content.tricks.end())
                {
                    t.hidden = known->hidden;
                    t.available = known->available;
                    t.invented = known->invented;
                }
            save::model::RideShow& show = world->shows.emplace_back(save::model::RideShow { .ride = ride.base.id, .tricks = std::move(tricks), .order = { } });
            for (u32 t = 1; t < show.tricks.size() && show.order.size() < 2; ++t)
                if (show.tricks[t].available && show.tricks[t].invented && !show.tricks[t].hidden)
                    show.order.push_back(t);
        }
        // Its theme's fence, in the fence's own colours where its model is read.
        ride.fence_symbol = item.fence;
        ride.fence_overlay = item.fence_overlay;
        const save::model::PlacedObject panel { .symbol = item.fence, .overlay = item.fence_overlay };
        if (const auto fence = item.fence.empty() ? world->models.end() : world->models.find(rct3::park::object::model_ref(&panel)); fence != world->models.end())
            for (usize i = 0; i < ride.fence_colours.size(); ++i)
                ride.fence_colours[i] = static_cast<u8>(fence->second.default_colours[i]);
        world->changed.built_attractions.push_back(built);
    }

    Outcome check(const World* world, const PlaceRideDoor* action)
    {
        const std::optional<save::model::Ride&> ride = ride_of(&world->rides, action->ride);
        if (!ride || ride->kind == save::model::RideKind::Special)
            return std::unexpected(Refusal::Missing);
        const auto o = door_object(world, &*ride, action);
        const auto at = door_site(world, &*ride, action->door);
        if (!o || !at)
            return std::unexpected(Refusal::Missing);
        // The other door of the station it goes to keeps its tile.
        const bool tracked = ride->kind != save::model::RideKind::Flat;
        const usize k = tracked ? action->station : 0;
        const auto& other = k >= ride->stations.size() ? std::nullopt : action->exit ? ride->stations[k].entrance_spot : ride->stations[k].exit_spot;
        const rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(world->objects, &world->models, &world->grid);
        rct3::park::ride::SiteProblem problem = rct3::park::ride::door_problem(&at->site, action->door, other ? std::optional(rct3::park::ride::DoorSpot::of(&*other)) : std::nullopt, &world->grid, world->paths, &solids);
        // The ride's own door of that kind standing there moves when this one is placed, so it is no block.
        if (problem == rct3::park::ride::SiteProblem::Blocked && std::ranges::any_of(ride->stations, [&](const save::model::Station& st) {
                const auto& old = action->exit ? st.exit_spot : st.entrance_spot;
                return old && old->col == action->door.col && old->row == action->door.row;
            }))
            problem = rct3::park::ride::SiteProblem::None;
        if (problem != rct3::park::ride::SiteProblem::None)
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const PlaceRideDoor* action)
    {
        const std::optional<save::model::Ride&> found = ride_of(&world->rides, action->ride);
        save::model::Ride& ride = *found;
        save::model::PlacedObject o = *door_object(world, &ride, action);
        const DoorSite at = *door_site(world, &ride, action->door);
        // The door stands on ground levelled to the ride's height, as the ride does, unless it lies buried.
        if (at.site.height == at.ground || (at.site.height < at.ground && !rct3::park::track::lies_buried(std::span(&o, 1), &world->models, &world->grid)))
        {
            const rct3::park::ride::RideSite door { action->door.col, action->door.row, { }, at.site.height, { 1, 1 } };
            rct3::park::ride::level_ground(&world->grid, &door);
        }
        const u64 object = add_object(world, std::move(o));
        const bool tracked = ride.kind != save::model::RideKind::Flat;
        const usize station = tracked ? action->station : 0;
        if (ride.stations.size() <= station)
            ride.stations.resize(station + 1);
        // One placed before moves: at this station, or anywhere on a tracked ride that has just one of that door.
        const save::model::RideIndex index { static_cast<usize>(&ride - world->rides.rides.data()) };
        const rct3::park::track::TrackRules rules = index.value < world->track_rules.size() ? world->track_rules[index.value] : rct3::park::track::TrackRules { };
        const bool only_one = tracked && (action->exit ? rules.exits : rules.entrances) == rct3::park::track::kOneDoor;
        for (usize k = 0; k < ride.stations.size(); ++k)
        {
            if (k != station && !only_one)
                continue;
            u64& old = action->exit ? ride.stations[k].exit : ride.stations[k].entrance;
            if (const auto standing = std::ranges::find(world->objects, old, &save::model::PlacedObject::id); old != 0 && standing != world->objects.end())
                standing->hidden = true;
            old = 0;
            (action->exit ? ride.stations[k].exit_spot : ride.stations[k].entrance_spot).reset();
        }
        save::model::Station& doors = ride.stations[station];
        (action->exit ? doors.exit : doors.entrance) = object;
        (action->exit ? doors.exit_spot : doors.entrance_spot) = save::model::PlacementSpot { object, action->door.col, action->door.row, action->door.height, static_cast<u8>(action->door.turn.value) };
        world->changed.placed_doors.push_back({ .ride = action->ride, .station = station, .exit = action->exit });
        // Its station's platforms show steps down to its doors.
        if (tracked)
            update_platforms(world, index);
    }

    Outcome check(const World* world, DemolishAttraction action)
    {
        if (action.stall ? !stall_of(&world->rides, action.attraction) : !ride_of(&world->rides, action.attraction))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, DemolishAttraction action)
    {
        const std::optional<save::model::Ride&> ride = action.stall ? std::nullopt : ride_of(&world->rides, action.attraction);
        save::model::AttractionCommon& base = action.stall ? stall_of(&world->rides, action.attraction)->base : ride->base;
        const units::Money back = rct3::park::demolish_refund(worth(world, &base, ride), (base.flags & save::model::AttractionCommon::kNeverOpened) == 0);
        const rct3::park::AttractionRef ref = ride ? rct3::park::AttractionRef::of(save::model::RideIndex { static_cast<usize>(&*ride - world->rides.rides.data()) }) : rct3::park::AttractionRef::of(save::model::StallIndex { static_cast<usize>(&*stall_of(&world->rides, action.attraction) - world->rides.stalls.data()) });
        // Its building, doors and track, and what hangs from them, among them its stations' platforms.
        std::set<u64> parts;
        for (const auto& [id, owner] : rct3::park::attraction_objects(&world->rides, world->objects))
            if (owner == ref)
                parts.insert(id);
        if (ride && ride->track)
            for (const save::model::TrackPiece& piece : ride->track->pieces)
                if (piece.platform)
                    parts.insert(piece.platform->id);
        DemolishedAttraction gone { .attraction = action.attraction, .stall = action.stall, .objects = { }, .back = back };
        for (save::model::PlacedObject& o : world->objects)
            if (!o.hidden && (parts.contains(o.id) || parts.contains(o.owner_ref)))
            {
                o.hidden = true;
                gone.objects.push_back(o.id);
            }
        for (const auto [e, a] : world->sim.registry.view<const Attraction>().each())
            if (a.saved == base.id)
            {
                gone.simulated = e;
                break;
            }
        if (gone.simulated != entt::null)
            pull_down(&world->sim, gone.simulated);
        base.state = save::model::AttractionState::Closed;
        base.demolished = true;
        (void)park::book(&world->park, &world->model.finance, &world->ledger_month, -back, park::LedgerLine::RideConstruction, park::Charge::IfAffordable);
        world->changed.demolished.push_back(std::move(gone));
    }

} // namespace rct3::simulation::actions
