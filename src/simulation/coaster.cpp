// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/coaster.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "physics/body.hpp"
#include "simulation/tower_car.hpp"
#include "simulation/tuning.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>

namespace rct3::simulation
{

    namespace
    {
        using units::kGravity;
        constexpr units::Seconds kStep { 0.05f };          ///< A part step, short enough for the steepest drops
        constexpr units::Seconds kLaunchStep { 0.002f };   ///< A part step while launched off the platform, short enough that a car a few metres long is pushed over its length in many steps, not one or two
        constexpr units::Pace kCrawl { 0.1f };             ///< Under this a train is all but stopped
        constexpr units::Pace kAtRest { 0.01f };           ///< Chosen by eye: under this a train held by its grip on the rails stays stopped
        constexpr units::Pace kCoast { 1 };                ///< Chosen by eye: rolling and the air alone never slow a moving train below this, so one over level track creeps on, as in the original game
        constexpr units::Distance kStallSame { 15 };       ///< Chosen by eye: stalls this close along the track count as one place
        constexpr units::Distance kSetOff { 1 };           ///< Chosen by eye: a stall is this far or more past where trains set off, which a train waiting to leave the station is not
        constexpr units::Distance kRolledBack { 1 };       ///< Chosen by eye: a train rolled back this far from a rise has failed it, where a crest's creep is a few centimetres
        constexpr units::Seconds kStuck { 4 };             ///< All but stopped this long, the track's tyres take over
        constexpr units::Distance kLaunchLeast { 0.5f };   ///< Of platform left, that a launch is still sized over
        constexpr f32 kLaunchHarder = 1.25f;               ///< A platform pushes this much harder than evenly to its speed by the tail. Fitted to the shipped launched designs' saved top speeds: one car leaves at 3/4 of its launch speed, four at 0.96
        constexpr f32 kBuildUp = 3;                        ///< Passes a swinging train's pushes take to build up to full, and to die down
        constexpr f32 kBounce = 0.8f;                      ///< Each push back up a tower is this much of the one before
        constexpr units::Seconds kTopHold { 3 };           ///< A drop tower's train is held at the top
        constexpr units::Acceleration kStationBrake { 3 }; ///< A station's brakes slow an arriving train by. Chosen by eye
        constexpr units::Pace kStationCreep { 0.5f };      ///< An arriving train is brought the last of the way in at. Chosen by eye
        constexpr units::Distance kStationRamp { 4 };      ///< Over its last this, a train rolling back into the station slows in step with the room left. Approximation: a reverse coaster coming home, watched in the original game
        constexpr f32 kStationLeast = 0.2f;                ///< Of the station's speed, the least it is slowed to on that ramp. Approximation, likewise
        constexpr units::Acceleration kStationTyres { 4 }; ///< The station's tyres speed up a train slower than the station's speed by. Measured: a train in the original game moving up 3 m behind another in a little over a second
        constexpr units::Pace kSlideLeave { 1 };           ///< A pool slide's car is eased off its platform at. Measured: a car setting off in a saved park
        constexpr units::Acceleration kSlideEase { 4 };    ///< It is eased up to that by. Chosen by eye
        constexpr units::Pace kWadeSpeed { 2.9f };         ///< A slide's car is carried through the pool at on its way back to its lift. Measured: a car of a tested slide in the original game
        constexpr units::Acceleration kWadeDrag { 40 };    ///< The water slows a faster car by, down to that. Measured likewise: 13 m/s down to 3 in 2 m
        constexpr units::Acceleration kJetPull { 15 };     ///< Booster jets push a car over them by. Chosen by eye
        constexpr f32 kBlockBrakeEnd = 2;                  ///< Chosen by eye: a block brake run's last piece grips a car this many times harder, so a fast train is down to the run's speed by its end
        constexpr units::Pace kCapCrawl { 2.5f };          ///< A train off any chain is eased up a rotating tower's cap at, slowed to it if faster. Chosen: a slow, steady climb
        constexpr units::Seconds kLiftPause { 2 };         ///< A lift's car stands before it sets off, and before it lets its train go
        constexpr units::Distance kBoardShort { 0.5f };    ///< Short of the far end of a lift car's track, a train boarding it stops. Chosen by eye
        constexpr units::Distance kLiftEase { 2 };         ///< Within this of either end of its climb, a lift's car goes the slower the nearer it is to that end
        constexpr units::Pace kLiftCreep { 0.2f };         ///< A lift's car keeps up at its ends
        /// Radians a slide's car swings up its trough's wall to go over a rim. The rims are the piece's rails,
        /// level with the track's line the car swings from, so it goes over once swung out level with them.
        // shortcut: every piece's rims are taken as level with its line, upgrade when each piece's own rails are read.
        constexpr f32 kRim = std::numbers::pi_v<f32> / 2;

        constexpr units::PerSecond kWaterDrag { 1.5f }; ///< How fast a car afloat slows. Chosen by eye
        constexpr units::Distance kSink { 1 };          ///< A car afloat sinks in its last second, out of sight. Chosen by eye
        constexpr units::Seconds kSettle { 0.5f };      ///< A car come down nose first takes to lie level afloat. Chosen by eye

        constexpr f32 kRollBackHold = 1.5f; ///< A launch stretch slows a train rolling back this much harder than evenly to its launch speed's worth over the room left. Approximation: a reverse coaster coming home, watched in the original game

        usize point_at(const Coaster* c, f32 d)
        {
            const auto after = std::ranges::upper_bound(c->distance, d);
            return static_cast<usize>(std::clamp<std::ptrdiff_t>(after - c->distance.begin() - 1, 0, static_cast<std::ptrdiff_t>(c->distance.size()) - 2));
        }

        bool two_ends(const Coaster* c)
        {
            return c->shuttle != Shuttle::None || !c->closed;
        }

        /// `d` brought round onto the track, or held at its ends when it has two.
        f32 wrap(const Coaster* c, f32 d)
        {
            const f32 length = c->length();
            if (two_ends(c))
                return std::clamp(d, 0.0f, length);
            return std::fmod(std::fmod(d, length) + length, length);
        }

        /// The track's height `d` along, round again past either end of a circuit.
        f32 height_at(const Coaster* c, f32 d)
        {
            d = wrap(c, d);
            const usize i = point_at(c, d);
            const f32 span = c->distance[i + 1] - c->distance[i];
            return std::lerp(c->height[i], c->height[i + 1], span > 0 ? (d - c->distance[i]) / span : 0.0f);
        }
    } // namespace

    glm::vec3 track_point(const Coaster* c, f32 d)
    {
        if (c->distance.size() < 2 || c->points.size() != c->distance.size())
            return { 0, c->distance.size() < 2 ? 0 : height_at(c, d), 0 };
        d = wrap(c, d);
        const usize i = point_at(c, d);
        const f32 span = c->distance[i + 1] - c->distance[i];
        return glm::mix(c->points[i], c->points[i + 1], span > 0 ? (d - c->distance[i]) / span : 0.0f);
    }

    glm::vec3 track_up(const Coaster* c, f32 d)
    {
        if (c->distance.size() < 2 || c->ups.size() != c->distance.size())
            return { 0, 1, 0 };
        d = wrap(c, d);
        const usize i = point_at(c, d);
        const f32 span = c->distance[i + 1] - c->distance[i];
        const glm::vec3 up = glm::mix(c->ups[i], c->ups[i + 1], span > 0 ? (d - c->distance[i]) / span : 0.0f);
        return glm::length(up) > 1e-6f ? glm::normalize(up) : glm::vec3(0, 1, 0);
    }

    glm::vec3 track_way(const Coaster* c, f32 d)
    {
        if (c->distance.size() < 2 || c->points.size() != c->distance.size())
            return { 0, 0, 1 };
        const usize i = point_at(c, wrap(c, d));
        const glm::vec3 run = c->points[i + 1] - c->points[i];
        return glm::length(run) > 0 ? glm::normalize(run) : glm::vec3(0, 0, 1);
    }

