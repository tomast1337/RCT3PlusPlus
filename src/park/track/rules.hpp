// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a kind of tracked ride asks of its track, as its ride file sets it: which tracks may open or be tested,
// which entrances and exits it needs, and the runs of pieces it swaps for others after every change, so a
// station's ends or a waterfall's parts are always the right pieces without the player picking them.
#pragma once

#include "core/types.hpp"
#include "park/track/course.hpp"
#include "park/track/pieces.hpp"
#include "save/model/rides.hpp"
#include "units/units.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ovl
{
    struct TrackedRide;
} // namespace rct3::ovl

namespace rct3::park::track
{

    /// Which piece of a track a pattern step takes.
    struct PieceTest
    {
        enum class Kind : u8
        {
            Group, ///< A piece of the group `name`; an empty name takes pieces of no group
            Piece, ///< The piece `name`
            Any,
        };
        Kind kind = Kind::Any;
        std::string name;
        bool negate = false;   ///< Takes the pieces the kind and name do not
        bool forward = false;  ///< Only a piece laid as drawn
        bool backward = false; ///< Only a piece laid backwards
        bool first = false;    ///< Only the first piece of an open track
        bool last = false;     ///< Only the last piece of an open track
    };

    /// One piece of a pattern: the piece it takes, and what that piece becomes. A `becomes` of kind Piece swaps
    /// it for that piece, laid backwards when `becomes.backward` says; any other leaves it.
    struct PatternStep
    {
        PieceTest when;
        PieceTest becomes;
    };

    using PiecePattern = std::vector<PatternStep>;

    /// The attraction type of the safari rides (the Safari Transport, Safari Train and Elephant Transport), whose
    /// track may cross animal enclosures, a gate standing in the fence where it does.
    inline constexpr u32 kSafariType = 21;

    /// What building a kind of tracked ride must keep to.
    struct TrackRules
    {
        bool never_tested = false; ///< Opens without a test run
        /// Rated without a measured lap whatever mode it runs in: the kinds whose riders putt, float or slide down by
        /// themselves (rated_without_lap).
        bool lapless_kind = false;
        /// Its kind runs no train, so a test has nothing to run: it is refused, though offered, and the ride is
        /// rated without a lap. A walk-through such as the aquarium.
        bool no_trains = false;
        bool may_be_split = false;       ///< Its track may be in several unjoined parts
        bool crosses_enclosures = false; ///< A safari ride (kSafariType): a gate stands where its track crosses a fence
        std::optional<u32> min_pieces;
        bool circuit_only = false;
        std::optional<u32> most_trains; ///< Most trains it may run at once; none when its file sets no limit
        /// The operating modes the player may pick for it, bit (1 << mode) each, numbered as the save's; none when
        /// its file gives none.
        u32 modes = 0;
        /// Entrances and exits it needs: 0 one per station, 1 any number, 2 exactly one (placing another
        /// moves it), 3 at least one, 4 none.
        u32 entrances = 3;
        u32 exits = 3;
        /// A pool ride (slides, lazy river): its stations join a pool complex's paving and pool paths instead of
        /// having entrances and exits, a joined station counting as both.
        bool pool_ride = false;
        std::vector<PiecePattern> patterns;
        /// Built from its station back towards where its riders start, as a giant slide is from its bottom up.
        bool builds_back = false;
        /// One building set down whole: its first piece is all its track, and nothing goes on after it.
        bool one_piece = false;
        bool car_rotation = false; ///< The player sets how far the cars turn on each piece
        bool car_facing = false;   ///< The player sets which way the cars face on each piece, or lets them spin
        CarsRun cars_run = CarsRun::OneWay;
        /// The pieces it may build, by name. Its track overlay can hold more, for other kinds that share it, as
        /// inverted pieces beside an upright coaster's. Empty: all of the overlay's.
        std::vector<std::string> pieces;
        /// The car of a kind with lift towers, which carries a train up each on a length of track of its own.
        struct LiftCar
        {
            std::string train { }; ///< Its "rit" train
            units::Pace up { };    ///< It climbs at
            units::Pace down { };  ///< It comes back down at
        };
        std::optional<LiftCar> lift_car { };
        /// Its stations send trains off at, and bring them in to stop at; nothing when its file gives none.
        std::optional<units::Pace> station_speed { };
        /// As ovl::RideOperatingDefaults::launch_station_force
        f32 launch_station_force = 0;
        f32 water_pace = 1;            ///< As ovl::RideOperatingDefaults::water_pace
        f32 water_hold = 1;            ///< As ovl::RideOperatingDefaults::water_hold
        f32 gravity = 1;               ///< As ovl::RideOperatingDefaults::gravity
        units::Seconds top_wait { };   ///< As ovl::RideOperatingDefaults::top_wait
        units::Distance top_short { }; ///< As ovl::RideOperatingDefaults::top_short
        /// As ovl::RideOperatingDefaults::flow_speed and the rest; nothing on rides without one.
        struct Flow
        {
            units::Pace speed { };
            f32 force = 0;
            f32 hold = 0;
            bool alone = false;
        };
        std::optional<Flow> flow { };
        /// What its track costs for height over the ground (ground.hpp, raised_cost); nothing on kinds whose track
        /// costs the same at any height.
        units::Money height_rate { };
        /// Most units a piece of its track may stand over the ground (ground.hpp, over_height_limit); nothing on kinds
        /// whose track may stand at any height.
        std::optional<u32> most_height { };
        /// Its trains crawl, hang or roll back as a matter of course (slides and rafts in water, rides on lift towers,
        /// kinds whose track is in several parts), so a train that all but stops on it is no fault of the track.
        [[nodiscard]] bool trains_stall_by_design() const
        {
            return pool_ride || lapless_kind || lift_car.has_value() || may_be_split;
        }
    };

