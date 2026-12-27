// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/track.hpp"

#include "park/demolish_refund.hpp"
#include "park/ground/holds.hpp"
#include "park/object/placement.hpp"
#include "park/pools/pools.hpp"
#include "park/ride/placement.hpp"
#include "park/track/edit.hpp"
#include "park/track/ground.hpp"
#include "park/track/rules.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/components.hpp"

#include <algorithm>
#include <format>
#include <glm/geometric.hpp>
#include <optional>
#include <span>
#include <unordered_map>

namespace rct3::simulation::actions
{

    namespace
    {

        /// How near a piece's end must come to where a piece starts to meet it, in park units.
        constexpr f32 kCloses = 0.1f;
        constexpr std::string_view kSectionTag = ":tks"; ///< Of a piece's saved symbol

        /// The ride saved as `id` with a track, and where it is kept.
        std::optional<save::model::RideIndex> tracked(const World* world, save::model::ObjectId id)
        {
            const auto ride = ride_of(&world->rides, id);
            return ride && ride->track ? std::optional(save::model::RideIndex { static_cast<usize>(&*ride - world->rides.rides.data()) }) : std::nullopt;
        }

        /// The pieces of the overlay the ride kept at `ride` is built from: its pieces', else the one it is begun in.
        std::optional<const rct3::park::track::PieceCatalogue&> catalogue_of(const World* world, save::model::RideIndex ride, const save::model::PlacedObject* laying = nullptr)
        {
            auto overlay = ride_track_overlay(world, ride);
            if (!overlay && laying != nullptr)
                overlay = laying->overlay;
            const auto c = overlay ? world->track_catalogues.find(*overlay) : world->track_catalogues.end();
            return c != world->track_catalogues.end() ? std::optional<const rct3::park::track::PieceCatalogue&>(c->second) : std::nullopt;
        }

        save::model::PlacedObject* object_of(World* world, u64 id)
        {
            const auto o = std::ranges::find(world->objects, id, &save::model::PlacedObject::id);
            return o != world->objects.end() ? &*o : nullptr;
        }

        bool meets(const rct3::park::track::TrackTip* a, const rct3::park::track::TrackTip* b)
        {
            return glm::length(a->position - b->position) < kCloses && a->end == b->end;
        }

        /// Changes what the ride kept at `ride` and the attraction the park runs for it cost to run by `cost` of track.
        void add_running_cost(World* world, save::model::RideIndex ride, units::Money cost)
        {
            save::model::AttractionCommon& base = world->rides.rides[ride.value].base;
            base.running_cost = std::max(base.running_cost + park::running_cost(cost, true), units::Money { });
            for (const auto [e, a] : world->sim.registry.view<Attraction>().each())
                if (a.saved == base.id)
                    a.running_cost = base.running_cost;
        }

        /// Swaps the ride kept at `ride`'s pieces where its kind's patterns say, as a lift hill's start and end; each
        /// object swapped moves where its piece now starts.
        void swap_patterns(World* world, save::model::RideIndex ride, const rct3::park::track::PieceCatalogue* c)
        {
            save::model::Track& track = *world->rides.rides[ride.value].track;
            std::vector<rct3::park::track::LaidPiece> laid;
            for (const save::model::TrackPiece& p : track.pieces)
                if (const auto shape = rct3::park::track::shape_named(c, p.symbol))
                    laid.push_back({ static_cast<usize>(&*shape - c->pieces.data()), p.reversed });
            if (laid.size() != track.pieces.size() || ride.value >= world->track_rules.size())
                return;
            const std::vector<rct3::park::track::LaidPiece> swapped = rct3::park::track::apply_patterns(c->pieces, laid, world->track_rules[ride.value].patterns, track.circuit);
            for (usize i = 0; i < laid.size() && swapped != laid; ++i)
            {
                save::model::TrackPiece& piece = track.pieces[i];
                save::model::PlacedObject* object = object_of(world, piece.scenery);
                if (swapped[i] == laid[i] || object == nullptr)
                    continue;
                // Where the piece starts: past the piece before it, or where it starts itself.
                const save::model::PlacedObject* before = i > 0 ? object_of(world, track.pieces[i - 1].scenery) : nullptr;
                const rct3::park::track::TrackTip start = before != nullptr ? rct3::park::track::tip_of(before, &c->pieces[swapped[i - 1].index], swapped[i - 1].reversed, &world->grid) : rct3::park::track::start_of(object, &c->pieces[laid[i].index], laid[i].reversed, &world->grid);
                const rct3::park::track::PieceShape& shape = c->pieces[swapped[i].index];
                const auto placed = rct3::park::track::place_after(&start, &shape, swapped[i].reversed, &world->grid);
                if (!placed)
                    continue;
                object->symbol = placed->object.symbol;
                object->col = placed->object.col;
                object->row = placed->object.row;
                object->rotation = placed->object.rotation;
                object->base_height = placed->object.base_height;
                piece.symbol = shape.record.name + std::string(kSectionTag);
                piece.tile_x = object->col;
                piece.tile_z = object->row;
                piece.height = object->base_height.value_or(0);
                piece.direction = static_cast<u8>(object->rotation);
                piece.reversed = swapped[i].reversed;
            }
        }