    Felt felt(const Coaster* c)
    {
        if (c->lifted)
            return { }; // Carried up a tower, sitting as if standing still

        // The track's way and its bend from points a little either side, so the corners between its points do
        // not jolt: the turn's pull into the bend at the train's speed. A push along the track is felt along
        // it, so neither up through the seats nor across them.
        constexpr f32 kReach = 2; // Either side
        const glm::vec3 here = track_point(c, c->at);
        const glm::vec3 ahead = track_point(c, c->at + kReach);
        const glm::vec3 behind = track_point(c, c->at - kReach);
        const glm::vec3 chord = ahead - behind;
        const glm::vec3 way = glm::length(chord) > 0 ? glm::normalize(chord) : track_way(c, c->at);
        const glm::vec3 bend = (ahead - 2.0f * here + behind) / (kReach * kReach);
        // What riders feel: the train's acceleration less gravity's, up through their seats and across them.
        const glm::vec3 pull = bend * c->speed * c->speed + glm::vec3(0, kGravity.value, 0);
        const glm::vec3 lean = glm::cross(track_up(c, c->at), way);
        const glm::vec3 across = glm::length(lean) > 1e-6f ? glm::normalize(lean) : glm::vec3(1, 0, 0);
        const glm::vec3 up = glm::cross(way, across);
        return { .vertical = glm::dot(pull, up) / kGravity.value, .lateral = glm::dot(pull, across) / kGravity.value, .slope = way.y };
    }

    void record(LapRecorder* lap, const Coaster* c, f32 seconds)
    {
        // Carried on a lift's car, from the stop aboard till it is let go, a train is not under way on the track: the
        // car's climb adds to neither the lap's time nor its length.
        const bool carried = c->lifted && c->lifted->phase != LiftPhase::Boarding && c->lifted->phase != LiftPhase::Leaving;
        if (seconds <= 0 || c->speed == 0 || carried)
            return;
        lap->under_way += seconds;
        const Felt forces = felt(c);
        const glm::vec3 here = track_point(c, c->at);
        if (const bool upside_down = track_up(c, c->at).y < 0; upside_down != lap->upside_down)
            lap->inversions += std::exchange(lap->upside_down, upside_down) ? 0 : 1;
        if (const bool lifting = chain_at(c, c->at); lifting != lap->lifting)
            lap->lift_hills += std::exchange(lap->lifting, lifting) ? 0 : 1;
        lap->seconds += seconds;
        lap->speed_sum += std::abs(c->speed) * seconds;
        lap->height_sum += here.y * seconds;
        lap->vertical_sum += forces.vertical * kGravity.value * seconds;
        lap->lateral_sum += forces.lateral * kGravity.value * seconds;
        constexpr f32 kSample = 1.0f / static_cast<f32>(save::model::kGraphSamplesPerSecond);
        if (lap->seconds < kSample)
            return;
        // A step longer than a sample gives a sample for each one it covers, so a lap's samples keep its time.
        const f32 speed = lap->speed_sum / lap->seconds, height = lap->height_sum / lap->seconds, vertical = lap->vertical_sum / lap->seconds, lateral = lap->lateral_sum / lap->seconds;
        for (; lap->seconds >= kSample; lap->seconds -= kSample)
        {
            lap->speed.push_back(speed);
            lap->altitude.push_back(height);
            lap->vertical.push_back(vertical);
            lap->lateral.push_back(lateral);
        }
        lap->speed_sum = speed * lap->seconds;
        lap->height_sum = height * lap->seconds;
        lap->vertical_sum = vertical * lap->seconds;
        lap->lateral_sum = lateral * lap->seconds;
    }

    save::model::RideGraphs end_lap(LapRecorder* lap)
    {
        const auto newest_first = [](const std::vector<f32>& v) {
            const usize kept = std::min(v.size(), kLapSamples);
            return std::vector<f32>(v.rbegin(), v.rbegin() + static_cast<std::ptrdiff_t>(kept));
        };
        save::model::RideGraphs out { .speed = newest_first(lap->speed), .altitude = newest_first(lap->altitude), .vertical_g = newest_first(lap->vertical), .lateral_g = newest_first(lap->lateral) };
        *lap = { };
        return out;
    }

    save::model::TestResults lap_results(const LapRecorder* lap)
    {
        constexpr f32 kSample = 1.0f / static_cast<f32>(save::model::kGraphSamplesPerSecond);
        save::model::TestResults t { .inversion_count = lap->inversions, .lift_hill_count = lap->lift_hills, .valid = !lap->speed.empty() };
        if (!t.valid)
            return t;
        for (const f32 v : lap->speed)
        {
            t.max_speed = std::max(t.max_speed, v);
            t.ride_length.value += v * kSample;
        }
        t.ride_time = { static_cast<f32>(lap->speed.size()) * kSample };
        t.average_speed = t.ride_length.value / t.ride_time.value;
        for (const f32 v : lap->vertical)
        {
            t.max_positive_vertical = std::max(t.max_positive_vertical, v - kGravity.value);
            t.max_negative_vertical = std::min(t.max_negative_vertical, v - kGravity.value);
            // Pressed into their seats by less than nothing: lifted off them.
            t.air_time.value += v < 0 ? kSample : 0;
        }
        for (const f32 v : lap->lateral)
            t.max_lateral = std::max(t.max_lateral, std::abs(v));
        // A drop runs from the highest point since the track last rose down to where it rises again.
        const auto end_drop = [&](f32 top, f32 bottom) {
            if (top - bottom < kSmallestDrop.value)
                return;
            ++t.drop_count;
            t.highest_drop.value = std::max(t.highest_drop.value, top - bottom);
        };
        for (usize i = 1, top = 0; i < lap->altitude.size(); ++i)
        {
            if (lap->altitude[i] > lap->altitude[i - 1])
            {
                end_drop(lap->altitude[top], lap->altitude[i - 1]);
                top = i;
            }
            else if (i + 1 == lap->altitude.size())
                end_drop(lap->altitude[top], lap->altitude[i]);
        }
        return t;
    }

    std::vector<Wreck> thrown_cars(const Coaster* c, random::RandomState* dice, bool tumbling)
    {
        /// A car's body is this much of its shape's size. Chosen by eye: a car's corners are rounded and its seats
        /// open, so it lies a little sunk in the ground rather than propped up on the corners of its bounds.
        constexpr f32 kBodyShare = 0.75f;
        /// Where a car's shape is not known, it is taken this wide and tall. Chosen by eye: a coaster car's size.
        constexpr glm::vec2 kCarSize { 1.6f, 1.4f };
        /// Every car weighs this. Chosen: about a coaster car with its riders; only how far a blast pushes it hangs
        /// on it.
        constexpr units::Mass kCarWeight { 1000 };
        /// Its grip on what it lands on. Chosen by eye: about steel's rub on earth, so a wreck slides a few car
        /// lengths, not across the park.
        constexpr f32 kCarGrip = 0.5f;
        constexpr units::PerSecond kCarDrag { 0.06f };    ///< Chosen by eye: a heavy car slowed little by the air
        constexpr units::PerSecond kWaterDrag { 3 };      ///< Chosen by eye: water stops it within a car's length
        constexpr units::Pace kJitter { 0.25f };          ///< Chosen by eye: each car leaves a little off the others' way
        constexpr units::Distance kTurnMeasured { 0.5f }; ///< Chosen: how far along the track its turning is measured
        /// Chosen by eye: a car this far from where it left the track is clear of it, its station and its supports.
        /// Till then it passes through what stands in the park.
        constexpr units::Distance kClear { 4 };
        /// Chosen: added to its speed when that time is reckoned, so a car crawling off the track's end is not let
        /// through for ever.
        constexpr units::Pace kClearSlowest { 0.5f };
        const auto spread = [&] { return static_cast<f32>(random::between(dice, -1.0, 1.0)); };
        const usize cars = static_cast<usize>(std::max(c->cars, 1));
        const f32 car = c->train_length / static_cast<f32>(cars);
        std::vector<Wreck> thrown;
        for (usize k = 0; k < cars; ++k)
        {
            const f32 d = c->at - (static_cast<f32>(k) + 0.5f) * car;
            const glm::vec3 from = track_point(c, d);
            if (!tumbling)
            {
                const glm::vec3 spin = glm::vec3(spread(), spread(), spread()) * kTuning.crashes.tumble.value;
                thrown.push_back({ .at = from, .from = from, .velocity = track_way(c, d) * c->speed, .spin = spin, .ghost = c->ghost });
                continue;
            }
            // How the car sits on the track here and a little on, from which it keeps turning as the track turned it.
            const auto sitting = [c](f32 along) {
                const glm::vec3 way = track_way(c, along);
                const glm::vec3 across = glm::cross(track_up(c, along), way);
                const glm::vec3 side = glm::length(across) > 0.001f ? glm::normalize(across) : glm::vec3(1, 0, 0);
                return glm::quat_cast(glm::mat3(side, glm::cross(way, side), way));
            };
            const glm::quat turn = sitting(d);
            const glm::quat on = sitting(d + kTurnMeasured.value) * glm::conjugate(turn);
            // Twice the turn's vector part is its axis times its angle, near enough for the little turn over that stretch.
            const glm::vec3 spin = glm::vec3(on.x, on.y, on.z) * ((on.w < 0 ? -2.0f : 2.0f) * c->speed / kTurnMeasured.value);
            const auto [low, high] = c->car_bounds.value_or(std::array { glm::vec3(-kCarSize.x / 2, 0, -car / 2), glm::vec3(kCarSize.x / 2, kCarSize.y, car / 2) });
            physics::Body body = physics::box(from + turn * glm::vec3(0, (low.y + high.y) / 2, 0), turn, (high - low) * (kBodyShare / 2), kCarWeight);
            body.grip = kCarGrip;
            body.drag = kCarDrag;
            body.water_drag = kWaterDrag;
            body.grace = { kClear.value / (std::abs(c->speed) + kClearSlowest.value) };
            const glm::vec3 velocity = track_way(c, d) * c->speed + glm::vec3(spread(), spread(), spread()) * kJitter.value;
            physics::set_moving(&body, velocity, spin);
            const physics::Frame start = physics::frame_of(&body);
            thrown.push_back({ .at = start.at, .from = from, .velocity = velocity, .spin = spin, .ghost = c->ghost, .body = std::move(body), .start = start });
        }
        return thrown;
    }

