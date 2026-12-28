// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/race.hpp"

#include "core/types.hpp"
#include "save/model/rides.hpp"
#include "simulation/rides.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <vector>

namespace rct3::simulation
{

    namespace
    {
        /// Chosen by eye: tighter than this, in radians a metre, a bend is a corner karts slow for and take a line
        /// through; a tight curve's quarter turn is about twice it, a medium one's about as much.
        constexpr f32 kCorner = 0.15f;
        /// Chosen by eye: lanes a second a kart moves across while it changes lanes.
        constexpr f32 kLaneRate = 1.2f;
        /// Chosen by eye: how far ahead, in seconds at its speed, a kart looks for one to pass, and how much room
        /// it wants in the other lane before it pulls out.
        constexpr f32 kLookAhead = 1.0f;
        constexpr units::Distance kClearBehind { 2 };
        /// Chosen by eye: along the track before the finish, once the race is over, a kart takes the lane it parks in.
        constexpr units::Distance kComingIn { 40 };
        /// The drivers' ranges, as saved parks have their karts' drivers.
        constexpr std::array<f32, 2> kTop { 5, 15 };
        constexpr std::array<f32, 2> kSpeeding { 5, 7 };
        constexpr std::array<f32, 2> kBraking { 9, 11 };
        constexpr std::array<f32, 2> kLaneChanges { 0, 0.3f };
        constexpr std::array<f32, 2> kApex { 0, 0.7f };
        constexpr std::array<f32, 2> kCornerSlowing { 0.5f, 1 };

        f32 ahead_of(f32 length, f32 from, f32 to)
        {
            return length > 0 ? std::fmod(std::fmod(to - from, length) + length, length) : 0;
        }

        usize point_at(const Coaster* c, f32 d)
        {
            const auto after = std::ranges::upper_bound(c->distance, d);
            return static_cast<usize>(std::clamp<std::ptrdiff_t>(after - c->distance.begin() - 1, 0, std::max<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(c->distance.size()) - 2, 0)));
        }

        /// The fastest a kart braking at `braking` can go `d` short of where it must be down to `end`.
        f32 braking_from(f32 end, f32 braking, f32 d)
        {
            return std::sqrt(end * end + 2 * braking * std::max(d, 0.0f));
        }

        bool beside(f32 a, f32 b, units::Distance kart_width)
        {
            return std::abs(a - b) * kLaneWidth.value < kart_width.value;
        }

