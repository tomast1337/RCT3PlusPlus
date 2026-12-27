// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions that build a tracked ride: the ride begun, a piece of its track laid or taken away, a way laid to close it
// or a saved design laid whole, a new stretch begun, and an arm's angles on a piece. Each piece costs what its track
// overlay's file prices it at, more raised over the ground on a ride whose kind charges for height, and adds to what
// the ride costs to run; taking a piece away, or the ride, pays back from the same price (park/demolish_refund.hpp).
// The ground a piece passes into is cut round it. A piece laid where the stretch began closes it.
#pragma once

#include "park/track/course.hpp"
#include "park/track/pieces.hpp"
#include "park/track/split.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/attractions.hpp"
#include "simulation/actions/world.hpp"
#include "simulation/park/finance.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace rct3::simulation::actions
{

    /// Begins a tracked ride of the build lists' `item` in `overlay`, with no track yet, as its kind's file sets it
    /// up: its cars' colours, platforms, operating mode and speeds, and its theme's fence.
    struct NewTrackedRide
    {
        std::string item { };
        std::string overlay { };
        save::model::RideColours car_colours { };
        std::string platform_type { };
        std::string platform_style { };
        save::model::OperatingMode mode = save::model::OperatingMode::ContinuousCircuit;
        save::model::OperatingOptions options { };
        std::string fence { };
        std::string fence_overlay { };
        save::model::RideColours fence_colours { };
    };

    /// One piece of track for the ride saved as `ride`: its catalogue's piece `piece`, the way it is laid
    /// (`reversed`), standing as `object` (its model read), and how it is set.
    struct TrackPieceLaid
    {
        std::string piece { };
        bool reversed = false;
        save::model::PlacedObject object { };
        std::optional<save::model::RideColours> colours { }; ///< None: those of the piece before, or the kind's first
        i32 brake_speed = 0;                                 ///< Of a brake, whole m/s; 0 for the ride's
        i32 holding_time = 0;                                ///< Of a holding piece
        i32 car_turn = 0;
        u8 facing = 0;
        /// Of a design's piece, kept as the design has them.
        std::optional<rct3::park::track::ArmAngles> arm_angles { };
        std::optional<i32> speed_class { };
        u32 segment = 0;
    };

    /// Lays `laid` on the ride saved as `ride`: after the open end of the stretch being built, before its first
    /// piece when built `backward`, or in place of the piece saved as `over`. A piece with a partner on a split
    /// track brings its other half when `split`. Paid as `charge` says.
    struct LayTrackPiece
    {
        save::model::ObjectId ride = 0;
        TrackPieceLaid laid { };
        std::optional<save::model::ObjectId> over { };
        bool backward = false;
        rct3::park::track::SplitState split = rct3::park::track::SplitState::None;
        bool smooth_cuts = false;
        park::Charge charge = park::Charge::IfAffordable;
    };

    /// Lays the pieces of `way` in turn after the ride saved as `ride`'s open end, closing its track: refused
    /// unless the park can pay for them all.
    struct CompleteTrack
    {
        save::model::ObjectId ride = 0;
        std::vector<TrackPieceLaid> way { };
    };

    /// Lays a saved design's `pieces` in turn on the ride saved as `ride`, begun with none, paid as one whole
    /// whatever the park has, until one may not be laid. All laid, the track takes the design's stretches (each
    /// piece's `segment`) and the ride its `settings` and `doors`; it is named `name` where given and plays `music`.
    struct LayDesign
    {
        /// How the design's ride runs, and its colours.
        struct Settings
        {
            save::model::OperatingMode mode = save::model::OperatingMode::ContinuousCircuit;
            save::model::OperatingOptions options { };
            save::model::RideColours car_colours { }, fence_colours { }, queue_colours { };
        };
        save::model::ObjectId ride = 0;
        std::vector<TrackPieceLaid> pieces { };
        std::optional<std::vector<save::model::TrackSegment>> segments { };
        bool circuit = false;
        std::optional<Settings> settings { };
        std::optional<std::string> name { };
        std::string music { };
        std::vector<PlaceRideDoor> doors { }; ///< Placed once all is laid, where they may stand
    };

    /// Takes away the piece of the ride saved as `ride` saved as `piece`, or with none the one laid last (its first
    /// when built `backward`); a stretch begun with no pieces is given up instead.
    struct RemoveTrackPiece
    {
        save::model::ObjectId ride = 0;
        std::optional<save::model::ObjectId> piece { };
        bool backward = false;
    };

    /// Begins a new stretch of track on the ride saved as `ride`, laid apart from the others.
    struct NewTrackStretch
    {
        save::model::ObjectId ride = 0;
    };

    /// Carries on building the ride saved as `ride` at the open end of another of its stretches, the one whose last
    /// piece is saved as `piece`: that stretch becomes the last, which pieces are laid after.
    struct BuildOnTrackEnd
    {
        save::model::ObjectId ride = 0;
        save::model::ObjectId piece = 0;
    };

    /// Sets the arm's angles of the piece saved as `piece` of the ride saved as `ride`; none lets the arm follow
    /// the pieces either side.
    struct SetArmAngles
    {
        save::model::ObjectId ride = 0;
        save::model::ObjectId piece = 0;
        std::optional<rct3::park::track::ArmAngles> angles { };
    };

    /// Carries on building the split track of the ride saved as `ride` on the side `state` names: the stretch whose
    /// open end is on that side becomes the last, which pieces are laid after.
    struct SetTrackSplit
    {
        save::model::ObjectId ride = 0;
        rct3::park::track::SplitState state = rct3::park::track::SplitState::None;
    };

    [[nodiscard]] Outcome check(const World* world, const NewTrackedRide* action);
    void apply(World* world, const NewTrackedRide* action);
    [[nodiscard]] Outcome check(const World* world, const LayTrackPiece* action);
    void apply(World* world, const LayTrackPiece* action);
    [[nodiscard]] Outcome check(const World* world, const CompleteTrack* action);
    void apply(World* world, const CompleteTrack* action);
    [[nodiscard]] Outcome check(const World* world, const LayDesign* action);
    void apply(World* world, const LayDesign* action);
    [[nodiscard]] Outcome check(const World* world, const RemoveTrackPiece* action);
    void apply(World* world, const RemoveTrackPiece* action);
    [[nodiscard]] Outcome check(const World* world, NewTrackStretch action);
    void apply(World* world, NewTrackStretch action);
    [[nodiscard]] Outcome check(const World* world, BuildOnTrackEnd action);
    void apply(World* world, BuildOnTrackEnd action);
    [[nodiscard]] Outcome check(const World* world, const SetArmAngles* action);
    void apply(World* world, const SetArmAngles* action);
    [[nodiscard]] Outcome check(const World* world, SetTrackSplit action);
    void apply(World* world, SetTrackSplit action);

    /// The role of a piece that holds a train for a time (PieceRecord::role).
    inline constexpr u32 kHoldingRole = 24;

    /// Hides the platform built on `piece`, a station's, but for the object the platform's records keep.
    void hide_platform(World* world, const save::model::TrackPiece* piece);

    /// Whether a piece of `shape` stands beside a platform.
    [[nodiscard]] bool has_platform(const rct3::park::track::PieceShape* shape);

    /// Where a station piece of `shape` stands, from `neighbours`: which pieces beside it are stations and whether
    /// it has any (their run and side are not read).
    [[nodiscard]] rct3::park::ride::PlatformPlace platform_place(const rct3::park::track::PieceShape* shape, const rct3::park::ride::PlatformPlace* neighbours);

    /// The file of the platform type `type` in `style`, as a park names it; empty for no type.
    [[nodiscard]] std::string platform_file(std::string_view style, std::string_view type);

    /// Builds the platforms beside the station pieces of the ride kept at `ride` as its platform type, its doors and
    /// its neighbours have them, each a new object where it had none, and hides those it has no platform for. Done
    /// once its track's pieces and its platform type's are read; a ride whose platforms changed is told in
    /// Changed::replatformed_rides.
    void update_platforms(World* world, save::model::RideIndex ride);

    /// The track overlay the ride kept at `ride`'s built pieces are of, as their objects name it; none before it has pieces.
    [[nodiscard]] std::optional<std::string> ride_track_overlay(const World* world, save::model::RideIndex ride);

    /// What a piece of `shape`, standing as `object` (its model read), costs to lay on the ride kept at `ride`.
    [[nodiscard]] units::Money piece_price(const World* world, save::model::RideIndex ride, const rct3::park::track::PieceShape* shape, const save::model::PlacedObject* object);

    /// What the ride kept at `ride`'s track pieces cost to lay; nothing when its overlay's pieces are not read.
    [[nodiscard]] units::Money track_cost(const World* world, save::model::RideIndex ride);

} // namespace rct3::simulation::actions