    bool chain_at(const Coaster* c, f32 at)
    {
        if (c->distance.size() < 2 || c->length() <= 0)
            return false;
        const Stretch k = c->kinds[point_at(c, wrap(c, at))];
        return k == Stretch::Chain || k == Stretch::Lift;
    }

    std::vector<Carriage> carriages_of(const Coaster* c)
    {
        std::vector<Carriage> out;
        for (const Lift& lift : c->lifts)
            out.push_back({ .at = { lift.from }, .was_at = { lift.from } });
        return out;
    }

    void lower_carriages(const Coaster* c, std::span<Carriage> carriages, f32 seconds)
    {
        for (usize l = 0; l < carriages.size() && l < c->lifts.size(); ++l)
        {
            Carriage& car = carriages[l];
            car.was_at = car.at;
            if (car.state != CarriageState::Lowering)
                continue;
            car.at.value = std::max(car.at.value - c->lifts[l].down.value * seconds, c->lifts[l].from);
            if (car.at.value <= c->lifts[l].from)
                car.state = CarriageState::Waiting;
        }
    }

    bool on_chain(const Coaster* c)
    {
        return chain_at(c, c->at) || chain_at(c, c->at - c->train_length);
    }

    bool fly(Flight* f, f32 seconds)
    {
        // Across the ground it goes straight on, so stopping it at its reach is the same in any steps.
        const auto stopped = [f] {
            const glm::vec2 across { f->at.x - f->from.x, f->at.z - f->from.z };
            if (glm::length(across) <= f->reach.value)
                return;
            const glm::vec2 kept = glm::normalize(across) * f->reach.value;
            f->at.x = f->from.x + kept.x;
            f->at.z = f->from.z + kept.y;
            f->velocity.x = f->velocity.z = 0;
        };
        f->off.value += seconds;
        if (!f->afloat)
        {
            const f32 down = f->at.y - f->water;
            // Down on its water within the step: at the moment the fall from its height takes.
            const f32 t = (f->velocity.y + std::sqrt(f->velocity.y * f->velocity.y + 2 * kGravity.value * std::max(down, 0.0f))) / kGravity.value;
            const f32 flown = std::min(t, seconds);
            f->at += f->velocity * flown + glm::vec3(0, -kGravity.value / 2 * flown * flown, 0);
            f->velocity.y -= kGravity.value * flown;
            stopped();
            if (flown < t)
                return f->off.value < kGone.value;
            f->at.y = f->water;
            f->velocity.y = 0;
            f->afloat = units::Seconds { };
            seconds -= flown;
        }
        f->afloat->value += seconds;
        const f32 drift = (1 - math::exp(-kWaterDrag.value * seconds)) / kWaterDrag.value;
        f->at += f->velocity * drift;
        f->velocity *= math::exp(-kWaterDrag.value * seconds);
        stopped();
        f->at.y = f->water - kSink.value * std::max(f->off.value - (kGone.value - 1), 0.0f);
        return f->off.value < kGone.value;
    }

    glm::mat4 flown(const Flight* f, const glm::mat4* place)
    {
        // Nose along the way it flies, as if no wall stopped it, then levelling off once afloat. With nothing
        // stored but how it left, so it turns the same between steps as at them.
        const glm::vec3 level = glm::length(glm::vec2(f->way.x, f->way.z)) > 1e-3f ? glm::normalize(glm::vec3(f->way.x, 0, f->way.z)) : f->way;
        const f32 fallen_for = f->afloat ? f->off.value - f->afloat->value : f->off.value;
        const glm::vec3 fall = f->way * f->speed.value - glm::vec3(0, kGravity.value * fallen_for, 0);
        const glm::vec3 nose = glm::length(fall) > 1e-3f ? glm::normalize(fall) : level;
        const glm::vec3 to = f->afloat ? glm::normalize(glm::mix(nose, level, std::min(f->afloat->value / kSettle.value, 1.0f)) + level * 1e-3f) : nose;
        const glm::vec3 axis = glm::cross(f->way, to);
        const f32 turn = math::atan2(glm::length(axis), glm::dot(f->way, to));
        const glm::mat4 turned = glm::length(axis) > 1e-6f ? math::rotation(turn, glm::normalize(axis)) : glm::mat4(1.0f);
        return glm::translate(glm::mat4(1.0f), f->at) * turned * glm::translate(glm::mat4(1.0f), -f->from) * *place;
    }

    namespace
    {
        enum class Going : u8
        {
            Standing, ///< Its cars' parts are thrown no way, whatever speed it kept: they only hang
            Moving,
        };

        /// Swings or spins each car's part on by `dt`, from how its car turns where it is in the train and how the
        /// train has sped up since they last moved.
        void swing_cars(Coaster* c, f32 dt, Going going)
        {
            const bool moving = going == Going::Moving;
            constexpr f32 kReach = 2; // Either side the bend is taken over, as in felt()
            const f32 speed = moving ? c->speed : 0.0f;
            const f32 along = moving && dt > 0 ? (speed - c->swung_speed) / dt : 0.0f;
            c->swung_speed = speed;
            const auto cars = static_cast<usize>(std::max(c->cars, 1));
            c->swings.resize(c->swinging ? cars : 0);
            c->spins.resize(c->spinning ? cars : 0);
            const f32 spacing = c->train_length / static_cast<f32>(cars);
            for (usize k = 0; k < cars; ++k)
            {
                const f32 d = c->at - (static_cast<f32>(k) + 0.5f) * spacing;
                const glm::vec3 here = track_point(c, d);
                const glm::vec3 ahead = track_point(c, d + kReach);
                const glm::vec3 behind = track_point(c, d - kReach);
                const glm::vec3 way = glm::length(ahead - behind) > 0 ? glm::normalize(ahead - behind) : track_way(c, d);
                const glm::vec3 bend = (ahead - 2.0f * here + behind) / (kReach * kReach);
                const glm::vec3 side = glm::cross(track_up(c, d), way);
                const glm::vec3 x = glm::length(side) > 1e-6f ? glm::normalize(side) : glm::vec3(1, 0, 0);
                const glm::mat3 axes(x, glm::cross(way, x), way);
                const glm::vec3 acceleration = bend * speed * speed + way * along;
                const auto piece = std::ranges::upper_bound(c->piece_starts, wrap(c, d)) - c->piece_starts.begin() - 1;
                if (c->swinging)
                {
                    const Stretch under = c->kinds[point_at(c, wrap(c, d))];
                    const bool stop = chain_at(c, d) || under == Stretch::Station || under == Stretch::Brake || under == Stretch::BlockBrake;
                    // A part the track turns is turned to its piece's angle by the time its car leaves the piece the
                    // way it goes, at its speed, but for a crawl (chosen as a guard) that would leave it no time.
                    TrackTurn turn;
                    if (const auto p = static_cast<usize>(std::max<std::ptrdiff_t>(piece, 0)); c->swinging->turned_by_track && p < c->car_turns.size())
                    {
                        constexpr units::Pace kCrawl { 0.01f };
                        const f32 leaves = speed > 0 ? (p + 1 < c->piece_starts.size() ? c->piece_starts[p + 1] : c->length()) : c->piece_starts[p];
                        turn = { .to = c->car_turns[p], .left = { std::abs(leaves - wrap(c, d)) / std::max(std::abs(speed), kCrawl.value) } };
                    }
                    const SwingCar swing_car { .axes = axes, .acceleration = acceleration, .speed = { std::abs(speed) }, .ground = stop ? SwingGround::Stop : SwingGround::Track, .turn = turn };
                    swing_on(&c->swings[k], &*c->swinging, &swing_car, dt);
                }
                if (c->spinning)
                {
                    // On a station with its train's front there too, the train is pulling in, or stopped; with its
                    // front gone on, it is leaving, and its cars spin freely again.
                    const bool station = c->kinds[point_at(c, wrap(c, d))] == Stretch::Station;
                    const bool pulling_in = station && c->kinds[point_at(c, wrap(c, c->at))] == Stretch::Station;
                    const SpinGround ground = station && speed == 0 ? SpinGround::Station : pulling_in ? SpinGround::Stopping : chain_at(c, d) ? SpinGround::Chain : SpinGround::Track;
                    // The car's heading turns about its up as fast as its way bends at its speed.
                    const units::TurnRate turning { speed * glm::dot(glm::cross(way, bend), axes[1]) };
                    const auto push = piece >= 0 && static_cast<usize>(piece) < c->spin_pushes.size() ? c->spin_pushes[static_cast<usize>(piece)] : std::nullopt;
                    const SpinCar spin_car { .axes = axes, .acceleration = acceleration, .turning = turning, .ground = ground, .push = push };
                    spin_on(&c->spins[k], &*c->spinning, &spin_car, dt);
                }
            }
        }
    } // namespace

