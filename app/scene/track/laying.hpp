// SPDX-License-Identifier: GPL-3.0-or-later
//
// Laying a tracked ride's track (scene/track/building.hpp): the pieces of its overlay, what fits the open end and
// the ghost of the piece picked, and building, completing and demolishing pieces, with the platforms beside its
// stations and the running cost each piece adds. The construction panel and the clicks on the park act through
// these.
#pragma once

#include "core/types.hpp"
#include "park/path/clearance.hpp"
#include "park/ride/placement.hpp"
#include "park/track/pieces.hpp"
#include "park/track/split.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "scene/track/building.hpp"
#include "simulation/actions/track.hpp"
#include "simulation/park/finance.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace rct3::scene::track
{

    using simulation::actions::kHoldingRole;

    const rct3::park::track::PieceCatalogue* catalogue(const TrackBuilding& b);

    /// The pieces of the track overlay `overlay`, read once.
    std::optional<const rct3::park::track::PieceCatalogue&> load_catalogue(TrackBuilding& b, const std::string& overlay, const ui::InterfaceAssets& assets);

    /// Of the scene's objects by id.
    std::unordered_map<u64, save::model::PlacedObjectIndex> object_indices(const park::ParkScene& scene);

    /// Whether the ride's track waits for the first piece of a stretch: it has none yet, or a new one was begun.
    bool opening(const save::model::Ride& ride);

    /// The open end of the ride's track: past its last piece, unless the track closes on itself.
    std::optional<rct3::park::track::TrackTip> track_tip(const park::ParkScene& scene, const TrackBuilding& b);

    /// Where the ride's built pieces start and end, in track order, and the picked piece's ghost after them; a
    /// piece's end and the next piece's start come twice.
    std::vector<glm::vec3> track_end_points(const park::ParkScene& scene, const TrackBuilding& b);

    /// The colours the next piece is built in: as painted, else as the last piece, else as a new track starts.
    save::model::RideColours next_colours(const park::ParkScene& scene, const TrackBuilding& b);

    using simulation::actions::has_platform;
    using simulation::actions::platform_place;

    /// What the ride's station pieces take their platforms from: its platform type's file as a park names it,
    /// the platform pieces in it, and its doors. Nothing when it has no platform type, or its file is missing.
    struct Platforms
    {
        std::string overlay;
        std::span<const std::string> names;
        std::vector<rct3::park::ride::DoorSpot> doors;
    };

    std::optional<Platforms> ride_platforms(TrackBuilding& b, const save::model::Ride& ride, const ui::InterfaceAssets& assets);

    /// The platform pieces of the platform type's file `overlay`, as a park names it, read once and kept for the
    /// park's actions; none when it is not found.
    std::optional<std::span<const std::string>> platform_names(TrackBuilding& b, const std::string& overlay, const config::game::GameInstall& install);

    /// The catalogue's piece a track piece is, laid as it is.
    std::optional<rct3::park::track::LaidPiece> laid_piece(const rct3::park::track::PieceCatalogue& c, const save::model::TrackPiece& piece);

    /// Builds on in `state`, at the open end of its track: the last stretch of that track still open is made the
    /// track's last as the park's actions apply (SetTrackSplit).
    void use_split(park::ParkScene& scene, TrackBuilding& b, rct3::park::track::SplitState state);

    /// Of the left and the right track of a ride of two, whether it is closed: none of its stretches is open.
    std::array<bool, 2> split_closed(const park::ParkScene& scene, const TrackBuilding& b);

    /// A design's door `o`, moved and turned as the design's first piece `from` is to stand as `to`.
    save::model::PlacedObject moved_door(save::model::PlacedObject o, const save::model::TrackPiece& from, const save::model::TrackPiece& to);

    /// Where piece `i` of `design` goes when the design is moved and turned as its first piece is to stand as
    /// `to`, as it was saved rather than on after the piece before: some pieces' ends do not quite meet their
    /// neighbours' as their shapes are read. Nothing when the catalogue has no such piece.
    std::optional<rct3::park::track::PiecePlacement> design_piece(const rct3::park::track::PieceCatalogue& c, std::span<const save::model::TrackPiece> design, usize i, const save::model::PlacedObject& to, const save::model::TerrainGrid& grid);

    /// Whether `o`, its model loaded, may not stand: it would take room `taken` or a path takes, stand off
    /// land the park owns, or cut ground that may not be cut.
    bool clashes(const park::ParkScene& scene, const rct3::park::path::SolidTiles& taken, const save::model::PlacedObject& o);

    /// Recomputes what fits the open end, the piece picked and its ghost.
    void refresh(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets);

    /// After the ride kept at `index`'s track changed: the models of pieces its patterns swapped read, its
    /// course measured again, the fences it crosses made gates and its platforms built again.
    void track_changed(park::ParkScene& scene, save::model::RideIndex index, const ui::InterfaceAssets& assets);

    /// Picks the piece after the one picked mid-track (before it, picked from its start), or the open end off the
    /// end of a stretch.
    void step_on(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets);

    /// The picked piece of `shape` as it would be laid standing as `object`, set as the panel sets it.
    [[nodiscard]] simulation::actions::TrackPieceLaid laid_now(const TrackBuilding& b, const rct3::park::track::PieceShape& shape, const save::model::PlacedObject& object);

    /// Draws again what the actions applied laid or took away (simulation::actions::Changed): what it cost
    /// floats up, the course and platforms follow, and the panel picks on from it; and empties those lists.
    void show_changed_track(park::ParkScene& scene, const ui::InterfaceAssets& assets);

    /// Asks for the ghost to be laid on the ride's track, paid for as `charge` says. Over a piece picked
    /// mid-track, the ghost takes its place, unless it is the same piece, which is left as it stands; either way
    /// the next piece along is picked.
    void build(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets, simulation::park::Charge charge = simulation::park::Charge::IfAffordable);

    /// Shows `way` as the ghost, the pieces it lays.
    void show_way(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets, std::span<const rct3::park::track::LaidPlacement> way);

    /// A click on auto-complete: starts looking for a way round to the station, stops looking while it looks,
    /// and lays the way found, paid for if the park has the money.
    void complete(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets);

    /// Takes the last piece laid out of the park and off the ride's track, which opens a closed circuit. A piece
    /// picked mid-track is taken out instead, leaving a gap that building goes on into from the piece before
    /// it, the same piece picked.
    void demolish(park::ParkScene& scene, TrackBuilding& b, const ui::InterfaceAssets& assets);

} // namespace rct3::scene::track