        /// What laying `laid` on the ride kept at `ride` costs; none when its piece is not its catalogue's.
        std::optional<units::Money> laid_price(const World* world, save::model::RideIndex ride, const TrackPieceLaid* laid)
        {
            const auto c = catalogue_of(world, ride, &laid->object);
            const auto shape = c ? rct3::park::track::shape_named(&*c, laid->piece) : std::nullopt;
            if (!shape || !world->models.contains(rct3::park::object::model_ref(&laid->object)))
                return std::nullopt;
            return piece_price(world, ride, &*shape, &laid->object);
        }

        /// Whether laying `way` in its order, each piece cutting the ground as lay() does, meets a cut that is
        /// refused: a later piece's cut is held against the ground earlier ones cut and the roofs they keep.
        bool way_cut_refused(const World* world, std::span<const TrackPieceLaid> way)
        {
            save::model::TerrainGrid grid = world->grid;
            std::vector<save::model::PlacedObject> objects = world->objects;
            for (const TrackPieceLaid& laid : way)
            {
                rct3::park::ground::GroundCuts cuts = rct3::park::track::ground_cuts(std::span(&laid.object, 1), &world->models, &grid, LayTrackPiece { }.smooth_cuts);
                if (!cuts.footprint.empty())
                {
                    const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(objects, &world->models, world->paths, &grid);
                    if (!rct3::park::ground::allow_cuts(&cuts, &grid, &holds, world->water.bodies))
                        return true;
                    rct3::park::ground::make_cuts(&grid, &cuts);
                }
                objects.push_back(laid.object);
            }
            return false;
        }