        f32 draw(random::RandomState* dice, std::array<f32, 2> range)
        {
            return static_cast<f32>(random::between(dice, static_cast<f64>(range[0]), static_cast<f64>(range[1])));
        }
    } // namespace

    glm::vec3 track_right(const Coaster* coaster, f32 d)
    {
        const glm::vec3 way = track_way(coaster, d);
        // Up crossed with the way: the park's axes are left-handed, so the other order points left.
        const glm::vec3 right = glm::cross(glm::vec3(0, 1, 0), way);
        return glm::length(right) > 1e-4f ? glm::normalize(right) : glm::vec3(1, 0, 0);
    }

    Race race_of(std::span<const Coaster> karts, u32 laps)
    {
        const Coaster& kart = karts.front();
        Race race { .stage = RaceStage::Over, .laps = std::max(laps, 1u) };
        // 1. The track's bend at each point: how far its way turns over the metre either side.
        constexpr f32 kAcross = 1; // Metres either side of a point its way is taken at
        race.bends.resize(kart.distance.size(), 0.0f);
        if (!kart.points.empty())
            for (usize k = 0; k < kart.distance.size(); ++k)
            {
                const f32 d = kart.distance[k];
                const glm::vec3 before = track_way(&kart, d - kAcross);
                const glm::vec3 after = track_way(&kart, d + kAcross);
                race.bends[k] = std::atan2(glm::dot(after, track_right(&kart, d - kAcross)), glm::dot(after, before)) / (2 * kAcross);
            }
        // 2. The finish: where the station the karts stand in begins, back from its end.
        race.finish = kart.start;
        if (kart.distance.size() >= 2 && kart.kinds.size() + 1 >= kart.distance.size())
        {
            usize p = point_at(&kart, ahead_of(kart.length(), 0, kart.start - 0.01f));
            for (usize steps = 0; steps < kart.kinds.size() && kart.kinds[p] == Stretch::Station; ++steps)
            {
                race.finish = kart.distance[p];
                p = p == 0 ? kart.kinds.size() - 1 : p - 1;
            }
        }
        if (kart.car_bounds)
            race.kart_width.value = (*kart.car_bounds)[1].x - (*kart.car_bounds)[0].x;
        race.racers.resize(karts.size());
        for (usize k = 0; k < karts.size(); ++k)
        {
            race.racers[k].lane = static_cast<f32>(k % 2);
            race.racers[k].was_lane = race.racers[k].lane;
            race.racers[k].move = k % 2 == 0 ? Lane::Left : Lane::Right;
            race.racers[k].left = { ahead_of(kart.length(), karts[k].at, race.finish) };
            race.racers[k].top = { kTop[0] };
            race.racers[k].speeding = { kSpeeding[0] };
            race.racers[k].braking = { kBraking[0] };
        }
        return race;
    }

    void grid_karts(Race* race, std::span<Coaster> karts)
    {
        race->stage = RaceStage::Grid;
        for (usize k = 0; k < karts.size() && k < race->racers.size(); ++k)
        {
            Coaster& kart = karts[k];
            Racer& racer = race->racers[k];
            kart.at = ahead_of(kart.length(), 0, kart.start - static_cast<f32>(k / 2) * (kart.train_length + kKartGap.value));
            kart.was_at = kart.at;
            kart.speed = 0;
            kart.travelled = 0;
            kart.running = false;
            racer.lane = static_cast<f32>(k % 2);
            racer.was_lane = racer.lane;
            racer.move = k % 2 == 0 ? Lane::Left : Lane::Right;
            racer.bay = kart.at;
        }
    }

    void start_race(Race* race, std::span<const Coaster> karts, random::RandomState* dice)
    {
        race->stage = RaceStage::Running;
        race->winner.reset();
        race->since_end = { };
        for (usize k = 0; k < karts.size() && k < race->racers.size(); ++k)
        {
            Racer& racer = race->racers[k];
            const f32 length = karts[k].length();
            racer.top = { draw(dice, kTop) };
            racer.speeding = { draw(dice, kSpeeding) };
            racer.braking = { draw(dice, kBraking) };
            racer.lane_changes = { draw(dice, kLaneChanges) };
            racer.apex = { draw(dice, kApex) };
            racer.corner_slowing = { draw(dice, kCornerSlowing) };
            racer.lane = racer.lane < 0.5f ? 0.0f : 1.0f;
            racer.move = racer.lane < 0.5f ? Lane::Left : Lane::Right;
            racer.left = { ahead_of(length, karts[k].at, race->finish) + static_cast<f32>(race->laps - 1) * length };
            racer.bay.reset();
            racer.row.reset();
            racer.cornering = false;
        }
    }

    bool race_on(Race* race, std::span<Coaster> karts, usize k, f32 seconds, random::RandomState* dice)
    {
        Coaster& kart = karts[k];
        Racer& racer = race->racers[k];
        racer.was_lane = racer.lane;
        if (k == 0 && race->stage == RaceStage::Over)
            race->since_end.value += seconds;
        if (!kart.running || kart.doors != Doors::Shut || kart.crashed || seconds <= 0)
            return false;
        const f32 length = kart.length();
        const f32 gap = kart.train_length + kKartGap.value;
        // Along the track to its bay. A hair past it, as rounding round the track's end can leave a kart, is in it,
        // not a lap short of it.
        constexpr f32 kInBay = 0.01f; // Metres from its bay, either way, a kart is in it
        const auto to_bay = [&] {
            const f32 d = ahead_of(length, kart.at, *racer.bay);
            return length - d < kInBay ? 0.0f : d;
        };

        // 1. Across the track: on with a lane change under way, else maybe into the other lane, to pass a slower
        // kart ahead, to take a corner's inside, or for no reason; only with the other lane clear. Coming in once
        // the race is over, into the lane of the station's shorter row, counting the karts in before it.
        const auto clear = [&](f32 lane) {
            for (usize j = 0; j < karts.size(); ++j)
            {
                if (j == k || karts[j].crashed || !beside(race->racers[j].lane, lane, race->kart_width))
                    continue;
                const f32 d = ahead_of(length, kart.at, karts[j].at);
                if (d < gap + kart.speed * kLookAhead || length - d < gap + kClearBehind.value)
                    return false;
            }
            return true;
        };
        const usize here = point_at(&kart, kart.at);
        const f32 bend = here < race->bends.size() ? race->bends[here] : 0.0f;
        const bool corner = std::abs(bend) > kCorner;
        const bool settled = racer.move == Lane::Left || racer.move == Lane::Right;
        const f32 other = racer.move == Lane::Left ? 1.0f : 0.0f;
        const bool coming_in = race->stage == RaceStage::Over && !racer.bay && racer.left.value < kComingIn.value;
        if (coming_in)
        {
            std::array<usize, 2> rows { };
            for (usize j = 0; j < karts.size(); ++j)
                if (const Racer& r = race->racers[j]; j != k && (r.bay || r.left.value < racer.left.value))
                    ++rows[r.move == Lane::Left || r.move == Lane::ToLeft ? 0 : 1];
            const bool right = racer.row ? *racer.row == Lane::Right : rows[0] == rows[1] ? racer.lane >= 0.5f : rows[1] < rows[0];
            if (right && racer.lane < 1)
                racer.move = Lane::ToRight;
            else if (!right && racer.lane > 0)
                racer.move = Lane::ToLeft;
        }
        else if (settled && !racer.bay && race->stage != RaceStage::Over)
        {
            // The nearest kart ahead in its lane.
            std::optional<usize> front;
            f32 front_d = 0;
            for (usize j = 0; j < karts.size(); ++j)
                if (const f32 d = ahead_of(length, kart.at, karts[j].at); j != k && !karts[j].crashed && beside(race->racers[j].lane, racer.lane, race->kart_width) && (d > 0 || j < k) && (!front || d < front_d))
                {
                    front = j;
                    front_d = d;
                }
            const bool stuck = front && front_d < gap + kart.speed * kLookAhead && karts[*front].speed < racer.top.value;
            const bool apex = corner && !racer.cornering && random::chance(dice, racer.apex.value) && (bend > 0) == (other > 0.5f);
            const bool whim = random::chance(dice, racer.lane_changes.value * seconds);
            if ((stuck || apex || whim) && clear(other))
                racer.move = other > 0.5f ? Lane::ToRight : Lane::ToLeft;
        }
        racer.cornering = corner;
        // It moves across only into room beside the karts level with it, waiting till they are by.
        if (racer.move == Lane::ToRight || racer.move == Lane::ToLeft)
        {
            const f32 next = std::clamp(racer.lane + (racer.move == Lane::ToRight ? kLaneRate : -kLaneRate) * seconds, 0.0f, 1.0f);
            const bool room_across = std::ranges::none_of(std::views::iota(usize { 0 }, karts.size()), [&](usize j) {
                const f32 d = ahead_of(length, kart.at, karts[j].at);
                return j != k && !karts[j].crashed && (d < gap || length - d < gap) && !beside(race->racers[j].lane, racer.lane, race->kart_width) && beside(race->racers[j].lane, next, race->kart_width);
            });
            // In, it moves over as it goes to its bay: those it could meet are in already, behind it in its row
            // or ahead in the other.
            // shortcut: two coming in side by side may brush as one moves over, upgrade if it shows in a park.
            if (room_across || racer.bay)
                racer.lane = next;
            if (racer.lane >= 1 || racer.lane <= 0)
                racer.move = racer.lane >= 1 ? Lane::Right : Lane::Left;
        }

        // 2. Along it: up to its top speed, braking in time for the corners ahead, for the kart ahead of it in its
        // lane, and once in for its bay; never into the kart ahead.
        f32 target = racer.top.value;
        const f32 braking = std::max(racer.braking.value, 0.1f);
        const f32 cornering = racer.top.value * racer.corner_slowing.value;
        if (racer.bay)
            target = std::min({ target, kart.station_speed, braking_from(0, braking, to_bay()) });
        else if (race->stage == RaceStage::Over && racer.left.value < length)
            target = std::min(target, braking_from(kart.station_speed, braking, racer.left.value));
        if (corner)
            target = std::min(target, cornering);
        else if (cornering < kart.speed && !race->bends.empty())
        {
            const f32 reach = (kart.speed * kart.speed - cornering * cornering) / (2 * braking);
            for (usize p = here + 1 < kart.distance.size() ? here + 1 : 0, steps = 0; steps < kart.distance.size(); ++steps, p = p + 2 < kart.distance.size() ? p + 1 : 0)
            {
                const f32 d = ahead_of(length, kart.at, kart.distance[p]);
                if (d > reach)
                    break;
                if (std::abs(race->bends[p]) > kCorner)
                {
                    target = std::min(target, braking_from(cornering, braking, d));
                    break;
                }
            }
        }
        // Karts in keep to the rows they park in, whatever lane they are moving out of.
        const auto row_of = [](const Racer& r) { return r.move == Lane::Right || r.move == Lane::ToRight ? 1.0f : 0.0f; };
        f32 room = std::numeric_limits<f32>::infinity();
        for (usize j = 0; j < karts.size(); ++j)
        {
            const Racer& other_racer = race->racers[j];
            const bool both_in = racer.bay && other_racer.bay;
            if (j == k || karts[j].crashed || !beside(both_in ? row_of(other_racer) : other_racer.lane, both_in ? row_of(racer) : racer.lane, race->kart_width))
                continue;
            const f32 d = ahead_of(length, kart.at, karts[j].at);
            if (d == 0 && j > k)
                continue; // Level with it, this one goes first
            room = std::min(room, d - gap);
            target = std::min(target, braking_from(karts[j].speed, braking, d - gap));
        }
        room = std::max(room, 0.0f);
        kart.speed = kart.speed < target ? std::min(target, kart.speed + racer.speeding.value * seconds) : std::max(target, kart.speed - braking * seconds);
        f32 moved = kart.speed * seconds;
        if (racer.bay)
            moved = std::min(moved, to_bay());
        if (moved > room)
        {
            moved = room;
            kart.speed = moved / seconds;
        }
        const f32 to_finish = ahead_of(length, kart.at, race->finish);
        kart.at = ahead_of(length, 0, kart.at + moved);
        kart.travelled += moved;
        racer.left.value -= moved;

        // 3. In its bay, it parks: still, its doors shut till every kart is in.
        if (racer.bay && to_bay() < kInBay)
        {
            kart.at = *racer.bay;
            kart.speed = 0;
            kart.running = false;
            kart.travelled = 0;
            racer.lane = racer.lane < 0.5f ? 0.0f : 1.0f;
            racer.move = racer.lane < 0.5f ? Lane::Left : Lane::Right;
        }

        // 4. Round past the finish: the first kart to its laps' end wins, and once the race is over every kart
        // coming in takes the bay at the back of the station's shorter row, two side by side.
        const bool round = moved > 0 && to_finish < moved;
        if (!round || racer.bay || racer.left.value > 0.01f)
            return round;
        if (race->stage != RaceStage::Over)
        {
            race->stage = RaceStage::Over;
            race->winner = k;
            race->since_end = { };
            for (usize j = 0; j < karts.size(); ++j)
                if (j != k && !race->racers[j].bay)
                    race->racers[j].left = { ahead_of(length, karts[j].at, race->finish) };
        }
        // In its lane, or the one it is moving to, behind the karts in that row.
        const usize lane = racer.move == Lane::Right || racer.move == Lane::ToRight ? 1 : 0;
        const auto row = std::ranges::count_if(race->racers, [&](const Racer& r) { return &r != &racer && r.bay && (r.move == Lane::Right || r.move == Lane::ToRight ? 1u : 0u) == lane; });
        racer.bay = ahead_of(length, 0, kart.start - static_cast<f32>(row) * gap);
        // A row longer than the station's karts park in its end, behind the others.
        if (ahead_of(length, kart.at, *racer.bay) > ahead_of(length, race->finish, kart.start))
            racer.bay = kart.at;
        return round;
    }

    void ready_race(entt::registry* r, entt::entity e, const save::model::Ride* ride, RaceFrom from)
    {
        auto* fleet = r->try_get<Trains>(e);
        if (ride->mode != save::model::OperatingMode::Race || fleet == nullptr || fleet->trains.empty())
        {
            r->remove<Race>(e);
            return;
        }
        Race race = race_of(fleet->trains, static_cast<u32>(std::max(ride->options.circuits, 1)));
        const bool kept = from == RaceFrom::Save && ride->trains.size() == fleet->trains.size() && std::ranges::all_of(ride->trains, [](const save::model::Train& t) { return t.racing.has_value(); });
        if (!kept)
        {
            grid_karts(&race, fleet->trains);
            r->emplace_or_replace<Race>(e, std::move(race));
            return;
        }
        // 1. The race as the park kept it; karts it had out on the track race on, the rest parked where they stand.
        // A ride with karts out and its race neither under way nor over is racing.
        const f32 length = fleet->trains.front().length();
        for (usize k = 0; k < fleet->trains.size(); ++k)
        {
            Coaster& kart = fleet->trains[k];
            const save::model::Train& saved = ride->trains[k];
            const bool out = saved.state == save::model::TrainState::Running || saved.state == save::model::TrainState::Arriving;
            if (!out)
            {
                kart.running = false;
                kart.travelled = 0;
                kart.speed = 0;
            }
        }
        race.stage = ride->race.over ? RaceStage::Over : ride->race.in_progress || !all_parked(fleet->trains) ? RaceStage::Running : RaceStage::Grid;
        if (ride->race.winner && *ride->race.winner >= 0 && static_cast<usize>(*ride->race.winner) < fleet->trains.size())
            race.winner = static_cast<usize>(*ride->race.winner);
        race.since_end = { ride->race.seconds_since_end };
        // 2. Each kart's driver, and how far it has to go: its laps left, the first the park counts as it sets off;
        // once the race is over, to the station.
        for (usize k = 0; k < fleet->trains.size(); ++k)
        {
            const Coaster& kart = fleet->trains[k];
            const save::model::Train::Racing& saved = *ride->trains[k].racing;
            Racer& racer = race.racers[k];
            racer.top = saved.top;
            racer.speeding = saved.speeding;
            racer.braking = saved.braking;
            racer.lane_changes = { saved.lane_changes };
            racer.apex = { saved.apex };
            racer.corner_slowing = { saved.corner_slowing };
            racer.lane = saved.lane;
            racer.was_lane = saved.lane;
            racer.move = static_cast<Lane>(std::clamp(saved.lane_state, 0, 3));
            const f32 to_finish = ahead_of(length, kart.at, race.finish);
            racer.left = { race.stage == RaceStage::Running ? to_finish + static_cast<f32>(std::max(static_cast<i32>(race.laps) - std::max(ride->trains[k].lap_count, 1), 0)) * length : to_finish };
            if (!kart.running)
                racer.bay = kart.at;
            else if (race.stage == RaceStage::Over && saved.coming_in_row)
                racer.row = *saved.coming_in_row == 0 ? Lane::Left : Lane::Right;
        }
        r->emplace_or_replace<Race>(e, std::move(race));
    }

    bool all_parked(std::span<const Coaster> karts)
    {
        return std::ranges::none_of(karts, [](const Coaster& c) { return c.running; });
    }

} // namespace rct3::simulation