    bool drive(Coaster* c, f32 seconds, f32 room, std::span<Carriage> carriages)
    {
        // 1. Not running, or with no track to run on, it stands.
        if (!c->running || c->distance.size() < 2 || c->length() <= 0)
        {
            c->rolled_from.reset(); // Set down at its start again by its owner, it has not rolled back from where it was
            // Standing, its cars' parts swing down to rest.
            for (f32 left = seconds; (c->swinging || c->spinning) && c->distance.size() >= 2 && left > 0; left -= kStep.value)
                swing_cars(c, std::min(left, kStep.value), Going::Standing);
            return false;
        }
        // A tower's car ridden up and down is carried, not driven.
        if (c->shuttle == Shuttle::UpAndDown)
            return drive_up_and_down(c, seconds);

        // How far on round the track `to` is from `from`.
        const auto ahead_of = [&](f32 from, f32 to) { return std::fmod(std::fmod(to - from, c->length()) + c->length(), c->length()); };
        // A lift with a car of its own: one known, and long enough to carry a train.
        const auto carried = [&](usize l) { return l < carriages.size() && c->lifts[l].carried.value > 0; };
        // The front moved on to `to` while the car carries it, as far on round the track as it went.
        const auto carried_to = [&](f32 to) {
            const f32 by = ahead_of(c->at, to);
            c->travelled += by;
            room -= by;
            c->at = to;
        };

        // 2. How far it was aboard a lift's car. Short of a lift whose car is away, it waits for the car to be back down.
        if (c->lifted)
            c->lifted->was_aboard = c->lifted->aboard;
        if (!c->lifted && c->shuttle == Shuttle::None)
            for (usize l = 0; l < c->lifts.size(); ++l)
                if (carried(l) && carriages[l].state != CarriageState::Waiting)
                    room = std::min(room, ahead_of(c->at, c->lifts[l].entry));

        // 3. A shuttle's push on each pass; set off, it gets its first.
        const bool open = c->shuttle != Shuttle::None;
        const bool tower = c->shuttle == Shuttle::Tower || c->shuttle == Shuttle::Drop;
        const auto station_at = [&](f32 d) { return c->kinds[point_at(c, wrap(c, d))] == Stretch::Station; };
        // The push a shuttle's train gets as it sets off (pass 0) and on each pass after, before its last: going up
        // for a tower, the way it is moving for a swing.
        const auto push_on = [&](i32 pass, f32 way) {
            const f32 full = c->launch_speed.value_or(0);
            const auto k = static_cast<f32>(pass);
            switch (c->shuttle)
            {
                case Shuttle::Back:
                    // Without a launch, as up a reverse lift hill, eased off backwards for the chain to take it.
                    return pass == 0 ? -c->launch_speed.value_or(c->station_speed) : 0.0f;
                case Shuttle::Swing:
                    return std::copysign(full * std::min({ 1.0f, (k + 1) / kBuildUp, (static_cast<f32>(c->passes) - k) / kBuildUp }), way);
                case Shuttle::Impulse:
                    return std::copysign(full, way);
                case Shuttle::Tower:
                case Shuttle::Drop:
                    return full * math::pow(kBounce, k);
                case Shuttle::None:
                case Shuttle::UpAndDown:
                    break;
            }
            return 0.0f;
        };
        if (open && c->travelled == 0)
        {
            c->passed = 0;
            c->push = push_on(0, 1);
            c->pushed = { };
            c->held = { };
        }

        // 4. The run, step by step, till the time is spent or it stops.
        // How far it has come from the station it last set off from: any of its stations sends a train off alike.
        const auto off_platform = [c] { return c->travelled - (c->next_stop > 0 ? c->stops[c->next_stop - 1] : 0.0f); };
        for (f32 done = 0; seconds - done > 1e-6f;)
        {
            // 1. The step, and its cars' parts swing. A launch off the platform is over in a fraction of a second:
            // stepped finely, so how fast the train leaves does not hang on where the steps fall.
            const bool launching = c->launch_speed && !open && !c->launched && off_platform() < c->train_length;
            const f32 dt = std::min(seconds - done, launching ? kLaunchStep.value : kStep.value);
            done += dt;
            if (c->swinging || c->spinning)
                swing_cars(c, dt, Going::Moving);

            // 2. On a lift: rolled to a stop on its car's track, carried up, held at the top for the block ahead, then
            // let go to roll off under gravity, till its front is off the car's track and the track takes it.
            if (c->lifted && c->lifted->lift < c->lifts.size() && carried(c->lifted->lift))
            {
                LiftRide& ride = *c->lifted;
                const Lift& lift = c->lifts[ride.lift];
                Carriage& car = carriages[ride.lift];
                const auto pause = [&](LiftPhase next) {
                    c->speed = 0;
                    ride.paused.value += dt;
                    if (ride.paused >= kLiftPause)
                    {
                        ride.phase = next;
                        ride.paused = { };
                    }
                };
                bool held = true;
                switch (ride.phase)
                {
                    case LiftPhase::Boarding:
                    {
                        const f32 stop = std::max(lift.carried.value - kBoardShort.value, 0.0f);
                        const f32 most = std::max(std::sqrt(2 * kStationBrake.value * std::max(stop - ride.aboard.value, 0.0f)), kStationCreep.value);
                        c->speed = std::clamp(c->speed, std::min(c->station_speed, most), most);
                        ride.aboard.value = std::min(ride.aboard.value + c->speed * dt, stop);
                        if (ride.aboard.value >= stop - kArrived)
                        {
                            c->speed = 0;
                            ride.phase = LiftPhase::Engaging;
                        }
                        break;
                    }
                    case LiftPhase::Engaging:
                        pause(LiftPhase::Rising);
                        break;
                    case LiftPhase::Rising:
                    {
                        const f32 left = lift.to - car.at.value;
                        const f32 end = std::min(car.at.value - lift.from, left);
                        c->speed = std::max(lift.up.value * std::clamp(end, 0.0f, kLiftEase.value) / kLiftEase.value, kLiftCreep.value);
                        car.at.value += std::min(c->speed * dt, left);
                        if (car.at.value >= lift.to - kArrived)
                        {
                            car.at.value = lift.to;
                            c->speed = 0;
                            ride.phase = LiftPhase::AtTop;
                        }
                        carried_to(car.at.value);
                        break;
                    }
                    case LiftPhase::AtTop:
                        c->speed = 0;
                        if (room > kArrived)
                            ride.phase = LiftPhase::Releasing;
                        break;
                    case LiftPhase::Releasing:
                        pause(LiftPhase::Leaving);
                        break;
                    case LiftPhase::Leaving:
                        // Tipped over, it rolls off the car's track as steeply as that points down, at least as
                        // fast as a station sends a train off; its last car off it, the track takes it. Till then the
                        // cars still on the car's track hang from it as it points, not along the tower's rails.
                        if (ride.aboard.value - c->train_length >= lift.carried.value)
                        {
                            held = false;
                            break;
                        }
                        c->speed = std::max(c->speed + kGravity.value * lift.drop * dt, c->station_speed);
                        ride.aboard.value += c->speed * dt;
                        if (ride.aboard.value > lift.carried.value)
                            carried_to(lift.to + ride.aboard.value - lift.carried.value);
                        held = true;
                        break;
                }
                if (held)
                    continue;
            }

            // 3. What it is on, and whether it stalled.
            const Stretch under = c->kinds[point_at(c, c->at)];
            const bool chained = on_chain(c);
            // Its last time in, a shuttle's train is taken by the station's tyres as soon as either end is on it.
            const bool home = open && c->passed >= c->passes && (station_at(c->at) || station_at(c->at - c->train_length));
            // Rolling back to where it set off with its tail on the platform: the station takes it from there.
            const bool backing_in = !open && two_ends(c) && c->launched && c->speed < 0 && c->travelled < c->train_length && station_at(c->at - c->train_length);
            // Told once for each place, and only on plain track the train is free to move on: brakes, launches and a
            // train held up by the one ahead are no fault of the track's shape.
            const auto stall_at = [&](f32 at) {
                // Plain track a train's length either way, every stretch of it however short: a train waiting by a
                // platform, brake or lift stands still too. A stall is a place past where trains set off.
                bool plain = true;
                for (f32 x = at - c->train_length; plain && x <= at + c->train_length;)
                {
                    constexpr f32 kOnward = 0.01f; // Metres past a stretch's end the look goes on from, so it always moves
                    const f32 d = wrap(c, x);
                    const usize i = point_at(c, d);
                    plain = c->kinds[i] == Stretch::Plain;
                    x += std::max(c->distance[i + 1] - d, kOnward);
                }
                if (plain && !c->stalls_by_design && !c->held_up && ahead_of(c->start, at) > kSetOff.value && room > kArrived && std::ranges::none_of(c->stalls_told, [&](f32 d) { return std::abs(d - at) < kStallSame.value; }))
                {
                    c->stalled = at;
                    c->stalls_told.push_back(at);
                }
            };
            // A stall is also a train rolled back a metre from a rise it could not top. Rolling back is a
            // shuttle's and a launched train's way home, but no other's.
            if (c->speed >= 0 || c->shuttle != Shuttle::None || c->launch_speed)
                c->rolled_from.reset();
            else if (c->speed < -kCrawl.value && !c->rolled_from)
                c->rolled_from = c->at;
            if (c->rolled_from && *c->rolled_from - c->at > kRolledBack.value)
            {
                stall_at(*c->rolled_from);
                c->rolled_from = -std::numeric_limits<f32>::infinity(); // Told for this roll back, none more till it stops
            }

            // 4. Its speed: set, or from the slope, the pushes and the losses, then the station, chains, brakes and
            // boosters.
            if (c->fixed_speed)
                c->speed = *c->fixed_speed;
            else
            {
                // Pulled down the slope between the train's ends; held back, the way it goes, by rolling, as much as
                // its cars press on the rails, and by the air. Stopped, or stopping, it stays so while its grip on the
                // rails outholds the slope's pull: friction never turns a train round, nor stops one on its own.
                const f32 back = c->at - c->train_length;
                const f32 slope = std::clamp((height_at(c, c->at) - height_at(c, back)) / c->train_length, -1.0f, 1.0f);
                const i32 pressing = std::max(c->cars, 1);
                f32 press = 0;
                for (i32 k = 0; k < pressing; ++k)
                    press += std::abs(track_up(c, c->at - (static_cast<f32>(k) + 0.5f) * c->train_length / static_cast<f32>(pressing)).y);
                const f32 grip = kGravity.value * (c->ups.empty() ? std::sqrt(1 - slope * slope) : press / static_cast<f32>(pressing));
                // Each car on plain track is pushed as its piece gives while the train's speed is in the push's range;
                // over level water, faster than the flow, held back by it. A ride's own flow pushes and holds alike on
                // all its water.
                f32 pushed = 0;
                // Of the pieces' own pushes: their sum, and the edge of the speeds they push in, the way they push.
                f32 piece_pushed = 0;
                f32 rise_to = -std::numeric_limits<f32>::infinity();
                f32 fall_to = std::numeric_limits<f32>::infinity();
                for (i32 k = 0; k < pressing && c->mass.value > 0; ++k)
                {
                    const f32 x = wrap(c, c->at - (static_cast<f32>(k) + 0.5f) * c->train_length / static_cast<f32>(pressing));
                    const auto piece = std::ranges::upper_bound(c->piece_starts, x) - c->piece_starts.begin() - 1;
                    if (piece < 0 || static_cast<usize>(piece) >= c->pushes.size() || c->kinds[point_at(c, x)] != Stretch::Plain)
                        continue;
                    const auto at = static_cast<usize>(piece);
                    const bool flowing = c->flow && at < c->water.size() && c->water[at];
                    if (flowing && c->speed < c->flow->speed)
                        pushed += c->flow->force / c->mass.value;
                    if (flowing && at < c->level.size() && c->level[at] && std::abs(c->speed) > c->flow->speed)
                        pushed -= std::copysign(c->flow->hold, c->speed) / c->mass.value;
                    if (flowing && c->flow->alone)
                        continue;
                    // Of a piece's pushes over the car only one acts, the last it lists: for how fast the car goes, and
                    // for its water, at a standstill. Two that overlap do not add up.
                    const Push* push = nullptr;
                    const Push* water = nullptr;
                    for (const Push& p : c->pushes[at])
                        if (x >= p.from && x <= p.to)
                        {
                            if (c->speed >= p.least && c->speed <= p.most)
                                push = &p;
                            if (p.least <= 0 && p.most >= 0)
                                water = &p;
                        }
                    if (push != nullptr)
                    {
                        piece_pushed += push->force / c->mass.value;
                        if (push->force > 0)
                            rise_to = std::max(rise_to, push->most);
                        else
                            fall_to = std::min(fall_to, push->least);
                    }
                    if (water != nullptr && water->hold > 0 && !flowing && std::abs(c->speed) > c->water_pace * water->most)
                        pushed -= std::copysign(c->water_hold * water->hold, c->speed) / c->mass.value;
                }
                pushed += piece_pushed;
                const f32 downhill = -kGravity.value * c->gravity * slope + pushed;
                // Launched off the platform, the launch outpulls its grip however small the step.
                const bool held = std::abs(downhill) <= c->resting * c->friction * grip && !launching;
                const f32 losses = c->rolling * c->friction * grip + (c->mass.value > 0 ? c->drag / c->mass.value : 0) * c->speed * c->speed;
                const f32 rolled = c->speed + downhill * dt;
                f32 sped = rolled - std::copysign(losses, c->speed != 0 ? c->speed : downhill) * dt;
                if (const f32 least = std::min(std::abs(rolled), kCoast.value); rolled * c->speed > 0 && std::abs(sped) < least)
                    sped = std::copysign(least, rolled);
                // A piece's push takes the train no further than the edge of the speeds it pushes in, however long the
                // step, so a hard one does not throw it past that edge and back.
                if (piece_pushed > 0)
                    sped = std::min(sped, std::max(rise_to, sped - piece_pushed * dt));
                else if (piece_pushed < 0)
                    sped = std::max(sped, std::min(fall_to, sped - piece_pushed * dt));
                c->speed = held && (std::abs(c->speed) < kAtRest.value || sped * c->speed < 0) ? 0 : sped;
                // A slide's way back to its lift has a chain under the water too, which the water's pace overrides.
                // shortcut: slowed so whether or not a pool is there; upgrade once a run in the original game with no
                // pool joined is known.
                if (std::ranges::any_of(c->wades, [&](const std::array<f32, 2>& w) { return c->at >= w[0] && c->at < w[1]; }))
                    c->speed = std::max(c->speed - kWadeDrag.value * dt, kWadeSpeed.value);
                // A shuttle's chain carries the train either way, the way it is going.
                else if (chained)
                    c->speed = open && c->speed < 0 ? std::min(c->speed, -c->lift_speed) : std::max(c->speed, c->lift_speed);
                else if (home)
                    c->speed = std::copysign(c->station_speed, c->start - c->at);
                else if (backing_in)
                {
                    // Braked to the station's speed, or carried up to it by the tyres; over the last few metres set to
                    // a speed falling with the room left, slowed to it at once or sped up to it by the tyres, to rest
                    // with its front where it set off.
                    if (c->travelled > kStationRamp.value)
                        c->speed = -c->speed > c->station_speed ? std::min(c->speed + c->home_brake * dt, -c->station_speed) : std::max(c->speed - kStationTyres.value * dt, -c->station_speed);
                    else
                    {
                        const f32 eased = std::max(c->station_speed * std::clamp(c->travelled / kStationRamp.value, kStationLeast, 1.0f), kStationCreep.value);
                        c->speed = -std::min(-c->speed > eased ? eased : -c->speed + kStationTyres.value * dt, eased);
                    }
                }
                else if (c->splash_out && c->travelled < c->train_length)
                {
                    // A pool slide's car is eased off its platform, no faster than a walk; the slope takes it from there.
                    if (c->speed < kSlideLeave.value)
                        c->speed = std::min(c->speed + kSlideEase.value * dt, kSlideLeave.value);
                }
                else if (under == Stretch::Station)
                {
                    // A shuttle's train rolls through the station on its passes before the last. Others are carried
                    // through by its tyres and, coming in, slowed with the room left to where they stop.
                    if (!open)
                    {
                        // Round again after this, it is carried on through its own station without stopping.
                        const bool again = c->next_stop >= c->stops.size() && c->passed + 1 < c->passes;
                        const f32 stop = again ? std::numeric_limits<f32>::infinity() : c->next_stop < c->stops.size() ? c->stops[c->next_stop] : c->length();
                        const f32 most = std::max(std::sqrt(2 * kStationBrake.value * std::max(stop - c->travelled, 0.0f)), kStationCreep.value);
                        // The tyres speed up a slower train rather than set it at their speed at once, hard enough
                        // that one setting off has the station's speed by the time its tail is off the platform. One
                        // come in, moving up behind the train ahead, they speed up gently.
                        const f32 least = std::min(c->station_speed, most);
                        const f32 tyres = c->launched ? kStationTyres.value : std::max(kStationTyres.value, c->station_speed * c->station_speed / (2 * std::max(c->train_length, 1.0f)));
                        c->speed = std::min(c->speed < least ? std::min(c->speed + tyres * dt, least) : c->speed, most);
                    }
                }
                else
                {
                    // shortcut: a train stalled in a dip, or on brakes, is pushed on as if by tyres until it outruns
                    // them, upgrade if valleys should roll it back for good. On a circuit one rolling back counts as
                    // stalled; on a track with two ends rolling back is its way home to the station.
                    const f32 pace = two_ends(c) ? std::abs(c->speed) : c->speed;
                    // A stall is all but stopped for a while without a break, the place being where it stopped.
                    const bool was_crawling = c->crawling > kStuck;
                    if (pace < kCrawl.value)
                    {
                        if (c->crawling.value == 0)
                            c->crawl_at = c->at;
                        c->crawling.value += dt;
                    }
                    else
                        c->crawling = { };
                    if (!was_crawling && c->crawling > kStuck)
                        stall_at(c->crawl_at);
                    if (pace < kCrawl.value)
                        c->slow.value += dt;
                    // Setting off with its back still in the station, whatever the track past the platform, the station's
                    // tyres send it off at their speed at once rather than after a stall's wait: so too one that stopped
                    // a hair short of the platform's end and was only started by them before its front came off it.
                    if (pace < c->station_speed && c->speed >= 0 && !open && !c->launched && !c->launch_speed && station_at(c->at - c->train_length))
                        c->slow = std::max(c->slow, kStuck + units::Seconds { dt });
                    if (c->slow > kStuck)
                        c->speed = std::max(c->speed, c->station_speed);
                    if (pace > c->station_speed)
                    {
                        c->slow = { };
                        c->held_up = false;
                    }
                }
                // Each car over a brake slows the train while it is faster than that brake's speed, down to it and
                // no further, whichever way it goes. A brake set to nothing lets it through. Each car over a booster
                // is shoved on by its jets, much harder, while slower than the booster's speed.
                // Block brakes go by what the train is doing there. Come onto them with the block ahead clear, each
                // car over them slows it to their speed, those over the run's last piece harder, and once down to it
                // the train is carried at that speed, whatever the slope, till its front is off the run, where it is
                // let go at exactly that speed. Held for the block ahead, each car over them slows it likewise; let
                // go, or over them after its front is off, each pushes it on while it is slower.
                const i32 cars = std::max(c->cars, 1);
                const f32 car = c->train_length / static_cast<f32>(cars);
                // Held for the block ahead: its front on a run whose end its room does not reach past. Another train
                // further on, beyond a clear block, holds nothing back.
                bool held_back = false;
                if (usize end = point_at(c, c->at); c->kinds[end] == Stretch::BlockBrake)
                {
                    while (end + 2 < c->distance.size() && c->kinds[end + 1] == Stretch::BlockBrake)
                        ++end;
                    held_back = room <= (end + 1 < c->distance.size() ? c->distance[end + 1] : c->length()) - c->at + kArrived;
                }
                f32 pull = 0;
                f32 push = 0;
                f32 least = 0;
                f32 most = 0;
                f32 jets = 0;
                f32 jet_most = 0;
                std::optional<f32> carried_at;
                bool blocked = false;
                for (i32 k = 0; k < cars; ++k)
                {
                    const f32 x = wrap(c, c->at - (static_cast<f32>(k) + 0.5f) * car);
                    const usize i = point_at(c, x);
                    const bool block = c->kinds[i] == Stretch::BlockBrake;
                    const bool jet = c->kinds[i] == Stretch::Booster;
                    if ((!block && !jet && c->kinds[i] != Stretch::Brake) || i >= c->brake_speeds.size() || c->brake_speeds[i] <= 0)
                        continue;
                    if (jet)
                    {
                        if (c->speed < c->brake_speeds[i])
                        {
                            jets += kJetPull.value / static_cast<f32>(cars);
                            jet_most = std::max(jet_most, c->brake_speeds[i]);
                        }
                        continue;
                    }
                    blocked = blocked || block;
                    const bool braking = !block || c->slowing || held_back || open;
                    if (braking && std::abs(c->speed) > c->brake_speeds[i])
                    {
                        // The car is on the run's last piece when the piece after its own is no block brake; with no
                        // pieces known, the run is one piece.
                        const auto piece = std::ranges::upper_bound(c->piece_starts, x) - c->piece_starts.begin();
                        const f32 next = piece > 0 && static_cast<usize>(piece) < c->piece_starts.size() ? c->piece_starts[static_cast<usize>(piece)] : c->length();
                        const bool last = block && c->kinds[point_at(c, wrap(c, next))] != Stretch::BlockBrake;
                        pull += (last ? kBlockBrakeEnd : 1.0f) * c->brake_pull / static_cast<f32>(cars);
                        least = std::max(least, c->brake_speeds[i]);
                    }
                    else if (block && c->slowing && !held_back)
                        carried_at = c->brake_speeds[i];
                    else if (block && !open && !braking && c->speed < c->brake_speeds[i])
                    {
                        push += c->boost_pull / static_cast<f32>(cars);
                        most = std::max(most, c->brake_speeds[i]);
                    }
                }
                if (carried_at)
                    c->speed = *carried_at;
                else if (pull > 0)
                    c->speed = std::copysign(std::max(std::abs(c->speed) - pull * dt, least), c->speed);
                else if (push > 0)
                    c->speed = std::min(c->speed + push * dt, most);
                if (jets > 0)
                    c->speed = std::max(c->speed, std::min(c->speed + jets * dt, jet_most));
                // Held on a block brake for the block ahead to clear, the brakes bring it to a stop where its room
                // runs out.
                if (blocked && std::isfinite(room))
                    c->speed = std::min(c->speed, std::sqrt(2 * c->brake_pull * std::max(room, 0.0f)));
                // A drop tower's train is held where its first climb tops out, then let fall.
                if (c->shuttle == Shuttle::Drop && c->passed == 0 && c->push == 0 && c->travelled > 0 && c->speed <= 0 && c->held < kTopHold)
                {
                    c->speed = 0;
                    c->held.value += dt;
                    continue;
                }
            }

            // 5. Launched: pushed just hard enough to reach the speed as its tail clears the platform it stood on,
            // and on a launch stretch past it as hard as the push from a standing start. A shuttle's push is sized
            // the same way, over a train's length from where it began. The platform pushes only cars whose middle is
            // on it, so the push ends half a car early and a short train leaves short of the speed; it pushes a
            // little harder than evenly, which makes up some of that.
            {
                const f32 off = off_platform();
                const bool platform = !c->launched && off < c->train_length;
                const bool on_platform = platform && off < c->train_length - c->train_length / static_cast<f32>(2 * std::max(c->cars, 1));
                const bool assisted = under == Stretch::Launch || c->kinds[point_at(c, wrap(c, c->at - c->train_length))] == Stretch::Launch;
                f32 target = 0;
                f32 left = c->train_length;
                if (open)
                {
                    target = c->push;
                    left -= c->pushed.value;
                }
                else if (c->launch_speed && (on_platform || (assisted && c->speed >= 0)))
                {
                    target = *c->launch_speed;
                    left -= platform ? off : 0;
                }
                // Rolled back onto its launch stretch, it is not launched again: faster than the station's speed, it is
                // slowed the harder the faster and the nearer it is to where it set off, gently at first and hard just
                // before the station, till its tail is on the platform and the station takes it. Slower, it rolls on.
                else if (c->launch_speed && assisted && c->speed < -c->station_speed && !c->fixed_speed && c->travelled >= c->train_length)
                {
                    const f32 full = *c->launch_speed;
                    const f32 hold = kRollBackHold * std::max(full * full - c->speed * c->speed, 0.0f) / (2 * std::max(c->travelled, kLaunchLeast.value));
                    c->speed = std::min(c->speed + hold * dt, -c->station_speed);
                }
                const f32 way = target < 0 ? -1.0f : 1.0f;
                if (target != 0 && !c->fixed_speed && c->speed * way < std::abs(target))
                {
                    const f32 along = c->speed * way;
                    const f32 from = open || platform ? std::max(along, 0.0f) * std::max(along, 0.0f) : 0.0f;
                    const f32 harder = !open && on_platform ? kLaunchHarder : 1.0f;
                    c->speed = way * std::min(along + harder * (target * target - from) / (2 * std::max(left, kLaunchLeast.value)) * dt, std::abs(target));
                }
            }

            // 6. How far it moves this step, no further than the room ahead.
            // Up a rotating tower's cap it is eased to where the cap holds it, slowed if faster, and held there
            // standing, not under way, till its time is up and the block ahead is clear; let go standing, it is the
            // cap's chain that takes it on. On the way up the chain outpulls the cap's brake, so it climbs at the
            // chain's speed; off any chain it crawls. A turntable holds it likewise, centred on it, while it turns
            // round with the train and for its hold after; let go, the train goes on facing back.
            for (usize k = 0; k < c->caps.size(); ++k)
            {
                const TowerCap& cap = c->caps[k];
                const bool here = c->capped && c->capped->cap == k;
                const f32 stop = cap.stop + (cap.turns ? c->train_length / 2 : 0.0f);
                if (c->at < cap.from || c->at > stop + kArrived)
                {
                    if (here)
                        c->capped.reset();
                    continue;
                }
                if (!here)
                    c->capped = CapStay { .cap = k };
                if (c->capped->let_go)
                    break;
                if (c->at < stop - kArrived)
                {
                    c->speed = std::max(c->speed - c->brake_pull * dt, chained ? std::max(c->lift_speed, kCapCrawl.value) : kCapCrawl.value);
                    room = std::min(room, stop - c->at);
                    break;
                }
                // The block ahead is clear when its room reaches past the end of the stretch it stands on.
                usize end = point_at(c, c->at);
                while (end + 2 < c->distance.size() && c->kinds[end + 1] == c->kinds[end])
                    ++end;
                c->speed = 0;
                c->capped->held.value += dt;
                c->capped->let_go = c->capped->held >= cap.turning + cap.hold && room > c->distance[end + 1] - c->at + kArrived;
                // shortcut: on a turntable each car turns round where it stands, the cars keep their order, as only
                // logs of one car are known to ride one; upgrade if a longer train turns up on one.
                if (c->capped->let_go && cap.turns)
                    c->turned ^= c->cars >= static_cast<i32>(kTurnedCars) ? ~u32 { 0 } : (u32 { 1 } << c->cars) - 1;
                break;
            }
            if (c->capped && c->capped->held.value > 0 && !c->capped->let_go)
                continue;
            // shortcut: with other trains on the track a train never rolls back, as if held by anti-rollback
            // dogs everywhere, so it cannot run into the one behind; upgrade when the train behind gives room too.
            if (std::isfinite(room))
                c->speed = std::max(c->speed, 0.0f);
            f32 moved = c->speed * dt;
            if (moved > room)
            {
                // Held up behind the train in front: stopped in a station, where its riders may get off; elsewhere
                // creeping after it to go on once it moves away. Slowed so, it may fail a rise further on, which is no
                // fault of the track's.
                moved = std::max(room, 0.0f);
                c->speed = under == Stretch::Station ? 0 : std::min(c->speed, kCoast.value);
                c->held_up = true;
            }
            room -= moved;

            // 7. A slide's car swings in its trough as a weight hung from the middle of the swing: gravity, less the
            // share of the turn's pull its car file gives, swings it on along its arc; the wall's friction holds it,
            // enough to stop a slow swing dead; the swing dies down and drifts back to the middle. Swung out past the
            // rails of an open trough, it flies out and crashes, going as fast as it left; a tube holds it in.
            if (c->trough && !c->points.empty())
            {
                const Trough& t = *c->trough;
                constexpr f32 kReach = 2; // Either side the bend is taken over, so corners between points do not jolt
                const f32 d = c->at - c->train_length / 2;
                const glm::vec3 here = track_point(c, d);
                const glm::vec3 bend = (track_point(c, d + kReach) - 2.0f * here + track_point(c, d - kReach)) / (kReach * kReach);
                const glm::vec3 up = track_up(c, d);
                const glm::vec3 across = glm::cross(track_way(c, d), up);
                const glm::vec3 right = glm::length(across) > 1e-6f ? glm::normalize(across) : glm::vec3(1, 0, 0);
                const usize i = point_at(c, wrap(c, d));
                const bool steady = i < c->steady.size() && c->steady[i];
                const glm::vec3 weight = glm::vec3(0, -kGravity.value, 0) - (steady ? glm::vec3(0) : t.pull * bend * c->speed * c->speed);
                const f32 lean = c->lean.value;
                const glm::vec3 hang = right * math::sin(lean) - up * math::cos(lean);
                const glm::vec3 arc = right * math::cos(lean) + up * math::sin(lean);
                // Turned by the pull along its arc times its arm, as a weight its own size.
                f32 rate = c->lean_rate.value + glm::dot(weight, arc) * t.length.value * dt;
                const f32 held = t.friction * std::max(glm::dot(weight, hang), 0.0f) * t.length.value * dt;
                rate = std::abs(rate) <= held ? 0.0f : (rate - std::copysign(held, rate)) * math::exp(-t.damping.value * dt);
                c->lean.value = (lean + rate * dt) * math::exp(-t.centring.value * dt);
                c->lean_rate.value = rate;
                if (std::abs(c->lean.value) > kRim && !(i < c->covered.size() && c->covered[i]))
                {
                    c->crashed = true;
                    c->running = false;
                    c->lean = { };
                    c->lean_rate = { };
                    return false;
                }
            }

            // 8. Run off either end of its track, the train crashes there, going as fast as it left. A tower's train
            // is stopped at its tower's top instead and falls from there, as the saved test results of towers in
            // parks have it fall the whole height of its tower however hard it was launched.
            if (two_ends(c))
            {
                const f32 to = c->at + moved;
                const f32 kept = std::clamp(to, std::min(c->train_length, c->length()), c->length());
                if (kept != to && tower && to > kept)
                {
                    moved = kept - c->at;
                    c->speed = 0;
                }
                else if (kept != to)
                {
                    const bool splash = c->splash_out && to > kept;
                    c->at = kept;
                    c->crashed = !splash;
                    c->splashed = splash;
                    c->running = false;
                    c->lean = { };
                    c->lean_rate = { };
                    return splash;
                }
            }

            // 9. A shuttle's train moves on, through its station on each pass, till its last ends where it set off.
            if (open)
            {
                const f32 from = c->at;
                c->at += moved;
                c->travelled += std::abs(moved);
                if (c->push != 0 && (c->pushed.value += std::abs(moved)) >= c->train_length)
                    c->push = 0;
                // Coming into the station, its leading end first: on a tower, only falling back into it.
                const f32 lead = moved < 0 ? -c->train_length : 0;
                if (moved != 0 && !station_at(from + lead) && station_at(c->at + lead) && (!tower || moved < 0) && ++c->passed < c->passes)
                {
                    if (tower)
                        c->speed = 0; // Braked to a stop on its base, as brakes stop a train here
                    c->push = push_on(c->passed, moved);
                    c->pushed = { };
                }
                // Back where it set off for the last time, its run is over.
                if (c->passed >= c->passes && (from - c->start) * (c->at - c->start) <= 0 && c->at != from)
                {
                    c->at = c->start;
                    c->travelled = 0;
                    c->speed = 0;
                    c->slow = { };
                    c->push = 0;
                    c->running = false;
                    return true;
                }
                continue;
            }

            // 10. Any other train moves on round its track.
            const f32 before = c->at;
            c->at = wrap(c, c->at + moved);
            c->travelled += moved;
            // Each car whose middle came off a reverser piece has turned round on it.
            for (usize k = 0; k < kTurnedCars && k < static_cast<usize>(c->cars) && moved > 0; ++k)
            {
                const f32 middle = before - (static_cast<f32>(k) + 0.5f) * c->train_length / static_cast<f32>(c->cars);
                for (const auto& [from, to] : c->reversers)
                    if (ahead_of(middle, to) < moved)
                        c->turned ^= u32 { 1 } << k;
            }
            // Wholly off the platform, the station's tyres no longer push it.
            if (!c->launched && off_platform() >= c->train_length && !c->launch_speed)
                c->slow = { };
            c->launched = c->launched || off_platform() >= c->train_length;
            // Its front onto a block brake run with the block ahead clear past the run's end, it slows there; its
            // front off the run's end, it is let go at the run's speed.
            {
                const usize was = point_at(c, before);
                usize end = point_at(c, c->at);
                const bool on_run = c->kinds[end] == Stretch::BlockBrake && end < c->brake_speeds.size() && c->brake_speeds[end] > 0;
                if (c->slowing && !on_run && moved > 0 && was < c->brake_speeds.size())
                    c->speed = c->brake_speeds[was];
                while (end + 2 < c->distance.size() && c->kinds[end + 1] == Stretch::BlockBrake)
                    ++end;
                const bool clear = room > (end + 1 < c->distance.size() ? c->distance[end + 1] : c->length()) - c->at;
                c->slowing = on_run && moved > 0 && (c->slowing || (c->kinds[was] != Stretch::BlockBrake && clear));
            }

            // 11. Where it got to. At another station, it stops there to let riders off and on.
            if (c->next_stop < c->stops.size() && c->travelled >= c->stops[c->next_stop] - kArrived)
            {
                c->travelled = c->stops[c->next_stop++];
                c->at = wrap(c, c->start + c->travelled);
                c->speed = 0;
                c->slow = { };
                c->launched = false;
                c->running = false;
                return false;
            }
            // Not yet off the platform, the station holds it from rolling back.
            if (c->travelled < 0 && !c->launched)
            {
                c->at = c->start;
                c->travelled = 0;
                c->speed = 0;
            }
            // Round the track and through its station again, while the ride has circuits left to run.
            if (c->travelled >= c->length() - kArrived && c->passed + 1 < c->passes)
            {
                ++c->passed;
                c->travelled = std::max(c->travelled - c->length(), 0.0f);
                c->next_stop = 0;
            }
            // Rolled back past where it set off, it is back in the station and stops there, its run over.
            else if (c->travelled >= c->length() - kArrived || c->travelled < 0)
            {
                c->passed = 0;
                c->at = c->start;
                c->travelled = 0;
                c->speed = 0;
                c->slow = { };
                c->launched = false;
                c->running = false;
                c->next_stop = 0;
                return true;
            }

            // 12. Off a lift's car's track with its last car, the car goes back down for the next train.
            if (c->lifted && (c->lifted->aboard.value += moved) - c->train_length >= c->lifts[c->lifted->lift].carried.value)
            {
                carriages[c->lifted->lift].state = CarriageState::Lowering;
                c->lifted.reset();
            }
            // Its front rolled onto the track of a lift's car waiting at the bottom: the car has it now. Till the car
            // sets off its front counts as where the track before the lift ends.
            for (usize l = 0; l < c->lifts.size() && !c->lifted && moved > 0; ++l)
                if (const f32 short_of = ahead_of(before, c->lifts[l].entry); carried(l) && short_of < moved && carriages[l].state == CarriageState::Waiting)
                {
                    c->lifted = LiftRide { .lift = l, .aboard = { moved - short_of }, .was_aboard = { -short_of } };
                    carriages[l].state = CarriageState::Taken;
                    c->at = c->lifts[l].entry;
                    c->travelled -= moved - short_of;
                }
        }
        return false;
    }