        /// Lays `laid` as LayTrackPiece says, recording it in `record`; false when it is not laid.
        bool lay(World* world, save::model::RideIndex index, const TrackPieceLaid* laid, const LayTrackPiece* how, TrackLaid* record)
        {
            save::model::Ride& ride = world->rides.rides[index.value];
            save::model::Track& track = *ride.track;
            const auto c = catalogue_of(world, index, &laid->object);
            const auto found = c ? rct3::park::track::shape_named(&*c, laid->piece) : std::nullopt;
            if (!found)
                return false;
            const rct3::park::track::PieceShape& shape = *found;
            const auto over = how->over ? std::ranges::find(track.pieces, *how->over, &save::model::TrackPiece::id) : track.pieces.end();
            if (how->over && over == track.pieces.end())
                return false;
            save::model::PlacedObject* old = over != track.pieces.end() ? object_of(world, over->scenery) : nullptr;
            // The ground it passes into is cut down round it, sharply or smoothly; a piece whose own tiles may not be
            // cut is not laid.
            const std::span<const save::model::PlacedObject> standing(&laid->object, 1);
            rct3::park::ground::GroundCuts cuts = rct3::park::track::ground_cuts(standing, &world->models, &world->grid, how->smooth_cuts);
            std::optional<rct3::park::ground::GroundHolds> holds;
            if (!cuts.footprint.empty())
            {
                holds = rct3::park::ground::ground_holds(world->objects, &world->models, world->paths, &world->grid);
                if (!rct3::park::ground::allow_cuts(&cuts, &world->grid, &*holds, world->water.bodies))
                    return false;
            }
            const units::Money cost = piece_price(world, index, &shape, &laid->object);
            if (!park::book(&world->park, &world->model.finance, &world->ledger_month, cost, park::LedgerLine::RideConstruction, how->charge))
                return false;
            add_running_cost(world, index, cost);
            save::model::PlacedObject object = laid->object;
            object.id = old != nullptr ? old->id : new_object_id(world);
            object.owner_ref = old != nullptr ? old->owner_ref : object.id;
            save::model::TrackPiece piece;
            if (!track.pieces.empty())
            {
                const save::model::TrackPiece& before = over != track.pieces.end() ? *over : track.pieces.back();
                piece.colours = before.colours;
                piece.segment = track.segments.empty() || over != track.pieces.end() ? before.segment : static_cast<u32>(track.segments.size() - 1);
                piece.asset = before.asset;
                if (const save::model::PlacedObject* o = object_of(world, before.scenery))
                    object.colours = o->colours;
            }
            else
            {
                const rct3::park::track::TrackRules rules = index.value < world->track_rules.size() ? world->track_rules[index.value] : rct3::park::track::TrackRules { };
                piece.colours = rct3::park::track::starting_colours(&rules, c->pieces);
                object.colours = { piece.colours[0], piece.colours[1], piece.colours[2] };
            }
            if (laid->colours)
            {
                piece.colours = *laid->colours;
                object.colours = { (*laid->colours)[0], (*laid->colours)[1], (*laid->colours)[2] };
            }
            record->cost += cost;
            record->at = record->at.value_or(rct3::park::track::start_of(&laid->object, &shape, laid->reversed, &world->grid).position);
            // The scenery standing where the ground is cut is seated again.
            // shortcut: the cut costs nothing, upgrade when the original's price for moving ground is matched.
            record->reground = record->reground || !rct3::park::track::buried_hollows(standing, &world->models, &world->grid).empty();
            if (!cuts.footprint.empty())
            {
                save::model::Tile low = cuts.footprint.front().tile;
                save::model::Tile high = low;
                for (const std::vector<rct3::park::ground::GroundCut>* part : { &cuts.footprint, &cuts.rim })
                    for (const rct3::park::ground::GroundCut& cut : *part)
                    {
                        low = { std::min(low.col, cut.tile.col), std::min(low.row, cut.tile.row) };
                        high = { std::max(high.col, cut.tile.col), std::max(high.row, cut.tile.row) };
                    }
                rct3::park::ground::make_cuts(&world->grid, &cuts);
                (void)rct3::park::ground::seat_followers(world->objects, &*holds, &world->models, &world->grid, low, high);
                record->reground = true;
            }
            const bool closed_before = track.circuit;
            const rct3::park::track::TrackTip next = rct3::park::track::tip_of(&laid->object, &shape, laid->reversed, &world->grid);
            const bool opening = track.pieces.empty() || (!track.segments.empty() && track.segments.back().piece_count == 0);
            // Its end meeting where the first piece of its stretch starts closes the track.
            if (!opening && !how->backward && over == track.pieces.end())
            {
                const save::model::TrackPiece& first = track.pieces.at(track.segments.empty() ? 0 : track.segments.back().first_piece);
                const save::model::PlacedObject* first_object = object_of(world, first.scenery);
                if (const auto first_shape = rct3::park::track::shape_named(&*c, first.symbol); first_object != nullptr && first_shape)
                {
                    const auto track_tip = rct3::park::track::start_of(first_object, &*first_shape, first.reversed, &world->grid);
                    const bool closes = meets(&next, &track_tip);
                    if (!track.segments.empty())
                        track.segments.back().closed = closes;
                    track.circuit = closes && std::ranges::all_of(track.segments, &save::model::TrackSegment::closed);
                }
            }
            piece.id = over != track.pieces.end() ? over->id : object.id;
            piece.symbol = shape.record.name + std::string(kSectionTag);
            piece.scenery = object.id;
            piece.tile_x = object.col;
            piece.tile_z = object.row;
            piece.height = object.base_height.value_or(0);
            piece.direction = static_cast<u8>(object.rotation);
            piece.reversed = laid->reversed != how->backward;
            // Brake speeds are stored in whole metres a second, as the files do; none until set, so the ride's.
            if (shape.record.role == rct3::park::track::kRoleBrakes || shape.record.role == rct3::park::track::kRoleBlockBrake)
                piece.brake_speed = laid->brake_speed > 0 ? std::optional(laid->brake_speed) : std::nullopt;
            if (shape.record.role == kHoldingRole)
                piece.holding_time = laid->holding_time;
            piece.car_turn = static_cast<f32>(laid->car_turn);
            piece.facing = laid->facing;
            record->objects.push_back(object.id);
            if (over != track.pieces.end())
            {
                // The piece built over is paid back, and its station's platform goes, built again if the new piece
                // is one.
                if (const auto old_shape = rct3::park::track::shape_named(&*c, over->symbol))
                {
                    const units::Money back = piece_price(world, index, &*old_shape, old);
                    add_running_cost(world, index, -back);
                    const units::Money refund = rct3::park::demolish_refund(back, (ride.base.flags & save::model::AttractionCommon::kNeverOpened) == 0);
                    (void)park::book(&world->park, &world->model.finance, &world->ledger_month, -refund, park::LedgerLine::RideConstruction, park::Charge::IfAffordable);
                    record->back += refund;
                }
                hide_platform(world, &*over);
                *over = piece;
                *old = std::move(object);
                record->over = true;
                swap_patterns(world, index, &*c);
                return true;
            }
            track.pieces.insert(how->backward ? track.pieces.begin() : track.pieces.end(), piece);
            if (!track.segments.empty())
                ++track.segments.back().piece_count;
            world->objects.push_back(std::move(object));
            // A joined piece is laid with its other half on the other track: on after that track's open end where
            // it starts, else as a stretch of its own.
            // shortcut: demolishing or building over one half leaves the other as it is, upgrade by finding the
            // other half on the same tiles.
            if (const auto other = how->split != rct3::park::track::SplitState::None && !shape.record.partner.empty() ? rct3::park::track::shape_named(&*c, shape.record.partner) : std::nullopt)
            {
                save::model::PlacedObject half = world->objects.back();
                half.id = new_object_id(world);
                half.owner_ref = half.id;
                half.symbol = other->record.item;
                save::model::TrackPiece joined = piece;
                joined.id = joined.scenery = half.id;
                joined.symbol = other->record.name + std::string(kSectionTag);
                const rct3::park::track::TrackTip start = rct3::park::track::start_of(&half, &*other, joined.reversed, &world->grid);
                const rct3::park::track::TrackTip end = rct3::park::track::tip_of(&half, &*other, joined.reversed, &world->grid);
                const auto end_of = [&](const save::model::TrackPiece& p) -> std::optional<rct3::park::track::TrackTip> {
                    const auto s = rct3::park::track::shape_named(&*c, p.symbol);
                    const save::model::PlacedObject* o = object_of(world, p.scenery);
                    return s && o != nullptr && s->record.side == other->record.side ? std::optional(rct3::park::track::tip_of(o, &*s, p.reversed, &world->grid)) : std::nullopt;
                };
                std::optional<usize> onto;
                const auto& segments = track.segments;
                for (usize s = 0; !onto && s + 1 < segments.size(); ++s)
                    if (const auto tip = segments[s].closed || segments[s].piece_count == 0 ? std::nullopt : end_of(track.pieces.at(segments[s].first_piece + segments[s].piece_count - 1)); tip && meets(&*tip, &start))
                        onto = s;
                const usize s = rct3::park::track::add_piece(&track, onto, std::move(joined));
                // Its end meeting where its stretch starts closes that stretch.
                if (segments[s].piece_count > 1)
                {
                    const save::model::TrackPiece& first = track.pieces.at(segments[s].first_piece);
                    const auto first_shape = rct3::park::track::shape_named(&*c, first.symbol);
                    const save::model::PlacedObject* first_object = object_of(world, first.scenery);
                    if (first_shape && first_object != nullptr)
                    {
                        const rct3::park::track::TrackTip start = rct3::park::track::start_of(first_object, &*first_shape, first.reversed, &world->grid);
                        track.segments[s].closed = meets(&end, &start);
                    }
                }
                track.circuit = std::ranges::all_of(track.segments, &save::model::TrackSegment::closed);
                record->objects.push_back(half.id);
                world->objects.push_back(std::move(half));
            }
            // A pool ride has no doors: its stations join a pool complex's paving.
            record->closed = record->closed || (track.circuit && !closed_before && !(index.value < world->track_rules.size() && world->track_rules[index.value].pool_ride));
            // Its end meeting where another open stretch starts, as across a gap left mid-track, joins that one on.
            auto& segments = track.segments;
            for (usize s = 0; !how->backward && segments.size() > 1 && !segments.back().closed && s + 1 < segments.size(); ++s)
            {
                const save::model::TrackPiece* start = segments[s].closed || segments[s].piece_count == 0 ? nullptr : &track.pieces.at(segments[s].first_piece);
                const auto start_shape = start != nullptr ? rct3::park::track::shape_named(&*c, start->symbol) : std::nullopt;
                const save::model::PlacedObject* start_object = start != nullptr ? object_of(world, start->scenery) : nullptr;
                const auto start_tip = rct3::park::track::start_of(start_object, &*start_shape, start->reversed, &world->grid);
                if (start_shape && start_object != nullptr && start_shape->record.side == shape.record.side && meets(&next, &start_tip))
                {
                    rct3::park::track::join_stretch(&track, s);
                    break;
                }
            }
            swap_patterns(world, index, &*c);
            return true;
        }

    } // namespace

