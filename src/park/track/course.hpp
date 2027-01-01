// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tracked ride's whole track as one line through the park: the middle line between the rails of each
// piece, laid where the piece stands and joined in the order the cars run, starting at the first piece.
// Measured in world units (metres) from that start, so a distance along the track as a park stores it for
// its trains and cars finds a point on the line.
#pragma once

#include "core/types.hpp"
#include "park/object/mesh.hpp"
#include "park/pools/pools.hpp"
#include "park/track/pieces.hpp"
#include "save/model/rides.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace rct3::park::track
{

    /// What the stretch of track from a point to the next is.
    enum class CourseKind : u8
    {
        Plain,
        Chain,      ///< A lift chain pulls the cars up
        Station,    ///< Riders get on and off
        Cable,      ///< A cable pulls the cars up, as a chain does
        BlockBrake, ///< Ends a block: a train may wait on it for the block ahead to clear (also holding pieces, lift tops)
        Launch,     ///< Pushes a launched train on, past its station
        Brake,      ///< Slows a train down to the piece's brake speed
        Booster,    ///< Jets push the cars up to the piece's speed, as a water coaster's climbs have them
        Lift,       ///< A lift tower, up which a lift car carries the train; ends a block
    };

    /// A lift tower along a course: a train rolls from `entry` onto the length of track its car carries, the car
    /// takes it up the rails from `from` to `to` and lets it go there. Distances along the course.
    struct LiftRun
    {
        f32 entry = 0; ///< The start of the tower's foot, where the track before it ends
        f32 from = 0;  ///< The bottom of the car's rails up the tower
        f32 to = 0;    ///< The end of the tower's top
    };

    /// A rotating tower's cap along a course: a train comes onto it at `from`, climbs to `stop`, the top of the
    /// cap's straight climb, and is held there while the cap turns, for `hold` seconds at least. Or a log
    /// reverser's turntable (`turns`), whose middle is `stop`: it turns a train standing on it round, over
    /// `turning`, its piece's turning animation, then holds it `hold` more.
    struct CapRun
    {
        f32 from = 0;
        f32 stop = 0;
        units::Seconds hold { };
        bool turns = false;
        units::Seconds turning { };
    };

    struct TrackCourse
    {
        std::vector<glm::vec3> points;
        std::vector<glm::vec3> ups;                         ///< Up for the track at each point, leaning with its bank; none is straight up
        std::vector<f32> distance;                          ///< From the start to each point
        std::vector<CourseKind> kinds;                      ///< Of the stretch from each point to the next; the last is unused
        std::vector<f32> brake_speeds;                      ///< Of the brake or block brake from each point, in m/s: 0 where it has none of its own, below 0 off them; of a booster, the speed it pushes up to
        std::vector<f32> piece_starts;                      ///< Distance at the start of each of the track's pieces
        std::vector<u64> piece_ids { };                     ///< By piece, as piece_starts: TrackPiece::id, twice for one passed out and back
        std::vector<bool> wet;                              ///< By piece, as piece_starts: runs through open water, not in a tube
        std::vector<bool> covered;                          ///< By piece, as piece_starts: in a tube or tunnel
        std::vector<bool> water;                            ///< By piece, as piece_starts: PieceRecord::water
        std::vector<bool> level;                            ///< By piece, as piece_starts: its ends are at one height
        std::vector<bool> steady;                           ///< By piece: a slide's car's swing is not pushed by its turns
        std::vector<std::vector<PiecePush>> pushes;         ///< By piece, as piece_starts: from and to along the course
        std::vector<std::optional<PieceSpin>> spins;        ///< By piece, as piece_starts: PieceRecord::spin
        std::vector<units::Radians> car_turns;              ///< By piece, as piece_starts: how far the player set the cars to turn on it
        std::vector<std::optional<units::Radians>> facings; ///< By piece, as piece_starts: the way round the player set the cars to face on it, none spinning freely
        bool closed = false;                                ///< The end joins the start, so cars go round
        std::optional<f32> reverse_lift { };                ///< Where the hill a reverse cable lift pulls the train up backwards ends; none without one
        bool splash_end = false;                            ///< Its last piece is a pool slide's open end
        usize first_piece = 0;                              ///< Of the track's pieces, the one the course starts on
        std::vector<glm::vec3> other_stations { };          ///< Where the track's other stretches with a station start, in their order
        std::vector<std::vector<glm::vec3>> climbs { };     ///< Of a slide climbed on foot, its pieces' ways up and down (PieceRecord::climbs)
        std::vector<PieceHole> holes { };                   ///< Of a crazy golf course, its holes in course order (PieceRecord::hole)
        std::vector<pools::PoolOpening> pool_openings { };  ///< Where its pieces join a pool beside them (PieceRecord::pool_sides)
        std::vector<f32> drop_offs { };                     ///< Distances where a slide's riders are let off into the pool, on the way back to its lift
        /// Stretches, from and to a distance, where a slide's car on its way back to its lift is down in the pool's
        /// water: from where its path first falls below the height its piece starts at, to that piece's end.
        std::vector<std::array<f32, 2>> wades { };
        std::vector<LiftRun> lifts { };                ///< Its lift towers, in order along it
        std::vector<CapRun> caps { };                  ///< Its rotating towers' caps and turntables, in order along it
        std::vector<std::array<f32, 2>> reversers { }; ///< Its reverser pieces, from and to: a car turns round going over one
        std::vector<glm::vec3> photo_cameras { };      ///< Where the cameras of its photo sections stand, which photograph the riders going by
        [[nodiscard]] f32 length() const
        {
            return distance.empty() ? 0 : distance.back();
        }
    };

    /// The shape of `piece`, standing as `object`; nothing when not known.
    using PieceShapeOf = std::function<std::optional<const PieceShape&>(const save::model::TrackPiece& piece, const save::model::PlacedObject& object)>;

    /// How a kind of tracked ride's cars run along its pieces.
    enum class CarsRun : u8
    {
        OneWay,     ///< Between the rails, from the first piece to the last
        OutAndBack, ///< Out along each piece's left rail (its right when laid backwards) and back along the other, as a chairlift's cable runs
    };

    /// The course of `ride`'s track, its pieces standing as `objects` place them: of a track in several stretches,
    /// the first stretch with a station, or the first stretch when none has one, knowing where the other stretches
    /// with a station are. Nothing when the ride has no
    /// track, or a piece's object or shape is missing. Run out and back, a stretch is a closed course: out over its
    /// pieces and back over them the other way.
    [[nodiscard]] std::optional<TrackCourse> track_course(const save::model::Ride* ride, std::span<const save::model::PlacedObject> objects, const object::ObjectModels* models, const save::model::TerrainGrid* grid, const object::Fitted* fitted, const PieceShapeOf& shape_of, CarsRun runs);

    /// The point `distance` along `course`, going round again past the end of a closed course and held at the
    /// ends of an open one. The course must have a point.
    [[nodiscard]] glm::vec3 course_point(const TrackCourse* course, f32 distance);

    /// Which way the track runs at `distance`, as course_point finds it; a unit vector.
    [[nodiscard]] glm::vec3 course_direction(const TrackCourse* course, f32 distance);

    /// Which way is up for the track at `distance`, as course_point finds it; a unit vector.
    [[nodiscard]] glm::vec3 course_up(const TrackCourse* course, f32 distance);

    /// How long each run of station stretches of `course` is, in the order they start; on a closed course a
    /// run over the end goes on from the start.
    [[nodiscard]] std::vector<f32> station_runs(const TrackCourse* course);

    /// Where a car's front and rear wheels stand on a course, as distances along it. A car without wheels of
    /// its own has both at one point.
    struct Axles
    {
        f32 front = 0;
        f32 rear = 0;
    };

    /// Where a car the park kept at `saved`, its wheels at `saved_at` along `course`, stands once both are
    /// moved on by `by`: it points from its rear wheels to its front ones, leans with the track's bank
    /// between them, and keeps the place and turn it had against the track.
    [[nodiscard]] glm::mat4 moved_along(const TrackCourse* course, const glm::mat4* saved, Axles saved_at, f32 by);

    /// How long the track a lift's car, `model`, carries is; 0 for a model carrying none.
    [[nodiscard]] f32 carried_length(const object::ObjectModel* model);

    /// Where a lift's car, `model`, stands `at` along `course` up `run`, from the run's `from` at the bottom to its
    /// `to`: its wheels on the tower's rails, turned so that at the bottom the track it carries starts on the
    /// side trains come from.
    [[nodiscard]] glm::mat4 lift_car_place(const TrackCourse* course, LiftRun run, const object::ObjectModel* model, f32 at);

    /// Where a car the park kept at `saved`, its wheels at `saved_at` along `course`, stands with its wheels
    /// `on` along the track of the lift's car `lift` (`model`, standing at `lift_place`): a wheel short of that
    /// track's start is on the course back from the run's entry, one past its end on the course on from its top.
    [[nodiscard]] glm::mat4 moved_on_lift(const TrackCourse* course, LiftRun lift, const object::ObjectModel* model, const glm::mat4* lift_place, const glm::mat4* saved, Axles saved_at, Axles on);

    /// Track left clear between trains queued one behind another, in metres.
    inline constexpr f32 kTrainGap = 2;

    /// How long a train of cars fitted as `fits` (by car) is, front to rear: its cars' lengths, a link's being the
    /// track from the rear of the car ahead of it to the front of the car behind, as stand_train stands them.
    [[nodiscard]] f32 train_length(std::span<const object::CarFit> fits);

    /// How many trains of cars fitted as `fits` (by car) `course` takes: as many as fill half of it queued
    /// kTrainGap apart, so they have room to run (our own rule), no more than `cap` where the ride's kind sets
    /// one, and when kept a block apart (`blocks`) one fewer than it has blocks, each ending at a station, lift
    /// or block brake; at least one.
    [[nodiscard]] i32 trains_fitting(const TrackCourse* course, std::span<const object::CarFit> fits, bool blocks, std::optional<u32> cap);

    /// Where the fronts of `count` trains `length` long stand on closed `course`, the first at `start` (a station's
    /// end): one at each station's end in turn going back round the track, then more queued kTrainGap behind those, a
    /// station at a time; then likewise at the ends of its other blocks (block brakes, lift tops). Kept a block apart
    /// (`blocks`), each block takes one. Trains with no room behind a block's end before the next block back are left
    /// out, so there may be fewer than `count`; never none.
    [[nodiscard]] std::vector<f32> train_fronts(const TrackCourse* course, f32 start, f32 length, i32 count, bool blocks);

    /// The most cars, `fewest` or more, a train may have and still stand along each station of `course`, where
    /// `lengths` holds by count the length of a train of one car, of two, and so on up to the most it may have:
    /// 0 when even `fewest` do not fit, the most when the course has no station.
    [[nodiscard]] i32 cars_fitting(const TrackCourse* course, std::span<const f32> lengths, i32 fewest);

    /// Stands `train`'s cars nose to tail back along `course` from `front`, each fitted as `fits` has it (by
    /// car; a car past its end fits as the last): its front `length` behind the car before, its wheels on the
    /// track that far behind its front, and its on_track point midway between them, the car pointing from its
    /// rear wheels to its front ones. A link between two cars reaches its length back along the track from where
    /// the car ahead couples on, at the height they couple at, and the car behind couples on where it ends. Sets each car's distance (its front), length, wheels and place and turn
    /// as the park keeps them, and the train's distance (its front) and length. Nothing without fits.
    void stand_train(const TrackCourse* course, save::model::Train* train, std::span<const object::CarFit> fits, f32 front);

    using ArmAngles = std::array<f32, 4>; ///< An arm's joint angles, degrees, from its base out

    /// The arm angles of a car `distance` along `course`, whose pieces hold `held` (by piece) at their middles.
    /// Between the middles of a piece and the one before or after, each joint turns evenly from one's angle to
    /// the other's, round the end of a closed course; where only one of the two holds angles the car takes
    /// those. Nothing where neither does.
    [[nodiscard]] std::optional<ArmAngles> arm_angles_at(const TrackCourse* course, std::span<const std::optional<ArmAngles>> held, f32 distance);

} // namespace rct3::park::track