    std::optional<usize> standing_at(const Coaster* c)
    {
        if (c->running || c->crashed || c->splashed)
            return std::nullopt;
        return c->travelled == 0 ? 0 : c->next_stop;
    }

    std::optional<usize> held_in_station(const Coaster* c)
    {
        if (!c->running || c->crashed || c->speed != 0 || c->shuttle != Shuttle::None || c->distance.size() < 2)
            return std::nullopt;
        const bool stop = c->next_stop < c->stops.size();
        const f32 end = stop ? c->stops[c->next_stop] : c->length();
        // Station all the way from its front to where it stops.
        constexpr f32 kStride = 0.5f; // Metres between the points looked at; shorter than any piece
        for (f32 d = c->travelled; d < end; d += kStride)
            if (c->kinds[point_at(c, wrap(c, c->start + d))] != Stretch::Station)
                return std::nullopt;
        return stop ? c->next_stop + 1 : 0;
    }

    units::Radians turned_round(const Coaster* c, usize car, f32 at)
    {
        constexpr f32 kHalf = std::numbers::pi_v<f32>;
        f32 turn = car < kTurnedCars && (c->turned >> car & 1) != 0 ? kHalf : 0.0f;
        if (c->distance.size() < 2 || c->length() <= 0)
            return { turn };
        // Over a reverser piece it turns evenly from one end to the other.
        // shortcut: turned about its middle, its wheels not on the piece's second rails; upgrade if a car is seen
        // leaving the track there.
        const f32 middle = wrap(c, at - (static_cast<f32>(car) + 0.5f) * c->train_length / static_cast<f32>(std::max(c->cars, 1)));
        for (const auto& [from, to] : c->reversers)
            if (middle >= from && middle < to && to > from)
                turn += kHalf * (middle - from) / (to - from);
        if (c->capped && c->capped->cap < c->caps.size() && !c->capped->let_go)
            if (const TowerCap& cap = c->caps[c->capped->cap]; cap.turns && cap.turning.value > 0)
                turn += kHalf * std::min(c->capped->held.value / cap.turning.value, 1.0f);
        return { turn };
    }

    f32 between_drives(const Coaster* c, f32 along)
    {
        f32 moved = c->at - c->was_at;
        // Round the end of a closed course, the short way.
        if (const f32 length = c->length(); c->closed && length > 0)
            moved -= length * std::round(moved / length);
        return c->was_at + moved * std::clamp(along, 0.0f, 1.0f);
    }

    std::optional<f32> lap_seconds(Coaster c, f32 most)
    {
        c.stops.clear();
        c.next_stop = 0;
        c.passed = 0;
        c.running = true;
        c.at = c.start;
        c.travelled = 0;
        c.speed = 0;
        constexpr f32 kTick = 0.25f;
        std::vector<Carriage> carriages = carriages_of(&c);
        for (i32 tick = 1; static_cast<f32>(tick) * kTick <= most && c.running; ++tick)
        {
            const f32 t = static_cast<f32>(tick) * kTick;
            lower_carriages(&c, carriages, kTick);
            if (drive(&c, kTick, std::numeric_limits<f32>::infinity(), carriages))
                return t;
        }
        return std::nullopt;
    }

} // namespace rct3::simulation