    bool has_platform(const rct3::park::track::PieceShape* shape)
    {
        return (shape->record.flags & rct3::park::track::kPieceStation) != 0 || shape->record.role == rct3::park::track::kRoleStation;
    }

    rct3::park::ride::PlatformPlace platform_place(const rct3::park::track::PieceShape* shape, const rct3::park::ride::PlatformPlace* neighbours)
    {
        // A piece whose platform stands alone takes no part in a longer station.
        const bool alone = (shape->record.flags & rct3::park::track::kPiecePlatformAlone) != 0;
        return { .station_before = !alone && neighbours->station_before, .station_after = !alone && neighbours->station_after, .track_before = neighbours->track_before, .track_after = neighbours->track_after, .run = shape->record.platform_run, .side = shape->record.side };
    }

    std::string platform_file(std::string_view style, std::string_view type)
    {
        return type.empty() ? std::string { } : std::format("Tracks/Platforms/{}/{}", style, type);
    }

    void update_platforms(World* world, save::model::RideIndex index)
    {
        save::model::Ride& ride = world->rides.rides.at(index.value);
        const auto c = catalogue_of(world, index);
        const std::string platforms = platform_file(ride.platform_style, ride.platform_type);
        const auto names = world->platform_names.find(platforms);
        if (!c || !ride.track || names == world->platform_names.end())
            return;
        auto& pieces = ride.track->pieces;
        std::vector<rct3::park::ride::DoorSpot> doors;
        for (const save::model::Station& s : ride.stations)
            for (const auto& spot : { s.entrance_spot, s.exit_spot })
                if (spot)
                    doors.push_back(rct3::park::ride::DoorSpot::of(&*spot));
        // A pool ride's station has no doors; where the complex's paving meets a side of it, its platform shows
        // steps down that side as it would for a door there.
        if (index.value < world->track_rules.size() && world->track_rules[index.value].pool_ride)
            for (const save::model::TrackPiece& p : pieces)
                for (i32 q = 0; q < 4; ++q)
                    if (const rct3::park::Side side = rct3::park::Side::from(q); rct3::park::pools::slide_platform_joined(&world->pools, { .col = p.tile_x, .row = p.tile_z, .height = p.height, .turn = rct3::park::ModelTurn::from(p.direction) }, side))
                    {
                        const auto [dc, dr] = side.step();
                        doors.push_back({ .col = p.tile_x + dc, .row = p.tile_z + dr, .turn = rct3::park::object::turn_facing(side.opposite()), .height = p.height });
                    }
        const auto station = [&](usize i) {
            const auto shape = rct3::park::track::shape_named(&*c, pieces[i].symbol);
            return pieces[i].platform.has_value() || (shape && has_platform(&*shape));
        };
        bool changed = false;
        for (usize i = 0; i < pieces.size(); ++i)
        {
            const auto shape = station(i) ? rct3::park::track::shape_named(&*c, pieces[i].symbol) : std::nullopt;
            if (!shape)
                continue;
            // shortcut: the open end being built on counts as the track's end, which only the aquarium's platforms
            // show; upgrade by leaving that end open while the construction panel is on it.
            const rct3::park::ride::PlatformPlace beside { .station_before = i > 0 ? station(i - 1) : ride.track->circuit && station(pieces.size() - 1), .station_after = i + 1 < pieces.size() ? station(i + 1) : ride.track->circuit && station(0), .track_before = i > 0 || ride.track->circuit, .track_after = i + 1 < pieces.size() || ride.track->circuit };
            const rct3::park::ride::PlatformPlace place = platform_place(&*shape, &beside);
            const auto name = rct3::park::ride::platform_symbol(ride.platform_type, &pieces[i], &place, doors, names->second);
            if (!name)
            {
                // Its type has no platform for it there, as some have none without stairs.
                hide_platform(world, &pieces[i]);
                changed = changed || pieces[i].platform.has_value();
                continue;
            }
            auto platform = pieces[i].platform ? std::ranges::find_if(world->objects, [&](const save::model::PlacedObject& o) { return o.owner_ref == pieces[i].platform->id && o.id != pieces[i].platform->id; }) : world->objects.end();
            if (platform == world->objects.end())
            {
                const save::model::PlacedObject* piece_object = object_of(world, pieces[i].scenery);
                if (piece_object == nullptr)
                    continue;
                // Stands where its piece does; its record takes one id, its object the next.
                save::model::PlacedObject o = *piece_object;
                const u64 id = new_object_id(world);
                pieces[i].platform = save::model::TrackPlatform { .id = id, .tile_x = pieces[i].tile_x, .tile_z = pieces[i].tile_z, .height = pieces[i].height, .direction = pieces[i].direction };
                o.id = id + 1;
                o.owner_ref = id;
                o.overlay = platforms;
                o.symbol.clear();
                world->objects.push_back(std::move(o));
                platform = world->objects.end() - 1;
            }
            if (platform->symbol == *name && platform->overlay == platforms && !platform->hidden)
                continue;
            // A new train may bring another platform type.
            platform->overlay = platforms;
            platform->symbol = *name;
            platform->hidden = false;
            changed = true;
        }
        if (changed)
            world->changed.replatformed_rides.push_back(ride.base.id);
    }