    /// Whether a ride of `rules` running in `mode` is rated without a measured lap: its kind is, or its mode has
    /// no lap to measure (boats, races, mini golf, walk-throughs). Such a ride is rated once tested or open, and
    /// has only its basic results.
    [[nodiscard]] bool rated_without_lap(const TrackRules* rules, save::model::OperatingMode mode);

    /// Whether guests do not yet know `ride`'s ratings: its kind is rated over a measured lap, and it has neither
    /// ratings nor a lap's results. It has them once a train goes round a whole lap, tested or open.
    [[nodiscard]] bool awaits_first_lap(const TrackRules* rules, const save::model::Ride* ride);

    /// Whether `rules` let the ride build `piece`.
    [[nodiscard]] bool lists_piece(const TrackRules* rules, std::string_view piece);

    /// `pieces` shaped again, as shape_pieces does, for a ride of `rules`.
    void shape_for_ride(std::vector<PieceShape>* pieces, const TrackRules* rules);

    /// The colours a new ride's track starts in: the default colours of the first piece its kind lists, or of the
    /// first of `pieces` when it lists none.
    [[nodiscard]] save::model::RideColours starting_colours(const TrackRules* rules, std::span<const PieceShape> pieces);

    /// The rules a ride file's item stores, with names copied out of the file. A ride whose special pieces
    /// fill only the first two slots, a stack of them, is built back from its station.
    [[nodiscard]] TrackRules track_rules(const ovl::TrackedRide* ride);

    /// The rules of the tracked ride `symbol` ("<name>:trr" or the name alone) in the overlay whose common file
    /// is `file`; defaults when the file holds no such ride.
    [[nodiscard]] TrackRules load_track_rules(const std::filesystem::path* file, std::string_view symbol);

    /// The door rule that wants exactly one, which placing another of that door moves instead of adding.
    inline constexpr u32 kOneDoor = 2;

    /// Why `ride` cannot be put in `state` (open or testing) under `rules`, as a string key; nothing when it
    /// can. `editing`: its track is open in the construction panel. `course`: its track's course, when known,
    /// for the length of its stations and its reverse cable lift hill. Checked in the order the player meets them: an
    /// unjoined track, no station, too few pieces, not a circuit, a ride never tested or with no train, the panel open, a
    /// station shorter than a train, a cable lift ride without its lift, then, to open only, its entrances and
    /// exits and for a ride of one entrance and one exit on an open track, an exit before the entrance. A flat
    /// ride has only the door checks, so it may always be tested. A pool ride's doors are its `pool_joined`
    /// stations, those joined to a pool complex.
    [[nodiscard]] std::optional<std::string> open_refusal(const save::model::Ride* ride, const TrackRules* rules, save::model::AttractionState state, bool editing, std::optional<const TrackCourse&> course = std::nullopt, usize pool_joined = 0);

    /// `track` (pieces of `pieces` laid in order) after every pattern of `patterns` has swapped what it
    /// matches: each pattern is tried at each piece in turn, its steps taking that piece and those after.
    /// On a `circuit` no piece is first or last.
    [[nodiscard]] std::vector<LaidPiece> apply_patterns(std::span<const PieceShape> pieces, std::vector<LaidPiece> track, std::span<const PiecePattern> patterns, bool circuit);

} // namespace rct3::park::track
