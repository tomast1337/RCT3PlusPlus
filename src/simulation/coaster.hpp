// SPDX-License-Identifier: GPL-3.0-or-later
//
// A train going round a coaster's circuit: our own model of how it moves, not the original game's.
//
// The track is known by its height along its length and by which stretches are lift chains and stations.
// Gravity pulls the train along the slope under its whole length; rolling and the air hold it back. A lift
// chain carries it up at no less than the ride's lift speed, and the station's tyres push it at the ride's
// station speed, slowing it there too when it comes back. Brakes slow it down to their speed and no further,
// each car over one braking it, so a short run of brakes may not bring a fast train all the way down. Block brakes
// met with the block ahead clear slow it the same, the run's last piece harder, carry it at their speed once down to
// it and let it go at exactly that speed off their end; one held for the block ahead brakes it to a stop, and once let
// go they push it on up to their speed. A ride with a fixed speed moves at that speed everywhere. Boosters' jets
// shove a car on hard while it is slower than their speed, as a water coaster's climbs have them. A pool slide's
// car is not carried off its platform but eased off at a walk, the slope taking it from there. In its turns a
// slide's car swings up the trough's wall from straight up, as far as the turn's pull outweighs gravity and the
// wall's friction; swung up past the rims of an open trough it flies out and crashes, while a tube holds it in. The
// numbers slides ride by are data (slide_tuning.hpp). On a shuttle the train runs back and forth between the
// track's ends, counting its passes through the station. A train that runs off either end of a track with two
// ends, a shuttle's or an unfinished circuit's, crashes; a launched tower's stops at its top and falls. A tower's car ridden up and down is carried up and back at
// the ride's speed (tower_car.hpp). The speeds are the ride's own, as its park keeps them.
//
// Units are metres and seconds.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "random/generator.hpp"
#include "save/model/rides.hpp"
#include "simulation/crash.hpp"
#include "simulation/spinning_part.hpp"
#include "simulation/swinging_part.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace rct3::simulation
{

    enum class Stretch : u8
    {
        Plain,
        Chain,
        Station,
        BlockBrake, ///< Slows or pushes the train to the stretch's brake speed; ends a block, where a train may be held
        Launch,     ///< Goes on pushing a launched train as hard as its platform began to
        Brake,      ///< Slows the train to the stretch's brake speed
        Booster,    ///< Jets push the cars over it up to the stretch's brake speed, hard, the way they are going
        Lift,       ///< Up a lift tower, its car carrying the train; a chain pulls it up where the car is not known
    };

    /// A lift tower on a coaster's track: its car takes a train standing on the length of track it carries up the
    /// tower, tips it over at the top and lets it go into the track beyond. Distances are along the track.
    struct Lift
    {
        f32 entry = 0; ///< Where a train rolls onto the car's track, at the tower's foot
        f32 from = 0;  ///< Where the car's own rails up the tower start
        f32 to = 0;    ///< And end, at its top, where the train is let go
        /// Of the track the car carries. None while the car is not known, and then a chain pulls trains up the
        /// tower instead.
        units::Distance carried { };
        units::Pace up { };   ///< The car climbs at
        units::Pace down { }; ///< And comes back down empty at
        /// How steeply the car's track points down once tipped over at the top: 0 level, 1 straight down.
        f32 drop = 1;
    };

    /// Where a lift's car is: waiting empty at the bottom, taken by a train, or on its way back down.
    enum class CarriageState : u8
    {
        Waiting,
        Taken,
        Lowering,
    };

    /// A lift's car, shared by the trains of its ride.
    struct Carriage
    {
        CarriageState state = CarriageState::Waiting;
        units::Distance at { };     ///< Along the track, from the lift's `from` to its `to`
        units::Distance was_at { }; ///< Where it was when the last step began, for drawing between steps
    };

    /// How far a train has come on a lift.
    enum class LiftPhase : u8
    {
        Boarding,  ///< Rolling onto the car's track, to a stop near its far end
        Engaging,  ///< Standing a moment before the car sets off
        Rising,    ///< Carried up the tower
        AtTop,     ///< Tipped over at the top, held while the block ahead is taken
        Releasing, ///< A moment more before it is let go
        Leaving,   ///< Rolling off the car's track, under gravity
    };

    /// A train on a lift, from the moment its front rolls onto the car's track till its last car has left it.
    struct LiftRide
    {
        usize lift = 0; ///< Of Coaster::lifts
        LiftPhase phase = LiftPhase::Boarding;
        units::Distance aboard { };     ///< Its front is along the car's track, from where trains board it
        units::Distance was_aboard { }; ///< Where its front was when the last step began, for drawing between steps
        units::Seconds paused { };      ///< In a pause before the car sets off or lets it go
    };

    /// A rotating tower's cap on a coaster's track: a train comes onto it at `from` and is eased up to `stop`, where
    /// it is held while the cap turns, then let go standing for the chain over the cap's first half to take on.
    /// Or a log reverser's turntable (`turns`): eased till the train stands centred on `stop`, the turntable's
    /// middle, turned round with it over `turning`, held `hold` more and let go facing back along the track.
    /// Distances are along the track.
    struct TowerCap
    {
        f32 from = 0;
        f32 stop = 0;
        units::Seconds hold { }; ///< The least it is held, as the player set it
        bool turns = false;
        units::Seconds turning { };
    };

    /// A train on a rotating tower's cap, from its front coming onto it till its front is past where it was held.
    struct CapStay
    {
        usize cap = 0; ///< Of Coaster::caps
        units::Seconds held { };
        bool let_go = false;
    };

    /// How a train on a track with two ends runs back and forth through its station.
    enum class Shuttle : u8
    {
        None,    ///< The track is a circuit, gone round once
        Back,    ///< Pushed off backwards, through the station and back to it
        Swing,   ///< Pushed on each time through the station, the way it is going, harder and then softer
        Impulse, ///< Launched to its full speed each time through the station, the way it is going
        Tower,   ///< Pushed up, braked as it falls back into the station and pushed up again, softer
        Drop,    ///< As a tower, but held at the top of its first climb before it falls
        /// Carried up its tower at the ride's speed and back down, waiting at the top or stopping at a station there
        UpAndDown,
    };

    /// How a pool slide's car rides its trough or tube, as its car file has it: a turn swings it up the wall, gravity
    /// swings it back down, and taken too fast in an open trough it goes over the rim.
    struct Trough
    {
        units::PerSecond damping { };  ///< How fast its swing dies down
        units::PerSecond centring { }; ///< How fast it is drawn back to the trough's middle
        f32 friction = 0;              ///< Of the car on the wall, held back as it swings by this much of the weight pressing it there
        f32 pull = 1;                  ///< Of a turn's pull, the share that swings it up the wall
        /// From the middle of its swing, on the track's line, down to the car: its shape's pivot height, or the
        /// slides' arm where the shape gives none.
        units::Distance length { };
        units::Distance pivot { }; ///< Up from where the car is drawn to the middle of its swing on the car's shape
    };

    /// Of a car run off a pool slide's open end: flying on as fast as it left, falling, then afloat where it came
    /// down, drifting to a stop, till it sinks out of sight.
    struct Flight
    {
        glm::vec3 from { };                       ///< Where it left the track
        glm::vec3 way { };                        ///< The track's way there
        glm::vec3 at { };                         ///< Where it is now
        glm::vec3 velocity { };                   ///< Metres a second
        f32 water = 0;                            ///< Height it comes down at: the pool's water, or the ground with no pool under it
        std::optional<units::Seconds> afloat { }; ///< Since it came down; empty while it flies
        units::Seconds off { };                   ///< Since it left the track
        units::Pace speed { };                    ///< It left the track at, along `way`
        /// Across the ground from `from` it goes at most: where the far wall of the pool it comes down in stops it,
        /// going on only down.
        units::Distance reach { std::numeric_limits<f32>::infinity() };
    };

    /// Moves `flight` on by `seconds`: flying it falls, and comes down on its water; afloat it drifts on slowing
    /// and sinks in its last second. False once it is gone, the slides' afloat time after it left the track.
    /// Where it is comes out the same however its time is cut into steps, so a flight can be flown again from its
    /// start to any moment of it.
    bool fly(Flight* flight, f32 seconds);

    /// Moves a car drawn at `flight`'s start, as it left the track, to where the flight has it: nose along its
    /// way while it flies, level once afloat.
    [[nodiscard]] glm::mat4 flown(const Flight* flight, const glm::mat4* place);

    /// A push a piece gives each car on a stretch of the track while the train goes at a speed within a range.
    struct Push
    {
        f32 from = 0;  ///< Along the track
        f32 to = 0;    ///< Along the track
        f32 least = 0; ///< Metres a second
        f32 most = 0;  ///< Metres a second
        f32 force = 0; ///< Newtons on each car, the way the train goes
        f32 hold = 0;  ///< As rct3::park::track::PiecePush::hold
    };

    /// At a station, a train's cars' doors and restraints: opening as it stops, its riders getting off once they are
    /// open; open while it loads; closing before it goes, or before one held short in its station moves up.
    enum class Doors : u8
    {
        Shut,
        Opening,
        Open,
        Closing,
    };

    struct Coaster
    {
        std::vector<f32> distance;     ///< Along the track to each point, from 0
        std::vector<f32> height;       ///< Of each point
        std::vector<glm::vec3> points; ///< Where each point is; may be empty, when only the heights are known
        std::vector<glm::vec3> ups;    ///< Up for the track at each point, leaning with its bank; empty for straight up
        std::vector<Stretch> kinds;    ///< Of the stretch from each point to the next
        std::vector<f32> brake_speeds; ///< Of each brake stretch, by its first point; 0 or less elsewhere
        /// How hard brakes slow a train that is wholly on them, in m/s²: their force over the train's mass. A
        /// train partly on them is slowed as much less as it has fewer cars over them.
        f32 brake_pull = 10;
        /// How hard block brakes push a train wholly on them, in m/s², while it is slower than their speed.
        f32 boost_pull = 20;
        /// Over water: the share of a piece's flow a car may go before the water holds it back, and the share of the
        /// flow's push it is held back with, as the ride's file gives them.
        f32 water_pace = 1;
        f32 water_hold = 1;
        /// The share of gravity's pull down a slope its cars feel, as the ride's file gives it: all of it on coasters,
        /// less on rides whose cars mostly drive themselves. What presses them onto the rails is whole.
        f32 gravity = 1;
        f32 lift_speed = 2;
        f32 station_speed = 2;
        /// How hard the station slows a launched train rolling back into it while faster than the station's speed, in
        /// m/s²: the ride file's hold on each car over the train's mass, where it is read; chosen by eye elsewhere.
        f32 home_brake = 3;
        /// Stopped at a station, how long its cars take to open up: every car's doors, then every car's restraints,
        /// each waiting on the slowest car; nothing for cars without them.
        units::Seconds opening { };
        /// Before it leaves, how long they take to close again: restraints, then doors.
        units::Seconds closing { };
        Doors doors = Doors::Shut;
        units::Seconds doors_for { }; ///< How long its doors have been as they are, while opening or closing
        std::optional<f32> fixed_speed;
        /// In a launch mode, the speed the train is pushed up to by the time its last car leaves the platform,
        /// and on along any launch stretches while it is still slower.
        std::optional<f32> launch_speed;
        /// Trains keep a block apart: one waits at the end of a station, lift or block brake while the block
        /// beyond holds another.
        bool blocks = false;
        f32 train_length = 10;
        i32 cars = 1; ///< In the train, each as long as the others
        /// The bounds of a car's shape in its own space, facing +z and up +y from where it sits on the track: lowest
        /// corner, then highest. None when not known.
        std::optional<std::array<glm::vec3, 2>> car_bounds { };
        f32 start = 0; ///< Where the train's front waits to set off, at the station's end
        /// On a circuit with more than one station, how far on from `start` the train stops at each of the others,
        /// nearest first; it waits at each and goes on round
        std::vector<f32> stops { };
        /// Not a circuit: the track has two ends and the train runs back and forth, its speed negative going backwards
        Shuttle shuttle = Shuttle::None;
        i32 passes = 1; ///< On a shuttle, the times the train comes into the station before it stops there; on a circuit, the times it goes round
        /// The track's end joins its start. When it does not, as on one left unfinished, a train going round
        /// runs off its end.
        bool closed = true;
        /// Of a track with two ends, the far end is a pool slide's: a train running off it drops its riders
        /// into the pool and is gone, not crashed, till it is back at the station.
        bool splash_out = false;
        /// A test train shown while the track is built: it crashes as any train does, but its wrecks hurt no one
        /// and the crash is not the park's
        bool ghost = false;
        /// Its car's trough is open, so swung out past the rails it flies out; a tube's car never does.
        bool open_trough = true;
        /// Of a pool slide's car, how it swings in its trough; nothing for every other train.
        std::optional<Trough> trough;
        /// Of a train whose cars have a part swinging on them, how it swings, alike on every car; nothing for every
        /// other train.
        std::optional<SwingingPart> swinging;
        f32 swung_speed = 0;                                    ///< Its speed when its cars' parts last swung, for how fast it has sped up since
        std::vector<Swing> swings { };                          ///< By car, front first: where its swinging part is
        std::vector<Spin> spins { };                            ///< By car, front first: where its spinning part is
        std::vector<bool> covered { };                          ///< By point: the stretch from it is a tube, which no car goes out of
        std::vector<bool> steady { };                           ///< By point: on the stretch from it a slide's car swings by its weight alone
        std::vector<f32> drop_offs { };                         ///< As rct3::park::track::TrackCourse::drop_offs
        std::vector<std::array<f32, 2>> wades { };              ///< As rct3::park::track::TrackCourse::wades: in them the pool's water carries the car on slowly
        std::vector<f32> piece_starts { };                      ///< Along the track to where each of its pieces starts
        std::vector<u64> piece_ids { };                         ///< By piece, as piece_starts: the park's id of it, twice for one passed out and back
        std::vector<std::vector<Push>> pushes { };              ///< By piece, as piece_starts: on plain track, the pushes it gives each car
        std::vector<bool> water { };                            ///< By piece, as piece_starts: water runs along it
        std::vector<bool> level { };                            ///< By piece, as piece_starts: its ends are at one height
        std::vector<std::optional<SpinPush>> spin_pushes { };   ///< By piece, as piece_starts: the turn it gives a spinning car on it
        std::vector<units::Radians> car_turns { };              ///< By piece, as piece_starts: how far a part the track turns is turned by its end
        std::vector<std::optional<units::Radians>> facings { }; ///< By piece, as piece_starts: the way round a spinning part the track faces is held on it, none where it spins freely
        /// Of a ride whose water flows all along it, on every water piece: pushes each car on up to its speed, and on
        /// level water holds back a faster one. Nothing on other rides.
        struct Flow
        {
            f32 speed = 0;
            f32 force = 0;      ///< Newtons on each car
            f32 hold = 0;       ///< Newtons on each car
            bool alone = false; ///< In place of its pieces' own pushes
        };
        std::optional<Flow> flow { };
        /// Of a train whose cars have a part spinning on them, or spin whole, how it spins, alike on every car; nothing
        /// for every other train.
        std::optional<SpinningPart> spinning;
        /// What holds it back, as its train's file gives it (these, most coaster trains'): rolling, as this much of
        /// the weight pressing it onto the rails, all of it upright or upside down and none on its side; standing
        /// still, up to `resting` of it; and the air, `drag` newtons for each (m/s)² of its speed, on its `mass`.
        f32 rolling = 0.04f;
        f32 resting = 0.06f;
        f32 drag = 0.02f;
        /// How much of its rolling and resting friction its ride lets it feel: the ride window's Low friction tick
        /// lowers it, which the train's own file does not know.
        f32 friction = 1;
        units::Mass mass { 2000 }; ///< Of the train, empty. Chosen: about a five-car coaster train in saved parks
        // The train
        bool running = false;
        f32 at = 0;                  ///< Distance of the front of the train
        f32 was_at = 0;              ///< Where the front was when the last step began, for drawing between steps
        f32 travelled = 0;           ///< Since it set off
        usize next_stop = 0;         ///< Of `stops`, the next it comes to; past one, it stands there until set off
        f32 speed = 0;               ///< Along the track
        units::Seconds slow { };     ///< It has been all but stopped away from a chain or station
        units::Seconds crawling { }; ///< It has been all but stopped on plain track without a break, from `crawl_at`
        f32 crawl_at = 0;
        std::optional<f32> rolled_from; ///< Where it began to roll back, while it does
        /// Where along the track it stalled since its owner last took it (see `stalls_told`), a place at a time.
        std::optional<f32> stalled;
        bool stalls_by_design = false;    ///< Its kind's trains crawl or roll back as a matter of course: never told as a stall
        bool held_up = false;             ///< Slowed behind the train in front since it last went faster than its station's speed: its stalls are not told
        bool slowing = false;             ///< Its front came onto the block brake run it is on with the block ahead clear: carried at the run's speed, and let go at it
        std::vector<f32> stalls_told { }; ///< The places it has stalled at, no two close, so a lap is not told again
        bool launched = false;            ///< Its tail has left the platform it last set off from, so it is pushed no more there
        units::Radians lean { };          ///< Of a slide's car, it has swung up the trough's wall from the bottom, to its right
        units::TurnRate lean_rate { };    ///< How fast that swing is changing
        // A shuttle's train
        i32 passed = 0;             ///< Times it has come into the station since it set off
        f32 push = 0;               ///< The speed it is being pushed to, negative backwards; 0 when it is not
        units::Distance pushed { }; ///< It has moved under that push
        units::Seconds held { };    ///< It has been held at the top of its climb
        /// Of a tower ridden up and down: how long its car waits at the top, and how far short of its track's end its
        /// front stops there.
        units::Seconds top_wait { };
        units::Distance top_short { };
        /// By car, front first, a bit each: the car faces back along the track, the way it has come.
        u32 turned = 0;
        /// Run off an end of its track, or a slide's car over its trough's rim: stopped running, where it left the
        /// track and at the speed it left at
        bool crashed = false;
        /// Run off the end of a pool slide: off the track, where it left it and at the speed it left at
        bool splashed = false;
        std::optional<Flight> flight; ///< Of a car run off the end of a pool slide, till it is gone
        std::vector<Lift> lifts { };  ///< Its track's lift towers, in order along it
        std::optional<LiftRide> lifted { };
        std::vector<TowerCap> caps { }; ///< Its track's rotating towers' caps and turntables, in order along it
        std::optional<CapStay> capped { };
        /// Its track's reverser pieces, from and to along it: each car turns round as its middle goes over one.
        std::vector<std::array<f32, 2>> reversers { };

        [[nodiscard]] f32 length() const
        {
            return distance.empty() ? 0 : distance.back();
        }
    };

    /// The lifts' cars of `coaster`'s track, each waiting at the bottom.
    [[nodiscard]] std::vector<Carriage> carriages_of(const Coaster* coaster);

    /// Brings the lifts' cars of `coaster`'s track that have let their train go back down by `seconds`, to wait at
    /// the bottom.
    void lower_carriages(const Coaster* coaster, std::span<Carriage> carriages, f32 seconds);

    /// Whether either end of `coaster`'s train is on a lift chain or up a lift tower.
    [[nodiscard]] bool on_chain(const Coaster* coaster);

    /// Whether the stretch `at` along `coaster`'s track, round again past either end, is a lift chain or tower.
    [[nodiscard]] bool chain_at(const Coaster* coaster, f32 at);

    /// The point `d` along `coaster`'s track, round again past the end of a circuit and held at the ends of a
    /// track with two; under its points, at the height, when only that is known.
    [[nodiscard]] glm::vec3 track_point(const Coaster* coaster, f32 d);

    /// Up for `coaster`'s track `d` along it, leaning with its bank, a unit vector; straight up when not known.
    [[nodiscard]] glm::vec3 track_up(const Coaster* coaster, f32 d);

    /// The way `coaster`'s track runs `d` along it, a unit vector; +z when it is not known.
    [[nodiscard]] glm::vec3 track_way(const Coaster* coaster, f32 d);

    /// The wrecks of `coaster`'s crashed train, a car each from the front back, thrown on from where each left the
    /// track at the train's speed. As bodies when `tumbling`, turning as the track turned them and a little off as
    /// `dice` has them; otherwise on simple arcs, tumbling as `dice` has them.
    [[nodiscard]] std::vector<Wreck> thrown_cars(const Coaster* coaster, random::RandomState* dice, bool tumbling, const CrashTuning* tuning);

    /// Moves `coaster`'s running train on by `seconds`, but no further than `room` (the clear track ahead of it,
    /// up to the train in front), where it stops and waits; whether it has come round to its start (on a shuttle,
    /// back to it for the last time), where it stops. At one of its other stops it stops too, no longer running,
    /// but this gives false. A train that runs off an end of a track with two ends is left crashed instead, or
    /// off the end of a pool slide left splashed, which counts as coming round. The cars of its track's lifts are
    /// `carriages`, by lift, shared with the other trains; without them a chain pulls it up each lift tower.
    bool drive(Coaster* coaster, f32 seconds, f32 room = std::numeric_limits<f32>::infinity(), std::span<Carriage> carriages = { });

    /// What riders of a train feel at its front, from the bend of the track at its speed and gravity: in g, up
    /// through their seats and across them, and the track's way there (1 straight up, -1 straight down).
    struct Felt
    {
        f32 vertical = 1;
        f32 lateral = 0;
        f32 slope = 0;
    };
    [[nodiscard]] Felt felt(const Coaster* coaster);

    /// A lap's graphs taken from a train as it runs: a sample each tenth of a second of its speed, height and the
    /// forces its riders feel, each the average over that tenth. The forces are in the track's own frame, so a
    /// banked turn presses riders into their seats rather than sideways.
    struct LapRecorder
    {
        f32 seconds = 0;   ///< Into the sample being taken
        f32 under_way = 0; ///< Of the lap so far, the seconds the train was moving
        f32 speed_sum = 0, height_sum = 0, vertical_sum = 0, lateral_sum = 0;
        std::vector<f32> speed, altitude, vertical, lateral; ///< Oldest first
        /// What the samples cannot tell: times the train turned upside down, and went up a lift hill.
        i32 inversions = 0, lift_hills = 0;
        bool upside_down = false, lifting = false;
    };

    /// Down, before a descent counts as a drop in a ride's test results.
    inline constexpr units::Distance kSmallestDrop { 1 };

    /// Samples a ride's graphs keep in a park file, the lap's last ones.
    inline constexpr usize kLapSamples = 200;

    /// Adds `seconds` of the run of `coaster`'s train, as it is now, to `lap`: nothing while it stands still, as
    /// a lap's time and graphs leave out its waits on the way, and its ride up on a lift's car.
    void record(LapRecorder* lap, const Coaster* coaster, f32 seconds);

    /// The lap recorded into `lap`, newest sample first as saved and no more than kLapSamples, and starts the
    /// next.
    [[nodiscard]] save::model::RideGraphs end_lap(LapRecorder* lap);

    /// The test results of the lap recorded into `lap` so far, measured from all its samples. Forces are kept as a
    /// park keeps them: in metres per second squared, over and under what riders feel at rest.
    [[nodiscard]] save::model::TestResults lap_results(const LapRecorder* lap);

    /// The most cars of a train that keep whether they are turned round (Coaster::turned).
    inline constexpr usize kTurnedCars = 32;

    /// How far car `car` (front first) of `coaster` is turned round from facing the way its track runs, with the
    /// train's front `at`: a half turn once turned, and part of one while it goes over a reverser piece or is
    /// turned on a turntable.
    [[nodiscard]] units::Radians turned_round(const Coaster* coaster, usize car, f32 at);

    /// Where `coaster`'s front is drawn `along` (0 to 1) through its last step, between where it began and ended it.
    [[nodiscard]] f32 between_drives(const Coaster* coaster, f32 along);

    /// Metres short of a place on the track that a train's front counts as there: so a train held up by the block
    /// ahead right at the station's end has come in, lets its riders off and loads, and a block's end is reached.
    inline constexpr f32 kArrived = 0.01f;

    /// The station `coaster`'s train stands at, if it stands at one: 0 at its start, k at the k-th of its stops.
    [[nodiscard]] std::optional<usize> standing_at(const Coaster* coaster);

    /// The station `coaster`'s running train is held up in by the train ahead, short of where it stops there, as
    /// standing_at numbers them. Its riders get off there, as they would at its end. Nothing while it moves, or when
    /// held anywhere else.
    [[nodiscard]] std::optional<usize> held_in_station(const Coaster* coaster);

    /// How long a lap of `coaster` takes from a standing start, without stopping on the way, by driving a copy of
    /// it; nothing if the train
    /// does not come round within `most` seconds.
    [[nodiscard]] std::optional<f32> lap_seconds(Coaster coaster, f32 most = 1200);

} // namespace rct3::simulation