    void hide_platform(World* world, const save::model::TrackPiece* piece)
    {
        for (save::model::PlacedObject& o : world->objects)
            if (piece->platform && o.owner_ref == piece->platform->id && o.id != piece->platform->id)
                o.hidden = true;
    }

    std::optional<std::string> ride_track_overlay(const World* world, save::model::RideIndex ride)
    {
        if (ride.value >= world->rides.rides.size() || !world->rides.rides[ride.value].track)
            return std::nullopt;
        for (const save::model::TrackPiece& piece : world->rides.rides[ride.value].track->pieces)
            if (const auto o = std::ranges::find(world->objects, piece.scenery, &save::model::PlacedObject::id); o != world->objects.end() && !o->overlay.empty())
                return o->overlay;
        return std::nullopt;
    }

    units::Money piece_price(const World* world, save::model::RideIndex ride, const rct3::park::track::PieceShape* shape, const save::model::PlacedObject* object)
    {
        const units::Money rate = ride.value < world->track_rules.size() ? world->track_rules[ride.value].height_rate : units::Money { };
        return rct3::park::track::raised_cost(units::Money { shape->record.cost }, rate, object, &world->models, &world->grid);
    }

    units::Money track_cost(const World* world, save::model::RideIndex ride)
    {
        const auto overlay = ride_track_overlay(world, ride);
        const auto c = overlay ? world->track_catalogues.find(*overlay) : world->track_catalogues.end();
        if (c == world->track_catalogues.end())
            return { };
        std::unordered_map<u64, const save::model::PlacedObject*> objects;
        for (const save::model::PlacedObject& o : world->objects)
            objects.emplace(o.id, &o);
        units::Money cost;
        for (const save::model::TrackPiece& piece : world->rides.rides[ride.value].track->pieces)
        {
            const auto shape = rct3::park::track::shape_named(&c->second, piece.symbol);
            const auto object = objects.find(piece.scenery);
            if (shape)
                cost += object != objects.end() ? piece_price(world, ride, &*shape, object->second) : units::Money { shape->record.cost };
        }
        return cost;
    }

