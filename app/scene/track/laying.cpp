// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/track/laying.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "ovl/tracked_ride.hpp"
#include "park/demolish_refund.hpp"
#include "park/design_placement.hpp"
#include "park/flexi_colours.hpp"
#include "park/object/models.hpp"
#include "park/object/placement.hpp"
#include "park/pools/pools.hpp"
#include "park/ride/placement.hpp"
#include "park/support/columns.hpp"
#include "park/track/completion.hpp"
#include "park/track/edit.hpp"
#include "park/track/ground.hpp"
#include "park/track/rules.hpp"
#include "park/track/split.hpp"
#include "park/water/fill.hpp"
#include "profiling/profiler.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/ghosts.hpp"
#include "scene/objects.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/supports.hpp"
#include "scene/park/view.hpp"
#include "scene/ride_placing.hpp"
#include "scene/track/trains.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/components.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/info/panel.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <span>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::scene::track
{

    const rct3::park::track::PieceCatalogue* catalogue(const TrackBuilding* b)
    {
        // Through at(): clang-tidy's analyzer takes an iterator's element address for one that may be null.
        return b->catalogues.contains(b->overlay) ? &b->catalogues.at(b->overlay) : nullptr;
    }

    std::optional<const rct3::park::track::PieceCatalogue&> load_catalogue(TrackBuilding* b, const std::string* overlay, const ui::InterfaceAssets* assets)
    {
        if (const auto found = b->catalogues.find(*overlay); found != b->catalogues.end())
            return found->second;
        const auto file = assets->install ? assets->install->find(std::format("{}.common.ovl", slashes(*overlay))) : std::nullopt;
        if (!file)
            return std::nullopt;
        auto loaded = rct3::park::track::load_piece_catalogue(&*file, *overlay);
        if (!loaded)
        {
            logging::logger("park").warning("track pieces of {}: {}", *overlay, loaded.error());
            return std::nullopt;
        }
        return b->catalogues.emplace(*overlay, std::move(*loaded)).first->second;
    }

    std::unordered_map<u64, save::model::PlacedObjectIndex> object_indices(const park::ParkScene* scene)
    {
        std::unordered_map<u64, save::model::PlacedObjectIndex> out;
        for (usize i = 0; i < scene->objects.size(); ++i)
            out.emplace(scene->objects[i].id, save::model::PlacedObjectIndex { i });
        return out;
    }

    bool opening(const save::model::Ride* ride)
    {
        return ride->track && (ride->track->pieces.empty() || (!ride->track->segments.empty() && ride->track->segments.back().piece_count == 0));
    }

    namespace
    {

        /// The first piece of the stretch being built, where laying round to it closes it.
        const save::model::TrackPiece& stretch_start(const save::model::Track* track)
        {
            return track->pieces.at(track->segments.empty() ? 0 : track->segments.back().first_piece);
        }

    } // namespace

    std::optional<rct3::park::track::TrackTip> track_tip(const park::ParkScene* scene, const TrackBuilding* b)
    {
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        if (c == nullptr || !b->ride)
            return std::nullopt;
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        if (!ride.track || ride.track->pieces.empty() || ride.track->circuit)
            return std::nullopt;
        const save::model::TrackPiece& last = ride.track->pieces.back();
        const auto objects = object_indices(scene);
        const auto object = objects.find(last.scenery);
        auto shape = rct3::park::track::shape_named(c, last.symbol);
        if (object == objects.end() || !shape)
            return std::nullopt;
        return rct3::park::track::tip_of(&scene->objects[object->second.value], &*shape, last.reversed, &scene->grid);
    }

    std::vector<glm::vec3> track_end_points(const park::ParkScene* scene, const TrackBuilding* b)
    {
        std::vector<glm::vec3> points;
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        if (c == nullptr || !b->ride || !scene->rides.rides.at(b->ride->value).track)
            return points;
        const auto both = [&](const save::model::PlacedObject& object, const rct3::park::track::PieceShape& shape, bool reversed) {
            points.push_back(rct3::park::track::start_of(&object, &shape, reversed, &scene->grid).position);
            points.push_back(rct3::park::track::tip_of(&object, &shape, reversed, &scene->grid).position);
        };
        const auto objects = object_indices(scene);
        for (const save::model::TrackPiece& p : scene->rides.rides.at(b->ride->value).track->pieces)
        {
            const auto object = objects.find(p.scenery);
            const auto shape = rct3::park::track::shape_named(c, p.symbol);
            if (object != objects.end() && shape)
                both(scene->objects[object->second.value], *shape, p.reversed);
        }
        if (b->ghost && b->picked)
            both(b->ghost->object, c->pieces[b->picked->index], b->picked->reversed);
        return points;
    }

    namespace
    {

        /// The catalogue's piece the ride's track ends with, laid as it is.
        std::optional<rct3::park::track::LaidPiece> last_piece(const save::model::RideModel* rides, const TrackBuilding* b)
        {
            const rct3::park::track::PieceCatalogue* c = catalogue(b);
            const save::model::Ride& ride = rides->rides.at(b->ride->value);
            if (c == nullptr || !ride.track || ride.track->pieces.empty())
                return std::nullopt;
            const save::model::TrackPiece& last = ride.track->pieces.back();
            const auto shape = rct3::park::track::shape_named(c, last.symbol);
            if (!shape)
                return std::nullopt;
            return rct3::park::track::LaidPiece { static_cast<usize>(&*shape - c->pieces.data()), last.reversed };
        }

        /// The colours a new track starts in, as its kind's file sets them.
        save::model::RideColours starting_colours(const std::vector<rct3::park::track::TrackRules>* track_rules, const TrackBuilding* b)
        {
            const rct3::park::track::PieceCatalogue* c = catalogue(b);
            const rct3::park::track::TrackRules rules = b->ride->value < track_rules->size() ? (*track_rules)[b->ride->value] : rct3::park::track::TrackRules { };
            return c != nullptr ? rct3::park::track::starting_colours(&rules, c->pieces) : save::model::RideColours { };
        }

    } // namespace

    save::model::RideColours next_colours(const park::ParkScene* scene, const TrackBuilding* b)
    {
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        return b->colours.value_or(ride.track && !ride.track->pieces.empty() ? ride.track->pieces.back().colours : starting_colours(&scene->track_rules, b));
    }

    std::optional<std::span<const std::string>> platform_names(TrackBuilding* b, std::string_view overlay, const config::game::GameInstall* install)
    {
        if (overlay.empty())
            return std::nullopt;
        auto found = b->platform_names.find(overlay);
        if (found == b->platform_names.end())
        {
            const auto file = install->find(std::format("{}.common.ovl", overlay));
            if (!file)
                return std::nullopt;
            const auto loaded = ovl::Overlay::load(&*file);
            if (!loaded)
                return std::nullopt;
            // By name in any case: types are not spelt as their pieces.
            std::vector<std::string> names;
            for (const auto part : { core::maybe(&loaded->common()), loaded->unique() })
                for (const auto& symbol : part ? part->symbols : std::vector<ovl::Symbol> { })
                    if (const ovl::SymbolName n = ovl::split_symbol_name(symbol.name); n.tag == "sid")
                        names.emplace_back(n.name);
            found = b->platform_names.emplace(overlay, std::move(names)).first;
        }
        return found->second;
    }

    std::optional<Platforms> ride_platforms(TrackBuilding* b, const save::model::Ride* ride, const ui::InterfaceAssets* assets)
    {
        Platforms p { .overlay = simulation::actions::platform_file(ride->platform_style, ride->platform_type), .names = { }, .doors = { } };
        const auto names = assets->install ? platform_names(b, p.overlay, &*assets->install) : std::nullopt;
        if (!names)
            return std::nullopt;
        p.names = *names;
        for (const save::model::Station& s : ride->stations)
            for (const auto& spot : { s.entrance_spot, s.exit_spot })
                if (spot)
                    p.doors.push_back(rct3::park::ride::DoorSpot::of(&*spot));
        return p;
    }

    std::optional<rct3::park::track::LaidPiece> laid_piece(const rct3::park::track::PieceCatalogue* c, const save::model::TrackPiece* piece)
    {
        const auto shape = rct3::park::track::shape_named(c, piece->symbol);
        return shape ? std::optional(rct3::park::track::LaidPiece { static_cast<usize>(&*shape - c->pieces.data()), piece->reversed }) : std::nullopt;
    }

    namespace
    {

        /// A track piece as built: its object, of the scene's, and the catalogue's piece it is.
        struct BuiltPiece
        {
            save::model::PlacedObjectIndex object { };
            rct3::park::track::LaidPiece laid;
        };

        std::optional<BuiltPiece> built_piece(const std::vector<save::model::PlacedObject>* objects, const rct3::park::track::PieceCatalogue* c, const save::model::TrackPiece* piece)
        {
            const auto object = std::ranges::find(*objects, piece->scenery, &save::model::PlacedObject::id);
            const auto laid = laid_piece(c, piece);
            if (object == objects->end() || !laid)
                return std::nullopt;
            return BuiltPiece { save::model::PlacedObjectIndex { static_cast<usize>(object - objects->begin()) }, *laid };
        }

    } // namespace

    void use_split(park::ParkScene* scene, TrackBuilding* b, rct3::park::track::SplitState state)
    {
        b->split = state;
        if (!b->ride)
            return;
        // Asked only where it may be done, so the player is not told of a side with nothing to build on.
        const simulation::actions::SetTrackSplit split { .ride = scene->rides.rides.at(b->ride->value).base.id, .state = state };
        const auto world = park::action_world(scene);
        if (simulation::actions::check(&world, split))
            simulation::actions::ask(&scene->actions, &scene->sim, split);
    }

    std::array<bool, 2> split_closed(const park::ParkScene* scene, const TrackBuilding* b)
    {
        std::array<bool, 2> closed { }, open { };
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        if (c == nullptr || !ride.track)
            return { };
        for (const save::model::TrackSegment& s : ride.track->segments)
        {
            const auto first = s.piece_count == 0 ? std::nullopt : rct3::park::track::shape_named(c, ride.track->pieces.at(s.first_piece).symbol);
            if (first && (first->record.side == 1 || first->record.side == 2))
                (s.closed ? closed : open).at(first->record.side - 1) = true;
        }
        return { closed[0] && !open[0], closed[1] && !open[1] };
    }

    save::model::PlacedObject moved_door(save::model::PlacedObject o, const save::model::TrackPiece* from, const save::model::TrackPiece* to)
    {
        const i32 turns = (to->direction - from->direction + 4) % 4;
        i32 across = o.col - from->tile_x;
        i32 along = o.row - from->tile_z;
        for (i32 t = 0; t < turns; ++t)
            std::tie(across, along) = std::pair { along, -across };
        o.col = to->tile_x + across;
        o.row = to->tile_z + along;
        o.rotation = (o.rotation + turns) % 4;
        o.base_height = o.base_height.value_or(0) - from->height + to->height;
        o.force_absolute_height = true;
        return o;
    }

    std::optional<rct3::park::track::PiecePlacement> design_piece(const rct3::park::track::PieceCatalogue* c, std::span<const save::model::TrackPiece> design, usize i, const save::model::PlacedObject* to, const save::model::TerrainGrid* grid)
    {
        const auto first = rct3::park::track::shape_named(c, design.front().symbol);
        const auto shape = rct3::park::track::shape_named(c, design[i].symbol);
        if (!first || !shape)
            return std::nullopt;
        const auto saved = [](const save::model::TrackPiece& p) { return save::model::PlacedObject { .col = p.tile_x, .row = p.tile_z, .base_height = p.height, .rotation = p.direction, .force_absolute_height = true }; };
        const auto placed_object = saved(design.front());
        rct3::park::track::PiecePlacement placed { .object = rct3::park::object::moved_with(saved(design[i]), shape->record.squares, &placed_object, first->record.squares, to) };
        placed.object.symbol = shape->record.item;
        placed.object.overlay = to->overlay;
        placed.next = rct3::park::track::tip_of(&placed.object, &*shape, design[i].reversed, grid);
        return placed;
    }

    namespace
    {

        /// Whether `o`, a piece of the ride being built, goes only on water and has dry land under it. Pieces of
        /// other rides may run under water, as rides that splash through it need.
        bool off_water(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets, save::model::PlacedObject o)
        {
            o.overlay = b->overlay;
            if (!load_object_model(scene, &b->models, assets, &o))
                return false;
            const auto model = scene->models.find(rct3::park::object::model_ref(&o));
            if (model == scene->models.end() || !model->second.water_only)
                return false;
            const rct3::park::support::SupportFootprint shape { .x_squares = model->second.squares[0], .z_squares = model->second.squares[1] };
            return !std::ranges::all_of(rct3::park::support::footprint_tiles(&o, &shape), [&](const auto& t) { return rct3::park::water::holds_water(scene->footpaths.water.bodies, { t.col, t.row }); });
        }

        /// The room the park's solid items take, but the pieces a piece `b` builds would join: the track's ends, or
        /// the piece built over and those either side of it. Joined pieces may share a tile, as diagonals do.
        /// shortcut: the track's far end is left out even where the new piece does not join it, so a piece may cross
        /// it; leave it in once a piece's ends tell which pieces it meets.
        rct3::park::path::SolidTiles taken_room(const park::ParkScene* scene, const TrackBuilding* b)
        {
            const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
            if (!ride.track || ride.track->pieces.empty())
                return rct3::park::path::solid_tiles(scene->objects, &scene->models, &scene->grid);
            const auto& pieces = ride.track->pieces;
            std::vector<u64> joined { pieces.front().scenery, pieces.back().scenery };
            if (b->selected)
            {
                joined.push_back(pieces.at(*b->selected).scenery);
                if (const auto around = rct3::park::track::piece_neighbours(&*ride.track, *b->selected))
                    joined.insert(joined.end(), { pieces[around->before].scenery, pieces[around->after].scenery });
            }
            std::vector<save::model::PlacedObject> others;
            std::ranges::copy_if(scene->objects, std::back_inserter(others), [&](const save::model::PlacedObject& o) { return !std::ranges::contains(joined, o.id); });
            return rct3::park::path::solid_tiles(others, &scene->models, &scene->grid);
        }

        /// Whether the ground `pieces` (their models loaded) would cut may not be cut.
        bool cut_refused(const park::ParkScene* scene, std::span<const save::model::PlacedObject> pieces)
        {
            const std::vector<rct3::park::ground::GroundCut> cuts = rct3::park::track::ground_cuts(pieces, &scene->models, &scene->grid, false).footprint;
            if (cuts.empty())
                return false;
            const rct3::park::ground::GroundHolds holds = rct3::park::ground::ground_holds(scene->objects, &scene->models, scene->footpaths.paths, &scene->grid);
            return rct3::park::ground::cuts_refused(cuts, &scene->grid, &holds, scene->footpaths.water.bodies);
        }

        /// Whether piece `o` (its model loaded) stands higher over the ground than its ride's kind lets track stand,
        /// unless a cheat lifts the limit.
        bool too_high(const park::ParkScene* scene, const rct3::park::track::TrackRules* rules, const save::model::PlacedObject* o)
        {
            return rules->most_height && !scene->sim.cheats.any_height && rct3::park::track::over_height_limit(o, *rules->most_height, &scene->models, &scene->grid);
        }

    } // namespace

    bool clashes(const park::ParkScene* scene, const rct3::park::path::SolidTiles* taken, const save::model::PlacedObject* o)
    {
        return rct3::park::path::first_refused(std::span(o, 1), &scene->models, taken, scene->footpaths.paths, &scene->grid).has_value() || cut_refused(scene, std::span(o, 1));
    }

    void refresh(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets)
    {
        const profiling::Scope zone("Ghost");
        b->test.reset(); // A test runs the track as it was
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        b->candidates.clear();
        b->picked.reset();
        b->ghost.reset();
        b->ghost_mesh = { };
        b->off_water = false;
        b->clashes = false;
        b->unowned = false;
        b->in_ground = false;
        b->too_high = false;
        b->ghost_doors = 0;
        b->ghost_platform.clear();
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        const bool starting = opening(&ride);
        b->backward = false;
        const rct3::park::track::TrackRules rules = b->ride->value < scene->track_rules.size() ? scene->track_rules[b->ride->value] : rct3::park::track::TrackRules { };
        if (!starting)
            b->tip = track_tip(scene, b);
        // Over a piece picked between two others, what fits both, laid on from the end of the one before.
        std::optional<std::vector<rct3::park::track::LaidPiece>> between;
        if (const auto around = b->selected && c != nullptr && !starting ? rct3::park::track::piece_neighbours(&*ride.track, *b->selected) : std::nullopt)
        {
            // NOLINTNEXTLINE(clang-analyzer-core.NonNullParamChecker): `c` is checked in the condition above; the analyzer loses track of it
            const auto before = built_piece(&scene->objects, c, &ride.track->pieces[around->before]);
            const auto after = built_piece(&scene->objects, c, &ride.track->pieces[around->after]);
            b->tip.reset();
            if (before && after)
            {
                b->tip = rct3::park::track::tip_of(&scene->objects[before->object.value], &c->pieces[before->laid.index], before->laid.reversed, &scene->grid);
                const rct3::park::track::TrackTip goal = rct3::park::track::start_of(&scene->objects[after->object.value], &c->pieces[after->laid.index], after->laid.reversed, &scene->grid);
                between = rct3::park::track::pieces_between(c->pieces, &*b->tip, before->laid, &goal, after->laid, &scene->grid);
            }
        }
        else
            b->selected.reset();
        if (c == nullptr || (starting ? !b->aim : !b->tip) || (!starting && rules.one_piece))
            return;
        b->candidates = between ? std::move(*between) : starting ? rct3::park::track::starting_pieces(c->pieces) : rct3::park::track::pieces_after(c->pieces, b->tip->end, last_piece(&scene->rides, b));
        // A ride built back from its station goes on from where its first piece starts: pieces laid backwards
        // from there, then kept in the track's own direction.
        // shortcut: the way follows the ride's file, never the player, upgrade with a forward and backward button.
        if (!starting && rules.builds_back && !b->selected)
        {
            b->candidates.clear();
            b->backward = true;
            const save::model::TrackPiece& first = ride.track->pieces.front();
            const auto objects = object_indices(scene);
            const auto object = objects.find(first.scenery);
            const auto shape = rct3::park::track::shape_named(c, first.symbol);
            if (object != objects.end() && shape)
            {
                // The first piece laid backwards, and its far end.
                const rct3::park::track::LaidPiece turned { static_cast<usize>(&*shape - c->pieces.data()), !first.reversed };
                b->tip = rct3::park::track::tip_of(&scene->objects[object->second.value], &*shape, turned.reversed, &scene->grid);
                b->candidates = rct3::park::track::pieces_after(c->pieces, b->tip->end, turned);
            }
        }
        // Only the pieces its kind lists, not others of the same track overlay.
        std::erase_if(b->candidates, [&](const rct3::park::track::LaidPiece& l) { return !rct3::park::track::lists_piece(&rules, c->pieces[l.index].record.name); });
        // Only pieces that can be laid there, so a piece offered one way round is not hidden by the other.
        if (!starting)
            std::erase_if(b->candidates, [&](const rct3::park::track::LaidPiece& l) { return !rct3::park::track::place_after(&*b->tip, &c->pieces[l.index], l.reversed, &scene->grid); });
        // Of side by side tracks, only joined pieces or only pieces alone, as the split button says.
        if (b->split != rct3::park::track::SplitState::None)
            std::erase_if(b->candidates, [&](const rct3::park::track::LaidPiece& l) {
                const rct3::park::track::PieceRecord& r = c->pieces[l.index].record;
                return rct3::park::track::split_joined(b->split) == r.partner.empty() || (starting && r.side != rct3::park::track::split_side(b->split));
            });
        // A track being begun starts on its station, as the panel picks the station before the player picks.
        if (std::exchange(b->station_first, false) && starting)
            b->choice = rct3::park::track::opening_choice(c->pieces, b->candidates);
        b->choice = rct3::park::track::settle_choice(c->pieces, b->candidates, b->choice);
        b->picked = rct3::park::track::chosen_piece(c->pieces, b->candidates, &b->choice);
        if (starting && !b->design.empty())
        {
            // A design starts with its own first piece, wherever the choice stands.
            const auto first = rct3::park::track::shape_named(c, b->design.front().symbol);
            b->picked = first ? std::optional(rct3::park::track::LaidPiece { static_cast<usize>(&*first - c->pieces.data()), b->design.front().reversed }) : std::nullopt;
        }
        if (!b->picked)
            return;
        const rct3::park::track::PieceShape& shape = c->pieces[b->picked->index];
        if (starting)
        {
            // Laid from where it would start standing on the aimed tile.
            save::model::PlacedObject on;
            on.col = b->aim->col;
            on.row = b->aim->row;
            on.rotation = b->turn.value;
            on.symbol = shape.record.item;
            on.overlay = b->overlay;
            // A piece that goes only on water floats on it, not on the lake's floor.
            const auto surface = rct3::park::water::water_surface(scene->footpaths.water.bodies, *b->aim);
            if (const auto model = load_object_model(scene, &b->models, assets, &on) ? scene->models.find(rct3::park::object::model_ref(&on)) : scene->models.end(); surface && model != scene->models.end() && model->second.water_only)
            {
                on.base_height = *surface;
                on.force_absolute_height = true;
            }
            // Raised with Shift, never under the ground.
            if (b->raised)
            {
                on.base_height = std::max({ *b->raised, on.base_height.value_or(0), rct3::park::ride::ride_site(*b->aim, shape.record.squares, b->turn, &scene->grid).height });
                on.force_absolute_height = true;
            }
            // A design stands with its lowest piece where its first would, as it was built on the ground.
            if (!b->design.empty())
            {
                if (const i32 lift = b->design.front().height - std::ranges::min(b->design, { }, &save::model::TrackPiece::height).height; lift > 0)
                {
                    on.base_height = on.base_height.value_or(rct3::park::ride::ride_site(*b->aim, shape.record.squares, b->turn, &scene->grid).height) + lift;
                    on.force_absolute_height = true;
                }
            }
            b->tip = rct3::park::track::start_of(&on, &shape, b->picked->reversed, &scene->grid);
        }
        b->ghost_cost = units::Money { shape.record.cost };
        b->ghost = rct3::park::track::place_after(&*b->tip, &shape, b->picked->reversed, &scene->grid);
        if (!b->ghost)
            return;
        save::model::PlacedObject& o = b->ghost->object;
        o.overlay = b->overlay;
        const save::model::RideColours paint = next_colours(scene, b);
        o.colours = { paint[0], paint[1], paint[2] };
        if (!load_object_model(scene, &b->models, assets, &o))
            return;
        b->off_water = off_water(scene, b, assets, o);
        // A design shows whole with its doors, and may be laid only whole: any piece or door that may not stand,
        // or a piece that does not follow, refuses all of it.
        std::vector<save::model::PlacedObject> shown { o };
        bool whole = true;
        for (usize i = 1; starting && i < b->design.size(); ++i)
        {
            auto placed = design_piece(c, b->design, i, &o, &scene->grid);
            if (!placed || !load_object_model(scene, &b->models, assets, &placed->object))
            {
                whole = false;
                break;
            }
            b->off_water = b->off_water || off_water(scene, b, assets, placed->object);
            shown.push_back(std::move(placed->object));
        }
        const usize pieces = shown.size();
        if (starting && !b->design.empty() && whole)
        {
            const save::model::TrackPiece to { .tile_x = o.col, .tile_z = o.row, .height = o.base_height.value_or(0), .direction = static_cast<u8>(o.rotation) };
            for (const TrackBuilding::DesignDoor& door : b->design_doors)
            {
                save::model::PlacedObject d = moved_door(door.object, &b->design.front(), &to);
                whole = whole && load_object_model(scene, &b->models, assets, &d);
                shown.push_back(std::move(d));
            }
        }
        b->ghost_doors = shown.size() - pieces;
        // A design's pieces not shown, as it may not stand whole, at their files' prices.
        b->ghost_cost = { };
        for (usize i = 0; i < std::max<usize>(b->design.size(), 1); ++i)
        {
            const auto piece = i == 0 ? std::optional<const rct3::park::track::PieceShape&>(shape) : rct3::park::track::shape_named(c, b->design[i].symbol);
            if (piece)
                b->ghost_cost += i < pieces ? piece_price(scene, *b->ride, &*piece, &shown[i]) : units::Money { piece->record.cost };
        }
        const auto taken = taken_room(scene, b);
        const auto refused = rct3::park::path::first_refused(shown, &scene->models, &taken, scene->footpaths.paths, &scene->grid);
        // shortcut: the ground a ghost would cut is cut only once it is built, upgrade to show the cut under the
        // ghost if pieces into hills are hard to see.
        b->in_ground = whole && !refused && cut_refused(scene, std::span(shown).first(pieces));
        b->too_high = std::ranges::any_of(std::span(shown).first(pieces), [&](const save::model::PlacedObject& p) { return too_high(scene, &rules, &p); });
        b->clashes = !whole || refused.has_value() || b->in_ground || b->too_high;
        b->unowned = refused && refused->unowned;
        b->refusal = rct3::park::DesignRefusal::None;
        b->pool_openings.clear();
        if (starting && !b->design.empty())
        {
            // A design is refused for the first of its reasons, in the order its panel tells them.
            const std::span<const save::model::PlacedObject> laid = std::span(shown).first(pieces);
            const auto ground = [&](const save::model::PlacedObject& p) { return static_cast<f32>(rct3::park::ride::ride_site({ p.col, p.row }, { 1, 1 }, { }, &scene->grid).height); };
            std::vector<f32> grounds;
            std::vector<rct3::park::pools::PoolOpening>& openings = b->pool_openings;
            f32 lowest = std::numeric_limits<f32>::max();
            // A piece whose own height is under the ground passes into it; one on the ground that only dips into
            // it, as a banked piece does, is cut round as a piece built by hand is.
            bool buried = false;
            for (usize i = 0; i < laid.size(); ++i)
            {
                grounds.push_back(ground(laid[i]));
                const f32 base = laid[i].base_height ? static_cast<f32>(*laid[i].base_height) : grounds.back();
                lowest = std::min(lowest, base);
                buried = buried || base < grounds.back();
                if (const auto piece = rct3::park::track::shape_named(c, b->design[i].symbol))
                    std::ranges::copy(rct3::park::piece_pool_openings(&laid[i], &piece->record), std::back_inserter(openings));
            }
            using enum rct3::park::DesignRefusal;
            b->refusal = b->unowned ? NotOwned : whole && (b->too_high || rct3::park::stands_too_high(lowest, grounds)) ? TooHigh : !whole || refused ? Intersects : b->in_ground || (buried && !b->cut_ground) ? IntoGround : !rct3::park::meets_pools(&scene->pools, openings) ? OffPoolEdge : None;
            b->in_ground = b->refusal == IntoGround;
            b->clashes = b->refusal != None;
        }
        // A station piece shows its platform, as it will stand once laid between its neighbours.
        // shortcut: a design's ghost shows none; upgrade by laying its platforms along it the same way.
        const auto kit = has_platform(&shape) && b->design.empty() ? ride_platforms(b, &ride, assets) : std::nullopt;
        if (kit)
        {
            const auto station = [&](usize i) {
                const auto s = rct3::park::track::shape_named(c, ride.track->pieces[i].symbol);
                return ride.track->pieces[i].platform.has_value() || (s && has_platform(&*s));
            };
            const auto around = b->selected ? rct3::park::track::piece_neighbours(&*ride.track, *b->selected) : std::nullopt;
            // Built on from the open end the piece follows the last piece, or goes before the first when the
            // track is built back from it.
            const std::optional<usize> before = around ? std::optional(around->before) : starting ? std::nullopt : std::optional(b->backward ? 0 : ride.track->pieces.size() - 1);
            const std::optional<usize> after = around ? std::optional(around->after) : std::nullopt;
            const rct3::park::ride::PlatformPlace beside { .station_before = before && station(*before), .station_after = after && station(*after), .track_before = before.has_value(), .track_after = after.has_value() };
            const rct3::park::ride::PlatformPlace place = platform_place(&shape, &beside);
            const save::model::TrackPiece laid { .tile_x = o.col, .tile_z = o.row, .height = o.base_height.value_or(0), .direction = static_cast<u8>(o.rotation) };
            if (const auto name = rct3::park::ride::platform_symbol(ride.platform_type, &laid, &place, kit->doors, kit->names))
            {
                save::model::PlacedObject platform = o;
                platform.overlay = kit->overlay;
                platform.symbol = *name;
                if (load_object_model(scene, &b->models, assets, &platform))
                {
                    b->ghost_platform = platform.symbol;
                    shown.push_back(std::move(platform));
                }
            }
        }
        // Ghost track is held up as built track is, its supports ghosts too.
        if (const rct3::park::support::SupportSets* sets = park::support_sets(scene, assets))
        {
            for (save::model::PlacedObject& piece : park::supports_under(scene, shown, sets))
            {
                if (load_object_model(scene, &b->models, assets, &piece))
                    shown.push_back(std::move(piece));
            }
        }
        b->ghost_mesh = rct3::park::object::object_mesh(shown, &scene->models, &scene->grid);
        for (rct3::park::GroundVertex& v : b->ghost_mesh.vertices)
            v.colour *= b->off_water || b->clashes ? kRefusedTint : kGhostTint;
    }

    void track_changed(park::ParkScene* scene, save::model::RideIndex index, const ui::InterfaceAssets* assets)
    {
        const profiling::Scope zone("TrackChanged");
        save::model::Ride& ride = scene->rides.rides.at(index.value);
        const auto overlay = ride_track_overlay(scene, index);
        const auto c = overlay ? load_catalogue(&scene->building, &*overlay, assets) : std::nullopt;
        if (!c || !ride.track)
            return;
        // Pieces its patterns swapped (simulation::actions) take their own models.
        const auto objects = object_indices(scene);
        for (const save::model::TrackPiece& p : ride.track->pieces)
            if (const auto found = objects.find(p.scenery); found != objects.end() && !scene->models.contains(rct3::park::object::model_key(&scene->objects[found->second.value])))
                (void)load_object_model(scene, &scene->building.models, assets, &scene->objects[found->second.value]);
        // shortcut: the simulation keeps running the trains on the course the park loaded with, upgrade when
        // a changed track is taken into the running park.
        if (index.value < scene->courses.size())
            scene->courses[index.value] = rct3::park::track::track_course(&ride, scene->objects, &scene->models, &scene->grid, &scene->fitted, [&](const save::model::TrackPiece& p, const save::model::PlacedObject&) { return rct3::park::track::shape_named(&*c, p.symbol); }, index.value < scene->track_rules.size() ? scene->track_rules[index.value].cars_run : rct3::park::track::CarsRun::OneWay);
        // A safari ride's track turns the fences it crosses into gates.
        if (index.value < scene->track_rules.size() && scene->track_rules[index.value].crosses_enclosures && !scene->enclosures.tiles.empty())
            enclosures_changed(scene, assets);
    }

    void step_on(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets)
    {
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        if (c == nullptr || !b->selected || !ride.track)
            return;
        const auto around = rct3::park::track::piece_neighbours(&*ride.track, *b->selected);
        const usize next = around ? (b->selected_back ? around->before : around->after) : 0;
        // Off the end of a stretch, building goes back to the open end.
        b->selected = around && rct3::park::track::piece_neighbours(&*ride.track, next) ? std::optional(next) : std::nullopt;
        if (const auto laid = b->selected ? laid_piece(c, &ride.track->pieces[next]) : std::nullopt)
            b->choice = rct3::park::track::choice_of(c->pieces, *laid);
        if (!b->selected)
            use_split(scene, b, b->split);
        refresh(scene, b, assets);
    }

    void build(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets, simulation::park::Charge charge)
    {
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        if (c == nullptr || !b->ghost || b->off_water || b->clashes || !b->picked || !ride.track)
            return;
        const auto over = b->selected ? built_piece(&scene->objects, c, &ride.track->pieces.at(*b->selected)) : std::nullopt;
        if (b->selected && !over)
            return;
        if (over && over->laid == *b->picked)
        {
            step_on(scene, b, assets);
            return;
        }
        const rct3::park::track::PieceShape& shape = c->pieces[b->picked->index];
        // A joined piece's other half, laid with it, is read for it.
        if (const auto other = b->split != rct3::park::track::SplitState::None && !shape.record.partner.empty() ? rct3::park::track::shape_named(c, shape.record.partner) : std::nullopt)
        {
            save::model::PlacedObject half = b->ghost->object;
            half.symbol = other->record.item;
            (void)load_object_model(scene, &b->models, assets, &half);
        }
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::LayTrackPiece { .ride = ride.base.id, .laid = laid_now(b, &shape, &b->ghost->object), .over = over ? std::optional(ride.track->pieces[*b->selected].id) : std::nullopt, .backward = b->backward, .split = b->split, .smooth_cuts = b->smooth_cuts, .charge = charge });
    }

    simulation::actions::TrackPieceLaid laid_now(const TrackBuilding* b, const rct3::park::track::PieceShape* shape, const save::model::PlacedObject* object)
    {
        return { .piece = shape->record.name, .reversed = b->picked->reversed, .object = *object, .colours = b->colours, .brake_speed = b->brake_speed, .holding_time = b->holding_time, .car_turn = b->car_turn, .facing = b->facing };
    }

    void show_changed_track(park::ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        simulation::actions::Changed& changed = scene->actions.changed;
        if (changed.track_laid.empty() && changed.track_changed.empty() && changed.replatformed_rides.empty())
            return;
        TrackBuilding& b = scene->building;
        for (const simulation::actions::TrackLaid& laid : changed.track_laid)
        {
            const auto ride = simulation::actions::ride_of(&scene->rides, laid.ride);
            if (!ride)
                continue;
            const save::model::RideIndex index { static_cast<usize>(&*ride - scene->rides.rides.data()) };
            const bool removed = laid.by == simulation::actions::TrackLaid::By::Removed;
            for (const u64 id : laid.objects)
                if (removed)
                    scene->attractions.erase(id);
                else
                    scene->attractions[id] = rct3::park::AttractionRef::of(index);
            if (!removed)
                ++scene->built;
            if (laid.at && laid.cost != units::Money { })
                park::float_money(scene, *laid.at, -laid.cost);
            if (laid.at && laid.back != units::Money { })
                park::float_money(scene, *laid.at, laid.back);
            if (laid.reground)
                scene->footpaths.pavings_stale = true;
            if (laid.by == simulation::actions::TrackLaid::By::Way)
                logging::logger("park").info("track finished with {} pieces", laid.objects.size());
            objects_changed(scene);
            track_changed(scene, index, assets);
            if (laid.closed)
                scene->doors_requested = index;
            // The height Shift gave the first piece goes with it; a track begun again starts on the ground.
            if (!removed && !ride->track->pieces.empty())
            {
                b.raised.reset();
                b.lift.reset();
            }
            if (laid.by == simulation::actions::TrackLaid::By::Design)
                show_design_laid(scene, assets, index, &laid);
            if (b.ride != index)
                continue;
            // A ride that is one building is done once set down: on to its window, where its doors are placed.
            if (laid.by == simulation::actions::TrackLaid::By::Piece && index.value < scene->track_rules.size() && scene->track_rules[index.value].one_piece && !ride->track->pieces.empty())
            {
                scene->info_requested = rct3::park::AttractionRef::of(index);
                close_track_building(scene);
                continue;
            }
            if (laid.over && !removed)
                step_on(scene, &b, assets);
            else
            {
                if (laid.over)
                    use_split(scene, &b, b.split);
                b.tip = track_tip(scene, &b);
                refresh(scene, &b, assets);
            }
        }
        for (const save::model::ObjectId id : changed.track_changed)
            if (const auto ride = simulation::actions::ride_of(&scene->rides, id))
            {
                const save::model::RideIndex index { static_cast<usize>(&*ride - scene->rides.rides.data()) };
                track_changed(scene, index, assets);
                // Its stretches put in another order (SetTrackSplit): building goes on from the open end now last.
                if (b.ride == index)
                {
                    b.tip = track_tip(scene, &b);
                    refresh(scene, &b, assets);
                }
            }
        // Platforms built or changed take their models.
        std::unordered_set<u64> platforms;
        for (const save::model::ObjectId id : changed.replatformed_rides)
            if (const auto ride = simulation::actions::ride_of(&scene->rides, id); ride && ride->track)
                for (const save::model::TrackPiece& piece : ride->track->pieces)
                    if (piece.platform)
                        platforms.insert(piece.platform->id);
        for (save::model::PlacedObject& o : platforms.empty() ? std::span<save::model::PlacedObject> { } : std::span(scene->objects))
            if (platforms.contains(o.owner_ref) && o.id != o.owner_ref && !o.hidden && !scene->models.contains(rct3::park::object::model_key(&o)))
                (void)load_object_model(scene, &scene->building.models, assets, &o);
        if (!platforms.empty())
            objects_changed(scene);
        changed.track_laid.clear();
        changed.track_changed.clear();
        changed.replatformed_rides.clear();
    }

    void show_way(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets, std::span<const rct3::park::track::LaidPlacement> way)
    {
        std::vector<save::model::PlacedObject> shown;
        for (const rct3::park::track::LaidPlacement& p : way)
        {
            save::model::PlacedObject o = p.object;
            o.overlay = b->overlay;
            if (load_object_model(scene, &b->models, assets, &o))
                shown.push_back(std::move(o));
        }
        b->ghost_mesh = rct3::park::object::object_mesh(shown, &scene->models, &scene->grid);
        for (rct3::park::GroundVertex& v : b->ghost_mesh.vertices)
            v.colour *= kGhostTint;
    }

    void complete(park::ParkScene* scene, TrackBuilding* b, const ui::InterfaceAssets* assets)
    {
        const rct3::park::track::PieceCatalogue* c = catalogue(b);
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        const auto last = last_piece(&scene->rides, b);
        if (b->completing)
        {
            b->completing.reset();
            return;
        }
        if (c == nullptr || !b->tip || !last || !ride.track || b->backward || b->selected)
            return;
        if (b->proposed.empty())
        {
            const save::model::TrackPiece& first = stretch_start(&*ride.track);
            const auto objects = object_indices(scene);
            const auto object = objects.find(first.scenery);
            const auto shape = rct3::park::track::shape_named(c, first.symbol);
            if (object == objects.end() || !shape)
                return;
            const rct3::park::track::LaidPiece start { static_cast<usize>(&*shape - c->pieces.data()), first.reversed };
            // shortcut: the way found may cross itself, as only what stands already is in its way; keep the pieces
            // laid in thought in its way too if a found way does.
            const rct3::park::track::TrackRules rules = b->ride->value < scene->track_rules.size() ? scene->track_rules[b->ride->value] : rct3::park::track::TrackRules { };
            const auto start_tip = rct3::park::track::start_of(&scene->objects[object->second.value], &*shape, first.reversed, &scene->grid);
            b->completing = rct3::park::track::start_completion(c->pieces, &*b->tip, *last, &start_tip, start, &scene->grid, [scene, b, assets, c, rules, taken = taken_room(scene, b)](save::model::PlacedObject o) {
                o.overlay = b->overlay;
                const bool listed = std::ranges::any_of(c->pieces, [&](const rct3::park::track::PieceShape& p) { return p.record.item == o.symbol && rct3::park::track::lists_piece(&rules, p.record.name); });
                return listed && !off_water(scene, b, assets, o) && !clashes(scene, &taken, &o) && !too_high(scene, &rules, &o);
            });
            return;
        }
        const std::vector<rct3::park::track::LaidPlacement> way = std::exchange(b->proposed, { });
        units::Money cost;
        simulation::actions::CompleteTrack complete { .ride = ride.base.id, .way = { } };
        for (const rct3::park::track::LaidPlacement& p : way)
        {
            save::model::PlacedObject o = p.object;
            o.overlay = b->overlay;
            if (!load_object_model(scene, &b->models, assets, &o))
                break;
            cost += piece_price(scene, *b->ride, &c->pieces[p.piece.index], &o);
            b->picked = p.piece;
            complete.way.push_back(laid_now(b, &c->pieces[p.piece.index], &o));
        }
        if (scene->park.cash && *scene->park.cash < cost)
        {
            b->complaint = "RideAutoCompleteNotEnoughCash";
            return;
        }
        simulation::actions::ask(&scene->actions, &scene->sim, std::move(complete));
    }

    void demolish(park::ParkScene* scene, TrackBuilding* b, [[maybe_unused]] const ui::InterfaceAssets* assets)
    {
        const save::model::Ride& ride = scene->rides.rides.at(b->ride->value);
        if (!ride.track || ride.track->pieces.empty())
            return;
        // The piece taken mid-track is the next to build in its place.
        const std::optional<save::model::ObjectId> piece = !opening(&ride) && b->selected ? std::optional(ride.track->pieces.at(*b->selected).id) : std::nullopt;
        if (const rct3::park::track::PieceCatalogue* c = catalogue(b); piece && c != nullptr)
            if (const auto laid = laid_piece(c, &ride.track->pieces.at(*b->selected)))
                b->choice = rct3::park::track::choice_of(c->pieces, *laid);
        if (piece)
            b->selected.reset();
        simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::RemoveTrackPiece { .ride = ride.base.id, .piece = piece, .backward = b->backward });
    }

} // namespace rct3::scene::track
