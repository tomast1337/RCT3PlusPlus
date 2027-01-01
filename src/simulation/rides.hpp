// SPDX-License-Identifier: GPL-3.0-or-later
//
// Rides: rides that load their riders, run and let them off, flat rides and coasters, with their stations,
// trains, boats and the settings for when they leave, and the step that runs their queues, riders and trains
// through a tick. The components here, and that step.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "profiling/profiler.hpp"
#include "random/generator.hpp"
#include "simulation/boat.hpp"
#include "simulation/coaster.hpp"
#include "simulation/crash.hpp"
#include "simulation/entt.hpp"
#include "simulation/path_network.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace rct3::simulation
{

    struct SimWorld;
    struct Weather;
    enum class AgeGroup : u8;
    enum class GestureKind : u8;

    /// How a rider on a coaster shows what they feel.
    enum class RideReaction : u8
    {
        Waiting,   ///< In the station or pulled up a lift
        Calm,      ///< Sitting through it
        HandsUp,   ///< Loving it, or floating over a hill
        CoverEyes, ///< Too wild for them, going down
        Strained,  ///< Pressed hard into their seat or sideways
    };

    /// A guest seated on a ride, and how they react to it now.
    struct Thrill
    {
        RideReaction reaction = RideReaction::Waiting;
    };

    /// Where a ride without trains is in its cycle. It loads standing still, starts, runs its loops, stops, and
    /// lets its riders off as it goes back to loading.
    enum class RidePhase : u8
    {
        Loading,
        Starting,
        Running,
        Stopping,
    };

    /// A station of a ride after its first, on a track whose trains stop at each: guests queue, board and get off
    /// there as at the first.
    struct Stop
    {
        std::optional<NodeId> entrance { };
        std::vector<NodeId> line { };        ///< As CycleRide::line
        std::optional<NodeId> exit { };      ///< Where riders get off; none lets no one off here
        std::vector<entt::entity> queue { }; ///< Guests waiting, first in line first
        units::Seconds loading { };          ///< The train standing here has been loading
        std::optional<usize> saved { };      ///< Its place among the saved ride's stations; none till it has doors
        std::vector<glm::vec3> platform { }; ///< Points along its station track
        bool entrance_placed = false;        ///< An entrance stands here, a path to it or not
        bool exit_placed = false;            ///< ... an exit
    };

    struct CycleRide
    {
        u32 capacity = 8; ///< Guests a cycle
        u32 room = 0;     ///< Guests the ride makes room for in the park; 0 when its data does not say
        /// How long each part of a cycle lasts, in seconds: starting, one loop of running, and stopping. A
        /// ride timed by a whole lap runs one loop of it.
        units::Seconds start { };
        units::Seconds run { };
        units::Seconds stop { };
        u32 loops = 1;
        RidePhase phase = RidePhase::Loading;
        units::Seconds in_phase { };      ///< Into the phase; loading counts in `loading` instead
        u32 loop = 0;                     ///< Loops of running done this cycle
        units::Share excitement { 0.5f }; ///< How much a ride cheers its riders
        units::Share intensity { 0.3f };  ///< How much it shakes them
        units::Share nausea { 0.3f };     ///< How sick it makes them
        units::Share cover { };           ///< How much of it is under cover
        bool splash = false;              ///< Rides through water, splashing its riders
        bool untested = false;            ///< Not yet round a whole lap, so guests do not know its ratings
        bool no_children = false;         ///< Its kind is not for children, as its item says: they are turned away
        bool chairlift = false;           ///< Guests ride it across the park; it does not keep them from wishing for more rides
        /// A flat ride's share of the most its scenery can add (FlatRideRatings::scenery): kept from a saved park's
        /// ratings, nothing for a ride built.
        /// shortcut: the scenery round a ride is not counted; count it once its reach and weights are measured.
        units::Share scenery { };
        std::vector<entt::entity> queue { }; ///< Guests waiting, first in line first
        /// The queue line's tiles from the entrance back to where it meets the paths; empty when guests walk
        /// straight in from a path.
        std::vector<NodeId> line { };
        std::optional<NodeId> exit { };                    ///< Where riders get off; the attraction's entrance when none
        std::vector<entt::entity> riders { };              ///< Guests on the ride now
        units::Seconds loading { };                        ///< The train at the start, or the loading ride, has been loading
        std::optional<units::Seconds> since_departure { }; ///< Since a train or go last left; none before the first
        f32 per_hour = 0;                                  ///< Riders an hour, smoothed over the last departures; 0 before two
        bool synced = false;                               ///< Its train is ready and waits for those at the stations beside it
        bool released = false;                             ///< Those are ready too: it leaves with them
        /// Its stations after the first (whose queue, line and exit are those above), in the order its trains
        /// come to them; empty for a ride with one
        std::vector<Stop> stops { };
        bool entrance_placed = false; ///< As Stop's, of the first station
        bool exit_placed = false;
    };

    /// A ride walked through on foot, as an aquarium: no cars and no cycle. Guests go in one by one at its entrance
    /// while there is room (CycleRide::capacity), walk along its track at their own pace to its exit, and leave.
    struct WalkThrough
    {
        std::vector<glm::vec3> track { }; ///< Its track's middle line, in track order
        bool circuit = false;             ///< The track's end joins its start
    };

    /// The way through `walk` on foot: along its track from the point nearest `in` on to the point nearest `out`;
    /// on a circuit always round past its end, the whole course. Nothing for a track with no point.
    [[nodiscard]] std::vector<glm::vec3> way_through(const WalkThrough* walk, glm::vec3 in, glm::vec3 out);

    /// How full a train must be to leave: Departure::wait_for, in the order the operating panel lists them.
    enum class LoadWait : u8
    {
        Full,
        ThreeQuarters,
        Half,
        Quarter,
        Any, ///< At least one rider
    };

    /// When a ride's train, or its next ride, leaves the station: the operating panel's settings. A ride
    /// without one leaves as soon as anyone has boarded.
    struct Departure
    {
        LoadWait wait_for = LoadWait::Any;
        std::optional<units::Seconds> min_wait { }; ///< It waits before it looks at its load; none: it looks at once
        std::optional<units::Seconds> max_wait { }; ///< After which it leaves whatever its load, even empty; none: it waits for its load
        bool leave_on_arrival = false;              ///< Leaves, after its least wait, once the next train is held up behind it
        bool sync = false;                          ///< Waits, ready, to leave with the trains at the stations beside it that do the same
    };

    /// The rides with a station on a tile beside one of this ride's, on the same level.
    struct StationNeighbours
    {
        std::vector<entt::entity> rides { };
    };

    /// The trains of a ride whose trains go round a track, each a Coaster of its own on the same track.
    /// The one standing at the start loads; the others run, or wait behind the train in front.
    /// The boats of a ride whose boats leave their dock for open water; they sail while its cycle runs, and it
    /// lets its riders off once every boat is back. The water they float on is a WaterTiles in the registry's
    /// context.
    struct Boats
    {
        std::vector<Boat> boats { };
        Dock dock { };
        bool roams = true;                ///< Hired boats roam; transport boats go from dock to dock
        std::vector<glm::vec2> calls { }; ///< The ride's other docks, in the order its boats call at them
        ovl::BoatHandling handling = kMostBoats;
        std::optional<units::Pace> top { }; ///< Its boats go at most, as the ride is set; the tuning's when none
        bool bumps = false;                 ///< Its boats bounce off each other rather than keep clear
        usize launched = 0;                 ///< Of its boats, how many have cast off since its cycle began
    };

    struct Trains
    {
        std::vector<Coaster> trains;
        std::vector<std::vector<entt::entity>> riders; ///< By train
        std::vector<Carriage> carriages { };           ///< Its track's lifts' cars, by lift, shared by its trains
        LapRecorder lap { };                           ///< Of the first train's lap under way
        /// The first train's last lap, for the ride's graphs, till the park takes it.
        std::optional<save::model::RideGraphs> lap_done { };
        std::optional<save::model::TestResults> lap_results { }; ///< And its test results, likewise
        usize lap_samples = 0;                                   ///< Taken over the first train's last whole lap, before the graphs keep only its end
        units::Seconds lap_time { };                             ///< The first train's last whole lap, its waits on the way left out
        /// Of the lap under way on a circuit with more than one station: the runs from one station to the next
        /// done so far, their results and time averaged, and the first run's graphs and samples.
        usize legs = 0;
        save::model::TestResults legs_mean { };
        units::Seconds legs_time { };
        save::model::RideGraphs first_leg { };
        usize leg_samples = 0;
        bool leg_counts = true; ///< The run under way set off from a station riders get on at, or while tested
        /// A run from one station to the next, and the doors of the station it ends at.
        struct Leg
        {
            units::Seconds time { };
            units::Distance length { };
            bool exit = false;
            bool entrance = false;
        };
        std::vector<Leg> legs_done { }; ///< Of the lap under way
        std::vector<Leg> lap_legs { };  ///< Of the last lap told
    };

    /// A ride whose trains have crashed, and how long since the last did. A crashed train's cars fly off as
    /// wrecks, and the train is off the track till they are gone and the ride is opened again.
    struct Wrecks
    {
        std::vector<std::vector<Wreck>> trains { }; ///< By train; empty for one not crashed
        std::optional<units::Seconds> since { };    ///< Since the last crash; none once the park has forgotten it
        u32 crashes = 0;                            ///< Since the run began
        /// Dangerous happenings for the awards to count, since the run began: each crash of an open ride, and
        /// each car of it with riders.
        u32 dangers = 0;
        u32 injured = 0; ///< Riders hurt in its crashes since the run began
    };

    /// Where a ride's trains stalled while it was tested, for the player to be told: the track's points in the
    /// park, oldest first. The one who tells empties it.
    struct TrainStalls
    {
        std::vector<glm::vec3> found { };
    };

    /// Keeps a train this far behind the back of the one in front, metres: a train catching up stops dead there, in
    /// a station too, where it waits behind the one ahead.
    inline constexpr f32 kBlockGap = 0.5f;

    /// The clear track ahead of train `t` of `trains`, up to kBlockGap short of the back of the nearest
    /// train in front; endless for a lone train.
    [[nodiscard]] f32 room_ahead(std::span<const Coaster> trains, usize t);

    /// Whether a train (or a ride's next go) with `riders` of `capacity` seats aboard leaves after `waited`
    /// seconds of loading, as `departure` says: never before its least wait; then once it has its load, or
    /// whatever its load (even none) once its longest wait is up.
    [[nodiscard]] bool departs(const Departure* departure, usize riders, usize capacity, f32 waited);

    /// How long a whole cycle of `ride` lasts: starting, its loops of running, and stopping.
    [[nodiscard]] f32 cycle_seconds(const CycleRide* ride);
    /// How far into its cycle `ride` is; nothing while it loads.
    [[nodiscard]] std::optional<f32> seconds_into_cycle(const CycleRide* ride);
    /// Moves a ride that has left on by `dt` seconds through starting, running and stopping. True when it has
    /// just stopped, back to loading, and its riders get off; a `held` ride (its restraints or doors stuck shut)
    /// stays stopped with its riders aboard till it is not.
    bool advance_cycle(CycleRide* ride, f32 dt, bool held);

    /// Moves the lap the first train of `ride` last ran, if one ended since, into `saved`: its graphs and its test
    /// results, tested or open, and the ratings they earn, which its guests then go by too. Run while it is tested or
    /// before it was ever rated, a lap rates it afresh; run open, it moves its ratings by the difference from the last
    /// lap. Whether a lap had ended.
    bool take_lap(SimWorld* world, entt::entity ride, save::model::Ride* saved);

    /// Rates `saved`, a ride with no lap to measure (a flat ride, boats, a walk-through...), with nothing measured,
    /// once it is tested or open and has no ratings: so it has them as soon as it leaves closed, and keeps them when
    /// closed again. A flat ride whose kind's worth the park knows (SimWorld::flat_worths) is rated by it whenever it
    /// is tested or open, as its circuits, round and breakdowns are now. Its guests, `ride` (none while the park does
    /// not run it), then go by them too. Whether it was rated now.
    bool rate_unmeasured(SimWorld* world, entt::entity ride, save::model::Ride* saved);

    /// One tick of the rides, in entity order: queues shuffle forward, riders get off, the next ones board, and
    /// trains and boats run. `weather` and `night` are the tick's, as the riders feel them. Times the phase on
    /// `phase`.
    void step_rides(SimWorld* world, Weather weather, bool night, std::optional<profiling::Scope>* phase);

    /// Where guests come into `ride`'s station `station` (0 the first).
    [[nodiscard]] std::optional<NodeId> entrance_of(const entt::registry* r, entt::entity ride, usize station);

    /// Where riders come off `ride` on to the paths at its station `station` (0 the first); the first station's way
    /// out for one no path reaches yet.
    [[nodiscard]] std::optional<NodeId> exit_of(const entt::registry* r, entt::entity ride, usize station = 0);

    /// A rider off `ride` and on the paths at the exit of the station they get off at: on to what they do
    /// next, showing how the ride left them, and sick there if it turned their stomach.
    void let_out(entt::registry* r, const PathNetwork* paths, entt::entity guest, entt::entity ride, std::optional<GestureKind> gesture);

    /// A coaster rider's own leanings, each a share fixed for the rider: towards raising their hands, bracing
    /// against the forces and covering their eyes; the higher, the likelier.
    struct Leanings
    {
        f32 hands = 0;
        f32 brace = 0;
        f32 eyes = 0;
    };

    /// How the train a rider is on moves, as far as their reaction goes.
    enum class TrainRun : u8
    {
        Standing, ///< Still, at the station or held
        Lifting,  ///< Going up a lift chain
        Free,     ///< Off round the track
    };

    /// Where a rider sits on their train.
    enum class CarPlace : u8
    {
        Front,
        Behind,
    };

    /// How a rider reacting as `now` reacts `dt` seconds on, as the train they ride feels and moves (`run`):
    /// waiting unless it runs free; bracing against strong forces; covering their eyes going down a ride `over`
    /// (intensity past what they like) too wild for them; throwing up their hands when `happiness` thrills them
    /// or floating over a hill, more readily in the front car, and keeping them up till the forces grow too
    /// strong. Drawn with `dice`.
    [[nodiscard]] RideReaction react(RideReaction now, Felt feel, TrainRun run, units::Share happiness, f32 over, Leanings leanings, CarPlace car, random::RandomState* dice, f32 dt);

    /// How a flat ride's rider reacting as `now` reacts `dt` seconds on, the ride `running` its cycle or not:
    /// waiting while it stands; covering their eyes on a ride `over` (intensity past what they like) too wild
    /// for them; otherwise throwing up their hands, once and for the rest of the run, when `happiness` thrills
    /// them or the ride suits them. Drawn with `dice`.
    [[nodiscard]] RideReaction react_flat(RideReaction now, bool running, units::Share happiness, f32 over, Leanings leanings, random::RandomState* dice, f32 dt);

    /// How exciting a guest of `age` finds a ride rated `excitement`: in the dark a coaster thrills teens more
    /// and families less.
    [[nodiscard]] f32 felt_excitement(f32 excitement, bool coaster, AgeGroup age, bool night);

    /// What a ride is worth to a guest, from its excitement and intensity; half that for one too intense for most.
    [[nodiscard]] units::Money ride_worth(const CycleRide* ride);

} // namespace rct3::simulation