    Outcome check(const World* world, const NewTrackedRide* action)
    {
        if (!std::ranges::any_of(world->build_items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::TrackedRide && i.symbol == action->item && i.overlay == action->overlay; }))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const NewTrackedRide* action)
    {
        save::model::Ride& ride = world->rides.rides.emplace_back();
        ride.kind = save::model::RideKind::Tracked;
        ride.base.id = new_object_id(world);
        ride.base.symbol = std::format("{}:trr", action->item);
        ride.base.overlay_path = action->overlay;
        ride.car_colours = action->car_colours;
        // Its kind's name and a number, as the game names a new ride.
        ride.base.name = rct3::park::ride::numbered_name(world->rides.rides, ride.base.symbol);
        // Built closed, as in the game: the player tests it and opens it from its window.
        ride.base.state = save::model::AttractionState::Closed;
        ride.base.flags = save::model::AttractionCommon::kNeverOpened;
        ride.base.build_time = units::Seconds { world->park.time };
        ride.fence_symbol = action->fence;
        ride.fence_overlay = action->fence_overlay;
        ride.fence_colours = action->fence_colours;
        ride.platform_type = action->platform_type;
        ride.platform_style = action->platform_style;
        ride.mode = action->mode;
        ride.options = action->options;
        ride.track.emplace().segments.resize(1);
        world->changed.built_attractions.push_back({ .kind = BuiltAttraction::Kind::TrackedRide, .attraction = ride.base.id, .cost = { } });
    }

    Outcome check(const World* world, const LayTrackPiece* action)
    {
        const auto ride = tracked(world, action->ride);
        const auto cost = ride ? laid_price(world, *ride, &action->laid) : std::nullopt;
        if (!cost || (action->over && !std::ranges::contains(world->rides.rides[ride->value].track->pieces, *action->over, &save::model::TrackPiece::id)))
            return std::unexpected(Refusal::Missing);
        if (rct3::park::track::cut_refused(std::span(&action->laid.object, 1), world->objects, &world->models, world->paths, &world->grid, world->water.bodies))
            return std::unexpected(Refusal::Forbidden);
        if (action->charge == park::Charge::IfAffordable && world->park.cash && *world->park.cash < *cost && *cost > units::Money { })
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = *cost };
    }

    void apply(World* world, const LayTrackPiece* action)
    {
        TrackLaid record { .by = TrackLaid::By::Piece, .ride = action->ride };
        if (lay(world, *tracked(world, action->ride), &action->laid, action, &record))
        {
            world->changed.track_laid.push_back(std::move(record));
            update_platforms(world, *tracked(world, action->ride));
        }
    }

    Outcome check(const World* world, const CompleteTrack* action)
    {
        const auto ride = tracked(world, action->ride);
        if (!ride || action->way.empty())
            return std::unexpected(Refusal::Missing);
        units::Money cost;
        for (const TrackPieceLaid& laid : action->way)
        {
            const auto price = laid_price(world, *ride, &laid);
            if (!price)
                return std::unexpected(Refusal::Missing);
            cost += *price;
        }
        if (way_cut_refused(world, action->way))
            return std::unexpected(Refusal::Forbidden);
        if (world->park.cash && *world->park.cash < cost)
            return std::unexpected(Refusal::CannotAfford);
        return Checked { .cost = cost };
    }

    void apply(World* world, const CompleteTrack* action)
    {
        const save::model::RideIndex ride = *tracked(world, action->ride);
        TrackLaid record { .by = TrackLaid::By::Way, .ride = action->ride };
        const LayTrackPiece piece { .ride = action->ride };
        for (const TrackPieceLaid& laid : action->way)
            if (!lay(world, ride, &laid, &piece, &record))
                break;
        world->changed.track_laid.push_back(std::move(record));
        update_platforms(world, ride);
    }

    Outcome check(const World* world, const LayDesign* action)
    {
        const auto ride = tracked(world, action->ride);
        if (!ride || action->pieces.empty())
            return std::unexpected(Refusal::Missing);
        if (way_cut_refused(world, action->pieces))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const LayDesign* action)
    {
        const save::model::RideIndex index = *tracked(world, action->ride);
        TrackLaid record { .by = TrackLaid::By::Design, .ride = action->ride };
        // Laid in the design's own order, its joined pieces' halves as they come, until one may not be.
        for (const TrackPieceLaid& laid : action->pieces)
        {
            const LayTrackPiece lay_track_piece { .ride = action->ride, .charge = park::Charge::Always };
            if (!lay(world, index, &laid, &lay_track_piece, &record))
                break;
            save::model::TrackPiece& piece = world->rides.rides[index.value].track->pieces.back();
            piece.arm_angles = laid.arm_angles;
            piece.brake_speed = laid.brake_speed > 0 ? std::optional(laid.brake_speed) : std::nullopt;
            piece.holding_time = laid.holding_time;
            piece.speed_class = laid.speed_class; // A booster's speed among them
        }
        save::model::Ride& ride = world->rides.rides[index.value];
        if (ride.track->pieces.size() == action->pieces.size())
        {
            // Its stretches as the design has them, as the two tracks of a ride of two, each closed round.
            if (action->segments)
            {
                save::model::Track& track = *ride.track;
                track.segments = *action->segments;
                for (save::model::TrackSegment& stretch : track.segments)
                    stretch.id = 0;
                for (usize i = 0; i < action->pieces.size(); ++i)
                    track.pieces[i].segment = action->pieces[i].segment;
                record.closed = !std::exchange(track.circuit, action->circuit) && track.circuit && !(index.value < world->track_rules.size() && world->track_rules[index.value].pool_ride);
                if (const auto c = catalogue_of(world, index))
                    swap_patterns(world, index, &*c);
            }
            // It runs as the design was set to run, in the design's colours.
            if (action->settings)
            {
                ride.mode = action->settings->mode;
                ride.options = action->settings->options;
                ride.car_colours = action->settings->car_colours;
                ride.fence_colours = action->settings->fence_colours;
                ride.queue_colours = action->settings->queue_colours;
            }
            // Where the design had them, whatever stands there now, as the game builds a design whole.
            for (const PlaceRideDoor& door : action->doors)
                if (const Outcome placed = check(world, &door); placed || placed.error() != Refusal::Missing)
                    simulation::actions::apply(world, &door);
        }
        // Named and playing as its panel says.
        if (action->name)
            ride.base.name = *action->name;
        ride.music = action->music;
        world->changed.track_laid.push_back(std::move(record));
        update_platforms(world, index);
    }

    Outcome check(const World* world, const RemoveTrackPiece* action)
    {
        const auto ride = tracked(world, action->ride);
        if (!ride || world->rides.rides[ride->value].track->pieces.empty())
            return std::unexpected(Refusal::NothingToDo);
        if (action->piece && !std::ranges::contains(world->rides.rides[ride->value].track->pieces, *action->piece, &save::model::TrackPiece::id))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const RemoveTrackPiece* action)
    {
        const save::model::RideIndex index = *tracked(world, action->ride);
        save::model::Ride& ride = world->rides.rides[index.value];
        save::model::Track& track = *ride.track;
        TrackLaid record { .by = TrackLaid::By::Removed, .ride = action->ride };
        // A stretch begun but not yet laid is given up instead.
        if (track.pieces.empty() || (!track.segments.empty() && track.segments.back().piece_count == 0))
        {
            track.segments.pop_back();
            world->changed.track_laid.push_back(std::move(record));
            return;
        }
        const auto c = catalogue_of(world, index);
        save::model::TrackPiece last;
        if (action->piece)
        {
            const auto at = std::ranges::find(track.pieces, *action->piece, &save::model::TrackPiece::id);
            last = rct3::park::track::take_out_piece(&track, static_cast<usize>(at - track.pieces.begin()));
            record.over = true;
        }
        else
        {
            // Built backwards, the first piece is the one laid last.
            const bool front = action->backward && track.pieces.size() > 1;
            last = front ? track.pieces.front() : track.pieces.back();
            track.pieces.erase(front ? track.pieces.begin() : track.pieces.end() - 1);
            track.circuit = false;
            if (!track.segments.empty() && track.segments.back().piece_count > 0)
                --track.segments.back().piece_count;
            // A stretch emptied gives way to the one before, open at its end again.
            if (track.segments.size() > 1 && track.segments.back().piece_count == 0)
                track.segments.pop_back();
            if (!track.segments.empty())
                track.segments.back().closed = false;
        }
        if (save::model::PlacedObject* object = object_of(world, last.scenery))
        {
            // What it cost comes back, as pulling the whole ride down would give, and the ride costs that much less to run.
            if (const auto shape = c ? rct3::park::track::shape_named(&*c, last.symbol) : std::nullopt)
            {
                const units::Money cost = piece_price(world, index, &*shape, object);
                add_running_cost(world, index, -cost);
                record.back = rct3::park::demolish_refund(cost, (ride.base.flags & save::model::AttractionCommon::kNeverOpened) == 0);
                (void)park::book(&world->park, &world->model.finance, &world->ledger_month, -record.back, park::LedgerLine::RideConstruction, park::Charge::IfAffordable);
                record.at = rct3::park::track::start_of(object, &*shape, last.reversed, &world->grid).position;
            }
            // Its tunnel closes; the ground it cut stays cut.
            record.reground = !rct3::park::track::buried_hollows(std::span(object, 1), &world->models, &world->grid).empty();
            object->hidden = true;
            record.objects.push_back(object->id);
        }
        hide_platform(world, &last);
        if (c)
            swap_patterns(world, index, &*c);
        world->changed.track_laid.push_back(std::move(record));
        update_platforms(world, index);
    }

    Outcome check(const World* world, NewTrackStretch action)
    {
        if (!tracked(world, action.ride))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, NewTrackStretch action)
    {
        // shortcut: cars run the stretches as one course, jumping between them, upgrade when the course follows
        // each stretch on its own.
        save::model::Track& track = *world->rides.rides[tracked(world, action.ride)->value].track;
        track.segments.push_back({ .first_piece = track.pieces.size() });
    }

    namespace
    {
        /// The stretch of `track` other than its last that `piece` ends, open there.
        std::optional<usize> stretch_ended_by(const save::model::Track* track, save::model::ObjectId piece)
        {
            for (usize s = 0; s + 1 < track->segments.size(); ++s)
            {
                const save::model::TrackSegment& stretch = track->segments[s];
                const usize last = stretch.first_piece + stretch.piece_count - 1;
                if (!stretch.closed && stretch.piece_count > 0 && last < track->pieces.size() && track->pieces[last].id == piece)
                    return s;
            }
            return std::nullopt;
        }
    } // namespace

    Outcome check(const World* world, BuildOnTrackEnd action)
    {
        const auto ride = tracked(world, action.ride);
        if (!ride)
            return std::unexpected(Refusal::Missing);
        if (!stretch_ended_by(&*world->rides.rides[ride->value].track, action.piece))
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, BuildOnTrackEnd action)
    {
        save::model::Track& track = *world->rides.rides[tracked(world, action.ride)->value].track;
        rct3::park::track::make_last(&track, *stretch_ended_by(&track, action.piece)); // Checked by check()
        world->changed.track_changed.push_back(action.ride);
    }

    Outcome check(const World* world, const SetArmAngles* action)
    {
        const auto ride = tracked(world, action->ride);
        if (!ride || !std::ranges::contains(world->rides.rides[ride->value].track->pieces, action->piece, &save::model::TrackPiece::id))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, const SetArmAngles* action)
    {
        auto& pieces = world->rides.rides[tracked(world, action->ride)->value].track->pieces;
        std::ranges::find(pieces, action->piece, &save::model::TrackPiece::id)->arm_angles = action->angles;
        world->changed.track_changed.push_back(action->ride);
    }

    Outcome check(const World* world, SetTrackSplit action)
    {
        const auto ride = tracked(world, action.ride);
        if (!ride || !catalogue_of(world, *ride))
            return std::unexpected(Refusal::Missing);
        if (action.state == rct3::park::track::SplitState::None)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, SetTrackSplit action)
    {
        const save::model::RideIndex index = *tracked(world, action.ride);
        const auto catalogue = catalogue_of(world, index); // Checked by check()
        const rct3::park::track::PieceCatalogue& c = *catalogue;
        save::model::Track& track = *world->rides.rides[index.value].track;
        for (usize s = track.segments.size(); s-- > 0;)
        {
            const save::model::TrackSegment& stretch = track.segments[s];
            const auto end = stretch.closed || stretch.piece_count == 0 ? std::nullopt : rct3::park::track::shape_named(&c, track.pieces.at(stretch.first_piece + stretch.piece_count - 1).symbol);
            if (end && end->record.side == rct3::park::track::split_side(action.state))
            {
                if (s + 1 != track.segments.size())
                {
                    rct3::park::track::make_last(&track, s);
                    world->changed.track_changed.push_back(action.ride);
                }
                return;
            }
        }
    }

} // namespace rct3::simulation::actions
