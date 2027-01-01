// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/rides.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "physics/body.hpp"
#include "physics/world.hpp"
#include "profiling/profiler.hpp"
#include "simulation/animals.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/golf.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/name_cheats.hpp"
#include "simulation/opinion.hpp"
#include "simulation/parties.hpp"
#include "simulation/race.hpp"
#include "simulation/ratings.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/slide_tuning.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    namespace
    {
        /// `rated` as the ratings of `saved` and of the ride `e` its guests go by.
        void give_ratings(SimWorld* world, entt::entity e, save::model::Ride* saved, Ratings rated)
        {
            saved->assessment.valid = true;
            saved->assessment.excitement = rated.excitement;
            saved->assessment.intensity = rated.intensity;
            saved->assessment.nausea = rated.nausea;
            if (auto* cycle = world->registry.valid(e) ? world->registry.try_get<CycleRide>(e) : nullptr)
            {
                cycle->excitement.value = rating_share(rated.excitement);
                cycle->intensity.value = rating_share(rated.intensity);
                cycle->nausea.value = rating_share(rated.nausea);
            }
        }

        /// What a guest does once let go by a ride: a party member waits for the rest, others wander on.
        Errand after_ride(const entt::registry* r, entt::entity guest, entt::entity ride)
        {
            // Out of a pool slide's queue, a swimmer swims on.
            if (const auto* swimmer = r->try_get<Swimmer>(guest); swimmer != nullptr && r->valid(swimmer->room))
                return { .kind = ErrandKind::Swimming, .target = swimmer->room };
            if (r->all_of<Member>(guest))
            {
                const Errand& was = r->get<Errand>(guest);
                return { .kind = ErrandKind::Waiting, .target = ride, .station = was.station, .off = was.off };
            }
            return { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
        }

        // Downtime windows: a game hour each, sampled 20 times, so each counts 0..20 as saved parks' do.
        constexpr u8 kDowntimeSamples = 20;
        constexpr f32 kDowntimeSampleSeconds = kSecondsPerHour / kDowntimeSamples;

        /// A share, 0 to 1, fixed for each guest, so a queue looks the same every time it is shown.
        f32 fixed_share(entt::entity e, u64 salt)
        {
            u64 mix = (u64 { entt::to_integral(e) } << 32) ^ salt;
            return static_cast<f32>(random::split_mix(&mix) >> 40) / static_cast<f32>(1u << 24);
        }
    } // namespace

    f32 Upkeep::downtime_share() const
    {
        i32 sum = 0;
        for (const u8 w : downtime)
            sum += w;
        return static_cast<f32>(sum) / static_cast<f32>(downtime.size() * kDowntimeSamples);
    }

    f32 room_ahead(std::span<const Coaster> trains, usize t)
    {
        const Coaster& train = trains[t];
        const f32 length = train.length();
        f32 room = std::numeric_limits<f32>::infinity();
        for (usize k = 0; k < trains.size(); ++k)
        {
            // Gone off a pool slide's end, a train is in no one's way; on a track with two ends, nor is one behind.
            if (k == t || length <= 0 || trains[k].splashed || (!train.closed && trains[k].at < train.at))
                continue;
            // How far ahead the back of train k is, round the track.
            const f32 ahead = std::fmod(std::fmod(trains[k].at - train.at, length) + length, length);
            room = std::min(room, std::max(ahead - trains[k].train_length - kBlockGap, 0.0f));
        }
        if (!train.blocks || length <= 0)
            return room;
        // Block ends: where a run of station, lift or block brake (not plain brakes) gives way to other track. A train stopped on one
        // (within kArrived) still counts it as ahead.
        const auto ahead = [&](f32 d) { return std::fmod(std::fmod(d - train.at + kArrived, length) + length, length) - kArrived; };
        // Only the nearest two ends ahead matter: the next, and the one closing the block beyond it.
        std::array<f32, 2> ends { };
        std::array<f32, 2> ends_ahead { std::numeric_limits<f32>::infinity(), std::numeric_limits<f32>::infinity() };
        const auto end_at = [&](f32 d) {
            const f32 a = ahead(d);
            if (a < ends_ahead[0])
            {
                ends = { d, ends[0] };
                ends_ahead = { a, ends_ahead[0] };
            }
            else if (a < ends_ahead[1])
            {
                ends[1] = d;
                ends_ahead[1] = a;
            }
        };
        for (usize i = 0; i + 2 < train.kinds.size(); ++i) // The last kind is past the track's end
            if (const Stretch k = train.kinds[i]; k != Stretch::Plain && k != Stretch::Launch && k != Stretch::Brake && k != Stretch::Booster && train.kinds[i + 1] != k)
                end_at(train.distance[i + 1]);
        if (const Stretch last = train.kinds[train.kinds.size() - 2]; last != Stretch::Plain && last != Stretch::Launch && last != Stretch::Brake && last != Stretch::Booster && train.kinds.front() != last)
            end_at(0); // The track's end runs into its start
        if (std::isinf(ends_ahead[1]))
            return room;
        // The block beyond the next end must hold no other train, not even a car of one.
        const f32 end = ends[0];
        const f32 block = std::fmod(std::fmod(ends[1] - end, length) + length, length);
        for (usize k = 0; k < trains.size(); ++k)
            if (k != t && std::fmod(std::fmod(trains[k].at - end, length) + length, length) - trains[k].train_length < block)
                return std::min(room, std::max(ahead(end), 0.0f));
        return room;
    }

    bool departs(const Departure* departure, usize riders, usize capacity, f32 waited)
    {
        if (departure->min_wait && waited < departure->min_wait->value)
            return false;
        if (departure->max_wait && waited >= departure->max_wait->value)
            return true;
        // Quarters of the seats it waits for, the odd seat left over; any load is one rider.
        const auto quarters = 4 - static_cast<usize>(departure->wait_for);
        return riders >= std::max<usize>(capacity * quarters / 4, 1);
    }

    f32 cycle_seconds(const CycleRide* ride)
    {
        return ride->start.value + static_cast<f32>(ride->loops) * ride->run.value + ride->stop.value;
    }

    std::optional<f32> seconds_into_cycle(const CycleRide* ride)
    {
        switch (ride->phase)
        {
            case RidePhase::Loading:
                return std::nullopt;
            case RidePhase::Starting:
                return ride->in_phase.value;
            case RidePhase::Running:
                return ride->start.value + static_cast<f32>(ride->loop) * ride->run.value + ride->in_phase.value;
            case RidePhase::Stopping:
                return ride->start.value + static_cast<f32>(ride->loops) * ride->run.value + std::min(ride->in_phase.value, ride->stop.value);
        }
        return std::nullopt;
    }

    bool advance_cycle(CycleRide* ride, f32 dt, bool held)
    {
        if (ride->phase == RidePhase::Loading)
            return false;
        ride->in_phase.value += dt;
        // Time left over from one phase goes on into the next, so a cycle lasts as long as its parts add up to.
        if (ride->phase == RidePhase::Starting && ride->in_phase.value >= ride->start.value)
        {
            ride->in_phase.value -= ride->start.value;
            ride->phase = RidePhase::Running;
            ride->loop = 0;
        }
        if (ride->phase == RidePhase::Running)
        {
            // Kept within the loops before the cast, which any other value (a file's) would overflow.
            const auto passed = ride->run.value > 0 ? static_cast<u32>(std::max(0.0f, std::min(static_cast<f32>(ride->loops), ride->in_phase.value / ride->run.value))) : ride->loops;
            const u32 done = std::min(passed, ride->loops - std::min(ride->loop, ride->loops));
            ride->loop += done;
            ride->in_phase.value -= static_cast<f32>(done) * ride->run.value;
            if (ride->loop >= ride->loops)
                ride->phase = RidePhase::Stopping;
        }
        if (ride->phase == RidePhase::Stopping && ride->in_phase.value >= ride->stop.value && !held)
        {
            ride->phase = RidePhase::Loading;
            ride->in_phase.value = 0;
            ride->loop = 0;
            return true;
        }
        return false;
    }

    std::vector<glm::vec3> way_through(const WalkThrough* walk, glm::vec3 in, glm::vec3 out)
    {
        const std::vector<glm::vec3>& track = walk->track;
        if (track.empty())
            return { };
        const auto nearest = [&](glm::vec3 to) { return static_cast<usize>(std::ranges::min_element(track, { }, [&](const glm::vec3& p) { return glm::distance(p, to); }) - track.begin()); };
        const usize last = nearest(out);
        std::vector<glm::vec3> way;
        // A circuit's doors stand on its station, where the course starts: round past that start, so the whole
        // course is walked whichever door comes first along it.
        bool round = !walk->circuit;
        for (usize k = nearest(in);; k = (k + 1) % track.size())
        {
            way.push_back(track[k]);
            if ((k == last && round) || (!walk->circuit && k + 1 == track.size()))
                break;
            round = round || k + 1 == track.size();
        }
        return way;
    }

    bool take_lap(SimWorld* world, entt::entity e, save::model::Ride* saved)
    {
        auto* fleet = world->registry.try_get<Trains>(e);
        if (fleet == nullptr || !fleet->lap_done)
            return false;
        saved->graphs = *std::exchange(fleet->lap_done, std::nullopt);
        const auto results = std::exchange(fleet->lap_results, std::nullopt);
        const auto* attraction = world->registry.try_get<Attraction>(e);
        if (!results || !results->valid)
            return true;
        const Ratings rated = rate(&world->ratings, saved->base.symbol, &*results);
        // Rated already and running open, its ratings move only by as much as the model says this lap differs from the
        // last: so a ride running as it did keeps the ratings the park had for it.
        if (saved->assessment.valid && !(attraction && attraction->testing))
        {
            if (saved->stats.last_lap)
            {
                const Ratings before = rate(&world->ratings, saved->base.symbol, &*saved->stats.last_lap);
                const save::model::Assessment& a = saved->assessment;
                give_ratings(world, e, saved, { .excitement = a.excitement + rated.excitement - before.excitement, .intensity = a.intensity + rated.intensity - before.intensity, .nausea = a.nausea + rated.nausea - before.nausea });
            }
            saved->stats.last_lap = *results;
            return true;
        }
        saved->stats.last_lap = *results;
        give_ratings(world, e, saved, rated);
        return true;
    }

    bool rate_unmeasured(SimWorld* world, entt::entity e, save::model::Ride* saved)
    {
        if (saved->base.state == save::model::AttractionState::Closed)
            return false;
        const entt::registry& r = world->registry;
        // A flat ride is rated by its item afresh as it runs, so its circuits and breakdowns move its ratings.
        if (const auto worth = world->flat_worths.find(saved->base.symbol); saved->kind == save::model::RideKind::Flat && worth != world->flat_worths.end())
        {
            const auto* cycle = r.valid(e) ? r.try_get<CycleRide>(e) : nullptr;
            const auto* upkeep = r.valid(e) ? r.try_get<Upkeep>(e) : nullptr;
            const bool broken = upkeep != nullptr ? upkeep->broken : (saved->base.flags & save::model::AttractionCommon::kBrokenDown) != 0;
            const units::Seconds round { cycle != nullptr ? cycle_seconds(cycle) : 0 };
            const units::Share scenery = cycle != nullptr ? cycle->scenery : units::Share { };
            const Ratings rated = rate_flat(&world->ratings, &worth->second, static_cast<u32>(std::max(saved->loop_count, 1)), round, scenery, broken ? RideWorking::BrokenDown : RideWorking::Working);
            const save::model::Assessment& a = saved->assessment;
            if (a.valid && a.excitement == rated.excitement && a.intensity == rated.intensity && a.nausea == rated.nausea)
                return false;
            give_ratings(world, e, saved, rated);
            return true;
        }
        if (saved->assessment.valid)
            return false;
        // A lazy river and a slide climbed on foot are rated as they were when the park took them in.
        const auto tuned = [](const std::array<f32, 3>& t) { return Ratings { t[0], t[1], t[2] }; };
        const save::model::TestResults unmeasured;
        const bool runs = r.valid(e);
        give_ratings(world, e, saved, runs && r.all_of<River>(e) ? tuned(kTuning.rivers.rated) : runs && r.all_of<ClimbSlide>(e) ? tuned(kTuning.climbs.rated) : rate(&world->ratings, saved->base.symbol, &unmeasured));
        return true;
    }

    void step_rides(SimWorld* world, Weather weather, bool night, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        constexpr f32 dt = kTickSeconds;
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;

        phase->emplace("Rides");
        // Rides, in entity order: queues shuffle forward, riders get off, the next ones board.
        for (const entt::entity e : sorted(r.view<CycleRide>()))
        {
            auto& ride = r.get<CycleRide>(e);
            auto& attraction = r.get<Attraction>(e);
            auto& upkeep = r.get_or_emplace<Upkeep>(e);
            if (!r.all_of<Dice>(e))
                r.emplace<Dice>(e, dice_for(world, e));

            // 1. The time since its last inspection, and its downtime sampled.
            if (!upkeep.broken)
                upkeep.since_inspection = units::Seconds { upkeep.since_inspection.value_or(units::Seconds { }).value + dt };
            if ((upkeep.sample_clock.value += dt) >= kDowntimeSampleSeconds)
            {
                upkeep.sample_clock.value -= kDowntimeSampleSeconds;
                upkeep.downtime[0] += upkeep.broken && upkeep.downtime[0] < kDowntimeSamples;
                if (++upkeep.samples >= kDowntimeSamples)
                {
                    std::shift_right(upkeep.downtime.begin(), upkeep.downtime.end(), 1);
                    upkeep.downtime[0] = 0;
                    upkeep.samples = 0;
                }
            }
            // A lazy river's riders float round it on their own (float_on_rivers), and a slide's climbed on foot
            // go up and down it on their own (climb_slides).
            if (r.any_of<River, ClimbSlide>(e))
                continue;

            // Out of the queue at the station's entrance; a swimmer out of a pool slide's swims on from where they stand.
            const auto leave_queue = [&](entt::entity guest, std::optional<NodeId> entrance) {
                Errand& errand = r.get<Errand>(guest);
                errand = after_ride(&r, guest, e);
                if (errand.kind != ErrandKind::Swimming)
                    stop_at(&paths, *entrance, &r.get<Stride>(guest), &r.get<Pose>(guest));
            };

            // 2. Each station's queue in turn: long waits noted, the unhappy giving up, the rest shuffling forward.
            for (usize station = 0; station <= ride.stops.size(); ++station)
            {
                auto& queue = station == 0 ? ride.queue : ride.stops[station - 1].queue;
                const auto& line = station == 0 ? ride.line : ride.stops[station - 1].line;
                const std::optional<NodeId> entrance = entrance_of(&r, e, station);
                for (const entt::entity guest : queue)
                    if (r.valid(guest) && (r.get<Errand>(guest).queued.value += dt) >= kLongQueue.value)
                        think(&r, guest, ThoughtKind::QueueingForAges, e, now);
                // Unhappy guests who have waited very long now and then give up and walk off.
                std::erase_if(queue, [&](entt::entity guest) {
                    if (!r.valid(guest) || r.get<Errand>(guest).queued.value < kTuning.queues.give_up_after.value || r.get<Mood>(guest).happiness.value >= kTuning.queues.give_up_mood.value || !random::chance(&r.get<Dice>(guest).state, kTuning.queues.give_up.value * dt))
                        return false;
                    think(&r, guest, ThoughtKind::GaveUpQueue, e, now);
                    leave_queue(guest, entrance);
                    return true;
                });
                if (!line.empty())
                {
                    const f32 last = static_cast<f32>(line.size() - 1);
                    f32 side_ahead = 0;
                    f32 along_ahead = -kTuning.queues.spacing.value; // Where the guest ahead stands now
                    usize beside_count = 0;                          // Those so far standing beside one ahead of them
                    entt::entity party_ahead = entt::null;           // The guest ahead's party, while they stand alone
                    for (usize k = 0; k < queue.size(); ++k)
                    {
                        if (!r.valid(queue[k]))
                            continue;
                        auto& stride = r.get<Stride>(queue[k]);
                        // Two of a party stand side by side across the line, level with each other.
                        const auto* member = r.try_get<Member>(queue[k]);
                        const entt::entity party = member != nullptr ? member->party : entt::null;
                        const bool beside = party != entt::null && party == party_ahead;
                        party_ahead = beside ? entt::null : party;
                        beside_count += beside ? 1 : 0;
                        enum : u64
                        {
                            Side = 1,
                            Place = 2
                        };
                        // Guests brought in from a save have no side yet: across from the guest ahead too.
                        const auto nearest = static_cast<f32>(kTuning.queues.nearest_side.value);
                        if (stride.side.value == 0)
                            stride.side.value = (side_ahead > 0 ? -kTuning.queues.reach.value : kTuning.queues.reach.value) * (nearest + (1 - nearest) * fixed_share(queue[k], Side));
                        if (beside)
                        {
                            const f32 reach = kTuning.queues.reach.value;
                            const f32 apart = kTuning.queues.beside.value;
                            stride.side.value = std::clamp(side_ahead > 0 ? std::min(stride.side.value, side_ahead - apart) : std::max(stride.side.value, side_ahead + apart), -reach, reach);
                        }
                        side_ahead = stride.side.value;
                        // Off their even place by a little, so the line is not spaced like a ruler.
                        // Never nearer the guest ahead than the closest gap, wherever they stand: one still waiting for
                        // their own gap to open is not walked up past or into.
                        const f32 even = (static_cast<f32>(k - beside_count) + kTuning.queues.gap_spread.value * (fixed_share(queue[k], Place) - 0.5f)) * kTuning.queues.spacing.value;
                        const f32 place_in_line = std::clamp(beside ? along_ahead : std::max(even, along_ahead + kTuning.queues.spacing.value * (1 - kTuning.queues.gap_spread.value)), 0.0f, last);
                        // Up to the place behind the guest ahead, in shuffles: a guest standing waits for a gap.
                        const bool was_moving = stride.from != stride.to;
                        const bool moving = stride.along.value > place_in_line && (was_moving || stride.along.value - place_in_line > kTuning.queues.shuffle.value);
                        if (moving)
                            stride.along.value = std::max(stride.along.value - stride.speed.value * dt / paths.tile_size, place_in_line);
                        along_ahead = stride.along.value;
                        // Between the tile behind and the one ahead, facing the front.
                        const auto behind = static_cast<usize>(std::ceil(stride.along.value));
                        const auto ahead = static_cast<usize>(std::floor(stride.along.value));
                        stride.from = line[behind];
                        stride.to = moving && stride.along.value > place_in_line ? line[ahead] : line[behind];
                        stride.progress.value = static_cast<f32>(behind) - stride.along.value;
                        auto& pose = r.get<Pose>(queue[k]);
                        pose.position = glm::mix(paths.centre(line[behind]), paths.centre(line[ahead]), stride.progress.value);
                        // To one side of the line, across the way it runs here (on a tile's middle, the way on to the front).
                        const usize from = ahead != behind ? behind : std::min(behind + 1, line.size() - 1);
                        const usize to = ahead != behind ? ahead : (behind > 0 ? behind - 1 : 0);
                        const glm::vec3 d = paths.centre(line[to]) - paths.centre(line[from]);
                        if (from != to && glm::length(glm::vec2(d.x, d.z)) > 0)
                        {
                            const glm::vec2 way = glm::normalize(glm::vec2(d.x, d.z));
                            pose.position.x += -way.y * stride.side.value;
                            pose.position.z += way.x * stride.side.value;
                            pose.heading.value = math::atan2(way.x, way.y);
                        }
                        pose.position.y = paths.surface(line[behind], line[ahead], { pose.position.x, pose.position.z });
                    }
                }
            }

            // How riders get off and how the ride departs, used by the steps below.
            const auto* walks = r.try_get<RideWalks>(e);
            const auto* through = r.try_get<WalkThrough>(e);
            // Those getting off at `station`: where they meant to, or back where they got on.
            // `shift`: from where the train stands at the station's end to where it stands now.
            // Of the step a pool slide's train ran off its end in, the time left after it got there.
            const auto off_for = [&](const Coaster& c) { return std::clamp(dt - (c.at - c.was_at) / std::max(c.speed, 0.1f), 0.0f, dt); };
            const auto unload = [&](std::vector<entt::entity>& riders, usize station, glm::vec3 shift = glm::vec3(0.0f), const Coaster* splashed = nullptr) {
                std::vector<bool> off(riders.size());
                f32 side_ahead = 0;
                for (usize seat = 0; seat < riders.size(); ++seat)
                {
                    const entt::entity guest = riders[seat];
                    if (!r.valid(guest))
                    {
                        off[seat] = true;
                        continue;
                    }
                    const Errand& riding = r.get<Errand>(guest);
                    if (riding.off != station && riding.station != station)
                        continue;
                    off[seat] = true;
                    auto& mood = r.get<Mood>(guest);
                    const f32 felt = felt_excitement(ride.excitement.value, r.all_of<Trains>(e), age_of(&r, guest), night);
                    Ridden& been = r.get_or_emplace<Ridden>(guest);
                    auto& ridden = been.rides;
                    been.last = e;
                    r.emplace_or_replace<LastVisit>(guest, LastVisit { e });
                    const bool new_to_them = !std::ranges::contains(ridden, e);
                    if (new_to_them)
                        ridden.push_back(e);
                    const RideTaken taken { .excitement = { felt }, .intensity = ride.intensity, .nausea = ride.nausea, .price = ride_price(&r, &attraction), .worth = ride_worth(&ride), .waited = riding.queued, .new_to_them = new_to_them, .eating = eating(&r, guest) };
                    const i32 points = enjoyment_points(&taken, taste_of(&r, guest), &mood);
                    take_ride(&mood, &r.get_or_emplace<Favourite>(guest), e, attraction.saved, &taken, points);
                    if (auto* opinion = r.try_get<Opinion>(e))
                        rode(opinion, points);
                    if (auto* taste = r.try_get<Taste>(guest); taste != nullptr && mood.happiness.value >= kTuning.enjoyment.delighted.value && taste->most.value < kTuning.enjoyment.boldest.value)
                        taste->most.value += kTuning.enjoyment.braver.value;
                    // shortcut: soaked as they get off, not the moment their car splashes (park/car_splashes.hpp);
                    // upgrade when the simulation follows its cars through the water.
                    if (ride.splash)
                    {
                        mood.wet.value = std::max(mood.wet.value, kTuning.weather.splash.value);
                        mood.heat.value = 0;
                    }
                    auto& dice = r.get<Dice>(guest).state;
                    std::optional<GestureKind> gesture;
                    const Taste taste = taste_of(&r, guest);
                    // Delighted, settled and well within what they take, they think they enjoyed it, the surer the more it thrilled them.
                    const auto& enjoyed = kTuning.thoughts;
                    if (mood.happiness.value >= kTuning.enjoyment.delighted.value && mood.nausea.value <= enjoyed.settled.value && ride.intensity.value <= taste.most.value - enjoyed.headroom.value && random::chance(&dice, felt / enjoyed.sure_thrill.value))
                    {
                        think(&r, guest, ThoughtKind::Enjoyed, e, now);
                        constexpr std::array kGlad { GestureKind::Cheer, GestureKind::Cheer, GestureKind::Laugh };
                        gesture = kGlad[random::below(&dice, kGlad.size())];
                    }
                    else if (felt >= kTuning.gestures.liked.value)
                        gesture = GestureKind::Nod;
                    if (ride.intensity.value > std::min(mood.tolerance.value + kTuning.sickness.wildest.value, taste.most.value))
                    {
                        think(&r, guest, ThoughtKind::TooIntense, e, now);
                        gesture = GestureKind::Dizzy;
                    }
                    else if (ride.intensity.value < taste.least.value)
                    {
                        think(&r, guest, ThoughtKind::TooTame, e, now);
                        gesture = GestureKind::Grumble;
                    }
                    if (const auto* member = r.try_get<Member>(guest))
                    {
                        const auto same_party = [&](entt::entity other) {
                            const auto* with = other != guest && r.valid(other) ? r.try_get<Member>(other) : nullptr;
                            return with != nullptr && with->party == member->party;
                        };
                        if (std::ranges::any_of(riders, same_party))
                            think(&r, guest, ThoughtKind::RodeTogether, e, now);
                    }
                    // Off the seat and out on foot where the ride has a way out; still riding till on the paths.
                    // shortcut: only the first station has ways off worked out, upgrade when the others' are
                    if (station == 0 && walks != nullptr && seat < walks->off.size() && !walks->off[seat].empty())
                    {
                        RideWalk walk { .points = walks->off[seat], .off = true, .gesture = gesture };
                        walk.points.front() += shift;
                        walk.points.push_back(paths.centre(*exit_of(&r, e)));
                        // Each to a side of the way out as in a queue, so a load spills out abreast, not in one file:
                        // from past the seat, across the way on from each point, back to the middle on the path.
                        side_ahead = side_after(&dice, side_ahead);
                        for (usize k = 1; k + 1 < walk.points.size(); ++k)
                        {
                            const glm::vec3 d = walk.points[k + 1] - walk.points[k];
                            if (glm::length(glm::vec2(d.x, d.z)) > 0)
                            {
                                const glm::vec2 way = glm::normalize(glm::vec2(d.x, d.z));
                                walk.points[k] += glm::vec3(-way.y, 0, way.x) * (side_ahead * kTuning.queues.way_out.value);
                            }
                        }
                        r.get<Pose>(guest).position = walk.points.front();
                        r.emplace_or_replace<RideWalk>(guest, std::move(walk));
                    }
                    else if (splashed != nullptr)
                    {
                        // Off the end of a pool slide they fly on as fast as their car went, splash down into the
                        // water and swim on there; with no pool under the end, they land on the ground.
                        const glm::vec3 at = track_point(splashed, splashed->at);
                        const glm::vec3 velocity = track_way(splashed, splashed->at) * splashed->speed;
                        const std::optional<NodeId> node = path_to_rejoin(&paths, at);
                        const auto door = pool_door_at(world, at);
                        const auto* pool = door ? r.try_get<SwimPool>(r.get<PoolDoor>(*door).pool) : nullptr;
                        if (pool == nullptr || pool->water.empty() || !node)
                        {
                            throw_person(world, guest, at, velocity, node);
                            // Thrown onto hard ground, not into water: a dangerous happening, the slide is shut as
                            // dangerous, and the park's inspector, if it has one, says so.
                            if (pool != nullptr && !pool->water.empty())
                                continue;
                            ++r.ctx().emplace<PoolDangers>().landings;
                            if (attraction.open)
                                for (const auto [i, staff] : r.view<const Staff>().each())
                                    if (staff.role == StaffRole::Inspector)
                                    {
                                        tell(&r, i, Finding::DangerousFlume, e, now);
                                        break;
                                    }
                            attraction.open = false;
                            continue;
                        }
                        const auto nearest = std::ranges::min_element(pool->water, { }, [&](const glm::vec3& w) { return glm::distance(glm::vec2(w.x, w.z), glm::vec2(at.x, at.z)); });
                        step_out(&r, guest);
                        r.remove<Errand, Stride, Linger, Gesture, Watching, RideWalk>(guest);
                        auto& pose = r.get<Pose>(guest);
                        // From where their car was as the step began, as it is drawn, not still at the end for a step.
                        pose.was = track_point(splashed, splashed->was_at);
                        pose.position = at + velocity * off_for(*splashed);
                        pose.heading.value = math::atan2(velocity.x, velocity.z);
                        r.emplace<Dropped>(guest, Dropped { .ground = nearest->y, .fall = { -velocity.y }, .drift = { velocity.x, velocity.z }, .node = *node, .swimwear = true, .pool = *door, .slide = e });
                    }
                    else if (auto* swimmer = !exit_of(&r, e, station) ? r.try_get<Swimmer>(guest) : nullptr; swimmer != nullptr && r.valid(swimmer->room))
                    {
                        // Back round to the station of a slide with no way out to the paths: off onto the paving or
                        // steps they got on from, to swim on.
                        r.get<Errand>(guest) = { .kind = ErrandKind::Swimming, .target = std::exchange(swimmer->room, entt::null) };
                        r.get<Pose>(guest).position = swimmer->goal;
                        swimmer->in_water = false;
                    }
                    else
                        let_out(&r, &paths, guest, e, gesture);
                }
                usize seat = 0;
                std::erase_if(riders, [&](entt::entity) { return off[seat++]; });
            };

            // 3. The time since the last departure runs on. Departing, riders an hour over it, smoothed over the last few.
            if (ride.since_departure)
                ride.since_departure->value += dt;
            const auto depart = [&](usize riding, units::Seconds& timer) {
                if (ride.since_departure && ride.since_departure->value > 0)
                {
                    const f32 rate = static_cast<f32>(riding) * units::kHour.value / ride.since_departure->value;
                    ride.per_hour = ride.per_hour > 0 ? std::lerp(ride.per_hour, rate, kTuning.wear.flow_smoothing.value) : rate;
                }
                ride.since_departure = units::Seconds { };
                timer.value = 0;
                // Each run with riders wears the ride, and may end in a breakdown that closes it.
                if (riding == 0)
                    return;
                if (world->cheats.unbreakable)
                {
                    upkeep.reliability.value = 1;
                    return;
                }
                upkeep.reliability.value = std::max(upkeep.reliability.value - kTuning.wear.per_run.value, 0.0f);
                if (random::chance(&r.get<Dice>(e).state, kTuning.wear.breakdown.value * (1 - upkeep.reliability.value)))
                {
                    // Any of the kinds a ride of its sort can have, alike.
                    using enum Breakdown;
                    constexpr std::array kCoaster { EmergencyStop, RestraintsFailToOpen, RestraintsFailToClose, TrainStuckLeavingStation, StationBrakesFail, ControlFailure };
                    constexpr std::array kFlat { RestraintsFailToOpen, RestraintsFailToClose, DoorsFailToOpen, DoorsFailToClose, ControlFailure };
                    const bool coaster = r.all_of<Trains>(e);
                    const usize pick = random::below(&r.get<Dice>(e).state, coaster ? kCoaster.size() : kFlat.size());
                    upkeep.kind = upkeep.last = coaster ? kCoaster[pick] : kFlat[pick];
                    upkeep.broken = true;
                    ++upkeep.breakdowns;
                    attraction.open = false;
                }
            };

            // 4. The wrecks of crashed trains fly on and blow up, knocking over the guests on foot beside them, and
            // those tumbling knock over the guests on foot they run into. The park remembers the last crash a while.
            const CrashTuning& crashes = world->crashes;
            auto* wrecks = r.try_get<Wrecks>(e);
            if (wrecks != nullptr)
            {
                if (wrecks->since && (wrecks->since->value += dt) >= crashes.forgotten.value)
                    wrecks->since.reset();
                const auto* surroundings = r.ctx().find<WreckSurroundings>();
                const WreckSurroundings around = surroundings != nullptr ? *surroundings : WreckSurroundings { };
                for (std::vector<Wreck>& cars : wrecks->trains)
                {
                    for (Wreck& wreck : cars)
                    {
                        const WreckEvent event = fly(&wreck, dt, &around, &crashes);
                        if (wreck.body && wreck.state == WreckState::Flying && !wreck.ghost && glm::length(wreck.velocity) >= crashes.knocks_over.value)
                        {
                            // As far out as its farthest corner.
                            f32 reach = 0;
                            for (const physics::Point& p : wreck.body->points)
                                reach = std::max(reach, glm::distance(p.at, wreck.at));
                            std::vector<entt::entity> struck;
                            for (const auto [g, pose, errand, visitor] : r.view<const Pose, const Errand, const Visitor>().each())
                                if (errand.kind != ErrandKind::Riding && errand.kind != ErrandKind::Queueing && glm::distance(pose.position + glm::vec3(0, crashes.person_middle.value, 0), wreck.at) < reach + crashes.person_middle.value)
                                    struck.push_back(g);
                            for (const entt::entity g : struck)
                            {
                                throw_person(world, g, r.get<Pose>(g).position, wreck.velocity, r.get<Stride>(g).to);
                                think(&r, g, ThoughtKind::BeenInjured, e, now);
                            }
                        }
                        if (event == WreckEvent::BlewUp && !wreck.ghost)
                        {
                            // Thrown outwards and up, they land knocked over and walk back to the path they were on.
                            f32 reach_scale = 1.0f;
                            f32 push_scale = 1.0f;
                            if (world->cheats.big_blasts)
                            {
                                reach_scale = crashes.big_blast_reach;
                                push_scale = crashes.big_blast_push;
                            }
                            const units::Distance reach { crashes.blast.value * reach_scale };
                            std::vector<entt::entity> blown;
                            for (const auto [g, pose, errand, visitor] : r.view<const Pose, const Errand, const Visitor>().each())
                                if (errand.kind != ErrandKind::Riding && errand.kind != ErrandKind::Queueing && glm::distance(pose.position, wreck.at) < reach.value)
                                    blown.push_back(g);
                            // A tumbling wreck's blast knocks them over where they stand, then throws their bodies,
                            // and those already tumbling, out from under it.
                            if (wreck.body)
                            {
                                for (const entt::entity g : blown)
                                {
                                    throw_person(world, g, r.get<Pose>(g).position, { }, r.get<Stride>(g).to);
                                    think(&r, g, ThoughtKind::BeenInjured, e, now);
                                }
                                std::vector<physics::Body*> bodies;
                                for (const auto [g, drop] : r.view<Dropped>().each())
                                    if (drop.tumble)
                                        bodies.push_back(&*drop.tumble);
                                physics::blast(bodies, wreck.at - glm::vec3(0, crashes.blast_below.value, 0), reach, units::Impulse { crashes.blast_push.value * push_scale });
                                continue;
                            }
                            auto& dice = r.get<Dice>(e).state;
                            for (const entt::entity g : blown)
                            {
                                const glm::vec3 at = r.get<Pose>(g).position;
                                glm::vec2 away(at.x - wreck.at.x, at.z - wreck.at.z);
                                away = glm::length(away) > 0.01f ? glm::normalize(away) : glm::vec2(1, 0);
                                const f32 push = static_cast<f32>(random::between(&dice, crashes.blown_least, 1.0)) * push_scale;
                                const glm::vec3 velocity(away.x * crashes.blown.value * push, crashes.lofted.value * push, away.y * crashes.blown.value * push);
                                throw_person(world, g, at, velocity, r.get<Stride>(g).to);
                                think(&r, g, ThoughtKind::BeenInjured, e, now);
                            }
                        }
                    }
                    if (std::ranges::all_of(cars, [](const Wreck& w) { return w.state == WreckState::Gone; }))
                        cars.clear();
                }
            }

            // 5. Trains run, or the ride's cycle does. A cycle ends when the ride's time is up, or a train has come round.
            auto* fleet = r.try_get<Trains>(e);
            auto* race = fleet != nullptr ? r.try_get<Race>(e) : nullptr;
            auto& standing = world->buffers.standing; // The train standing at each station, ready to load
            standing.assign(1 + ride.stops.size(), std::nullopt);
            bool crashed_now = false; // A train of the park's crashed this step, sending its queue away (7.)
            if (fleet != nullptr)
            {
                if (!fleet->trains.empty() && !(upkeep.broken && upkeep.kind == Breakdown::EmergencyStop))
                    lower_carriages(&fleet->trains.front(), fleet->carriages, dt);
                for (usize t = 0; t < fleet->trains.size(); ++t)
                {
                    Coaster& train = fleet->trains[t];
                    // 1. Where it was as the step began; halted by an emergency stop, it stays there.
                    train.was_at = train.at;
                    for (Swing& swing : train.swings)
                        swing.was = swing.angle;
                    for (Spin& spin : train.spins)
                        spin.was = spin.angle;
                    if (upkeep.broken && upkeep.kind == Breakdown::EmergencyStop)
                        continue; // Halted on the track till fixed

                    // 2. A crashed train is off the track till its wrecks are gone, and back in the station once the
                    // ride is opened or tested again.
                    // Off a pool slide's end, it is back at the station once nothing stands at its start there.
                    // shortcut: it is back the moment its start is clear, as if carried there; upgrade if a park
                    // shows the way back.
                    // Its car flies on off the end and floats, till it is gone.
                    if (train.flight && !fly(&*train.flight, dt))
                        train.flight.reset();
                    const auto in_station = [&](const Coaster& other) { return &other != &train && !other.splashed && !other.crashed && std::abs(other.at - train.start) < train.train_length + kBlockGap; };
                    if (train.splashed && (train.flight || !(attraction.open || attraction.testing) || std::ranges::any_of(fleet->trains, in_station)))
                        continue;
                    if (train.crashed || train.splashed)
                    {
                        if ((wrecks != nullptr && t < wrecks->trains.size() && !wrecks->trains[t].empty()) || !(attraction.open || attraction.testing))
                            continue;
                        train.crashed = false;
                        train.splashed = false;
                        train.at = train.start;
                        train.was_at = train.at;
                        train.travelled = 0;
                        train.speed = 0;
                        train.slow = { };
                        train.launched = false;
                        train.passed = 0;
                        train.push = 0;
                        train.doors = Doors::Shut;
                    }

                    // 3. Shut up again, it goes.
                    if (train.doors == Doors::Closing && train.doors_for.value >= train.closing.value)
                    {
                        train.doors = Doors::Shut;
                        train.running = true;
                    }
                    const bool was_running = train.running;
                    const bool was_moving = train.speed != 0;
                    // Opened up, it stands where it is till they are shut again, one held short in its station too.
                    // In a race, as its driver drives it.
                    // A friction cheat holds every train back less than its ride's own setting, for this step only.
                    const f32 own_friction = std::exchange(train.friction, std::min(train.friction, world->cheats.friction));
                    const bool round = race != nullptr ? race_on(race, fleet->trains, t, dt, &r.get<Dice>(e).state) : drive(&train, dt, train.doors == Doors::Shut ? room_ahead(fleet->trains, t) : 0.0f, fleet->carriages);
                    train.friction = own_friction;

                    // 4. A stall while the ride is tested is told, once for each place in a test.
                    if (!attraction.testing)
                        train.stalls_told.clear();
                    if (const auto at = std::exchange(train.stalled, std::nullopt); at && attraction.testing)
                        r.get_or_emplace<TrainStalls>(e).found.push_back(track_point(&train, *at));

                    // 5. The first train's laps, while tested or open, make the ride's graphs; a test train's on
                    // unfinished track never comes round. On a circuit with more than one station, each run from one
                    // station to the next is measured on its own, and the lap's results are their average. The graphs
                    // are those of the first run. While tested every station ends a run; while open only one with an
                    // exit does, and the run counts only if it began at one with an entrance, a path to its doors or
                    // not.
                    const auto at_station = standing_at(&train);
                    {
                        // Off a pool slide's open end, a run ends there as if back at its start.
                        const bool arrived = train.splashed ? was_running : train.stops.empty() ? round : was_running && at_station.has_value();
                        const usize here = at_station.value_or(0);
                        const bool every = attraction.testing || train.stops.empty();
                        const bool has_exit = here == 0 ? ride.exit_placed || ride.exit : ride.stops[here - 1].exit_placed || ride.stops[here - 1].exit;
                        const bool has_entrance = (here == 0 ? ride.entrance_placed : ride.stops[here - 1].entrance_placed) || entrance_of(&r, e, here);
                        const bool way_out = every || has_exit;
                        const bool way_in = every || has_entrance;
                        const bool leg_end = arrived && way_out;
                        if (t == 0 && arrived && !way_out)
                            fleet->leg_counts = fleet->leg_counts || way_in;
                        if (t == 0 && (train.running || arrived))
                            record(&fleet->lap, &train, dt);
                        const bool counted = t == 0 && leg_end && std::exchange(fleet->leg_counts, way_in);
                        if (t == 0 && leg_end && !counted)
                            fleet->lap = { };
                        if (counted)
                        {
                            const save::model::TestResults leg = lap_results(&fleet->lap);
                            const f32 leg_time = fleet->lap.under_way;
                            const usize samples = fleet->lap.speed.size();
                            save::model::RideGraphs graphs = end_lap(&fleet->lap);
                            if (fleet->legs == 0)
                            {
                                fleet->first_leg = std::move(graphs);
                                fleet->leg_samples = samples;
                                fleet->legs_done.clear();
                            }
                            fleet->legs_done.push_back({ .time = { leg_time }, .length = leg.ride_length, .exit = has_exit, .entrance = has_entrance });
                            // Each run weighs as much as those before it together, over their count.
                            ++fleet->legs;
                            const f32 share = 1.0f / static_cast<f32>(fleet->legs);
                            const auto mix = [&](f32 sum, f32 one) { return sum * (1 - share) + one * share; };
                            const auto mix_count = [&](i32 sum, i32 one) { return static_cast<i32>(std::round(mix(static_cast<f32>(sum), static_cast<f32>(one)))); };
                            save::model::TestResults& mean = fleet->legs_mean;
                            mean.max_speed = mix(mean.max_speed, leg.max_speed);
                            mean.average_speed = mix(mean.average_speed, leg.average_speed);
                            mean.ride_time.value = mix(mean.ride_time.value, leg.ride_time.value);
                            mean.ride_length.value = mix(mean.ride_length.value, leg.ride_length.value);
                            mean.max_positive_vertical = mix(mean.max_positive_vertical, leg.max_positive_vertical);
                            mean.max_negative_vertical = mix(mean.max_negative_vertical, leg.max_negative_vertical);
                            mean.max_lateral = mix(mean.max_lateral, leg.max_lateral);
                            mean.air_time.value = mix(mean.air_time.value, leg.air_time.value);
                            mean.drop_count = mix_count(mean.drop_count, leg.drop_count);
                            mean.highest_drop.value = mix(mean.highest_drop.value, leg.highest_drop.value);
                            mean.inversion_count = mix_count(mean.inversion_count, leg.inversion_count);
                            mean.lift_hill_count = mix_count(mean.lift_hill_count, leg.lift_hill_count);
                            for (usize k = 0; k < mean.corners_flat.size(); ++k)
                            {
                                mean.corners_flat[k] = mix_count(mean.corners_flat[k], leg.corners_flat[k]);
                                mean.corners_banked[k] = mix_count(mean.corners_banked[k], leg.corners_banked[k]);
                                mean.corners_sloped[k] = mix_count(mean.corners_sloped[k], leg.corners_sloped[k]);
                            }
                            for (usize k = 0; k < mean.special_sections.size(); ++k)
                                mean.special_sections[k] = mix_count(mean.special_sections[k], leg.special_sections[k]);
                            mean.valid = leg.valid && (fleet->legs == 1 || mean.valid);
                            fleet->legs_time.value = mix(fleet->legs_time.value, leg_time);
                        }
                        // A test's results stand once it is back at its start; an open ride's average is told after
                        // every run, and begun again only at its start, which a ride whose start has no exit never ends at.
                        if (counted && (here == 0 || !attraction.testing))
                        {
                            fleet->lap_samples = fleet->leg_samples;
                            fleet->lap_results = fleet->legs_mean;
                            fleet->lap_time = fleet->legs_time;
                            fleet->lap_legs = fleet->legs_done;
                            fleet->lap_done = fleet->first_leg;
                            ride.untested = false;
                        }
                        if (counted && here == 0)
                        {
                            fleet->legs = 0;
                            fleet->legs_mean = { };
                            fleet->legs_time = { };
                        }
                        if (t == 0 && train.crashed)
                        {
                            fleet->lap = { };
                            fleet->legs = 0;
                            fleet->legs_mean = { };
                            fleet->legs_time = { };
                            fleet->leg_counts = true;
                        }
                    }

                    // 6. On a slide's way back to its lift, its riders are let off into the pool and the car goes on empty.
                    if (!fleet->riders[t].empty() && std::ranges::any_of(train.drop_offs, [&](f32 d) { return train.was_at < d && train.at >= d; }))
                        unload(fleet->riders[t], 0, glm::vec3(0.0f), &train);

                    // 7. Its riders react to the ride, seated in its cars front to back.
                    if (const auto& riders = fleet->riders[t]; !riders.empty() && !train.crashed)
                    {
                        enum : u64
                        {
                            Hands = 21,
                            Brace = 22,
                            Eyes = 23
                        };
                        const Felt feel = felt(&train);
                        const bool moving = train.running && std::abs(train.speed) >= kTuning.reactions.still.value;
                        const TrainRun run = !moving ? TrainRun::Standing : on_chain(&train) ? TrainRun::Lifting : TrainRun::Free;
                        const usize per_car = std::max<usize>(ride.capacity / static_cast<usize>(std::max(train.cars, 1)), 1);
                        for (usize seat = 0; seat < riders.size(); ++seat)
                        {
                            const entt::entity guest = riders[seat];
                            const auto* mood = r.valid(guest) ? r.try_get<Mood>(guest) : nullptr;
                            if (mood == nullptr)
                                continue;
                            const auto* taste = r.try_get<Taste>(guest);
                            const f32 over = ride.intensity.value - (taste != nullptr ? taste->most.value : 1.0f);
                            const Leanings leanings { .hands = fixed_share(guest, Hands), .brace = fixed_share(guest, Brace), .eyes = fixed_share(guest, Eyes) };
                            auto& thrill = r.get_or_emplace<Thrill>(guest);
                            thrill.reaction = react(thrill.reaction, feel, run, mood->happiness, over, leanings, seat < per_car ? CarPlace::Front : CarPlace::Behind, &r.get<Dice>(guest).state, dt);
                        }
                    }

                    // 8. Run off a pool slide's end, its car flies on as fast as it went, down onto the pool's water
                    // under the end, or the ground with no pool there.
                    if (round && train.splashed)
                    {
                        const glm::vec3 at = track_point(&train, train.at);
                        const auto door = pool_door_at(world, at);
                        const auto* pool = door ? r.try_get<SwimPool>(r.get<PoolDoor>(*door).pool) : nullptr;
                        const auto* surroundings = r.ctx().find<WreckSurroundings>();
                        f32 water = surroundings != nullptr && surroundings->ground ? surroundings->ground({ at.x, at.z }) : 0.0f;
                        if (pool != nullptr && !pool->water.empty())
                            water = std::ranges::min(pool->water, { }, [&](const glm::vec3& w) { return glm::distance(glm::vec2(w.x, w.z), glm::vec2(at.x, at.z)); }).y;
                        const glm::vec3 way = track_way(&train, train.at);
                        train.flight = Flight { .from = at, .way = way, .at = at, .velocity = way * train.speed, .water = std::min(water, at.y), .speed = { train.speed } };
                        // A pool's far wall stops it, its middle half a car short of it, however far it would fly.
                        if (const glm::vec2 level { way.x, way.z }; pool != nullptr && glm::length(level) > 1e-3f)
                        {
                            const glm::vec2 from { at.x, at.z };
                            const glm::vec2 far = from + glm::normalize(level) * slide_tuning().wall_search.value;
                            if (const glm::vec2 stop = pool_stop(pool, from, far, world->paths.tile_size); stop != far)
                                train.flight->reach.value = std::max(glm::distance(from, stop) - slide_tuning().nose.value, 0.0f);
                        }
                        // It flies the rest of the step it ran off in.
                        fly(&*train.flight, off_for(train));
                        unload(fleet->riders[t], 0, glm::vec3(0.0f), &train);
                    }

                    // 9. Stopped at a station, its spinning parts squared up, or held up in one behind the train ahead
                    // with riders to let off there, its cars open up: every car's doors, then every car's restraints,
                    // the train waiting on its slowest car each time. Its riders get off once they are open, every car at once. Held short, it shuts up again
                    // and moves up to load at the station's end; there it loads open, and shuts up before it goes.
                    {
                        // Karts in from a race open up together, once every one is in; one stopped in traffic is
                        // still racing.
                        const auto held = at_station || race != nullptr ? std::nullopt : held_in_station(&train);
                        const bool together = race == nullptr || all_parked(fleet->trains);
                        const auto off_here = [&](entt::entity g) { return r.valid(g) && (r.get<Errand>(g).off == *held || r.get<Errand>(g).station == *held); };
                        const bool squared = std::ranges::all_of(train.spins, [](const Spin& spin) { return spin.squaring == Squaring::Squared; });
                        if (train.doors == Doors::Shut && ((at_station && squared && together) || (held && was_moving && std::ranges::any_of(fleet->riders[t], off_here))))
                        {
                            train.doors = Doors::Opening;
                            train.doors_for = { };
                            // Hands down for getting off.
                            for (const entt::entity guest : fleet->riders[t])
                                if (auto* thrill = r.valid(guest) ? r.try_get<Thrill>(guest) : nullptr)
                                    thrill->reaction = RideReaction::Waiting;
                        }
                        if (train.doors != Doors::Shut)
                            train.doors_for.value += dt;
                        if (train.doors == Doors::Opening && train.doors_for.value >= train.opening.value)
                        {
                            const f32 end = !held || *held == 0 ? train.start : train.start + train.stops[*held - 1];
                            unload(fleet->riders[t], at_station.value_or(held.value_or(0)), held ? track_point(&train, train.at) - track_point(&train, end) : glm::vec3(0.0f));
                            train.doors = at_station ? Doors::Open : Doors::Closing;
                            train.doors_for = { };
                        }
                    }

                    // 10. Run off its track, the train's cars fly on as wrecks, throwing out their riders, and the ride
                    // closes. Guests who see it think it a disaster. A ghost's crash is only shown: it is not the
                    // park's, and closes nothing.
                    if (train.crashed)
                    {
                        wrecks = &r.get_or_emplace<Wrecks>(e);
                        wrecks->trains.resize(fleet->trains.size());
                        std::vector<Wreck>& thrown = wrecks->trains[t];
                        auto& dice = r.get<Dice>(e).state;
                        thrown = thrown_cars(&train, &dice, world->tumbling, &world->crashes);
                        if (train.ghost)
                            continue;
                        const auto spread = [&] { return static_cast<f32>(random::between(&dice, -1.0, 1.0)); };
                        const usize cars = thrown.size();
                        // Riders fill the cars front to back.
                        std::vector<entt::entity>& riders = fleet->riders[t];
                        const usize seats = std::max<usize>((ride.capacity + cars - 1) / cars, 1);
                        wrecks->dangers += (attraction.open ? 1 : 0) + static_cast<u32>(std::min(cars, (riders.size() + seats - 1) / seats));
                        ++wrecks->crashes;
                        wrecks->since = units::Seconds { };
                        // Riders fly out of their car as fast as it went, though never thrown downwards, land
                        // knocked over and, once up, walk back to the ride's exit.
                        // shortcut: they fly through what stands in the park and walk straight back over whatever
                        // lies between; upgrade when people walk off the paths.
                        for (usize seat = 0; seat < riders.size(); ++seat)
                        {
                            const entt::entity guest = riders[seat];
                            if (!r.valid(guest))
                                continue;
                            let_out(&r, &paths, guest, e, std::nullopt);
                            const Wreck& car = thrown[std::min(seat / seats, cars - 1)];
                            glm::vec3 velocity = car.velocity + glm::vec3(spread(), spread(), spread()) * crashes.scatter.value;
                            velocity.y = std::max(velocity.y, 0.0f);
                            throw_person(world, guest, car.at, velocity, r.get<Stride>(guest).to);
                            think(&r, guest, ThoughtKind::BeenInjured, e, now);
                            ++wrecks->injured;
                        }
                        riders.clear();
                        for (const auto [g, pose, visitor, dice] : r.view<const Pose, const Visitor, const Dice>().each())
                            if (glm::distance(pose.position, thrown.front().at) < crashes.seen.value)
                                think(&r, g, ThoughtKind::Disaster, e, now);
                        attraction.open = false;
                        attraction.testing = false;
                        crashed_now = true;
                    }

                    // 11. The first train standing at a station is the one there to load; in a race, the first kart
                    // with a seat left.
                    if (const auto stop = standing_at(&train); stop && *stop < standing.size() && (!standing[*stop] || (race != nullptr && fleet->riders[*standing[*stop]].size() >= ride.capacity)))
                        standing[*stop] = t;
                }
            }
            else
            {
                // Done, but with its restraints or doors stuck shut, its riders cannot get off till it is fixed.
                const bool held = upkeep.broken && (upkeep.kind == Breakdown::RestraintsFailToOpen || upkeep.kind == Breakdown::DoorsFailToOpen);
                // Boats out on the water keep their riders till the last is back at the dock.
                auto* boats = r.try_get<Boats>(e);
                const auto* water = r.ctx().find<WaterTiles>();
                bool sailing = false;
                if (boats != nullptr && water != nullptr)
                    for (Boat& boat : boats->boats)
                    {
                        sail(&boat, water, &boats->dock, &boats->handling, boats->top.value_or(kTuning.boats.top_speed).value, ride.run.value, dt, &r.get<Dice>(e).state, boats->boats, boats->bumps);
                        sailing = sailing || boat.state != Sailing::Docked;
                    }
                const RidePhase was = ride.phase;
                // Gone at its longest wait with some still walking to their seats, it starts once they sit.
                const bool seating = ride.phase == RidePhase::Starting && std::ranges::any_of(ride.riders, [&](entt::entity g) { return r.valid(g) && r.all_of<RideWalk>(g) && !r.get<RideWalk>(g).off; });
                if (!seating && advance_cycle(&ride, dt, held || sailing))
                    unload(ride.riders, 0);
                // Walked through to its end, out at the exit.
                if (through != nullptr)
                {
                    const auto walked = [&](entt::entity g) { return !r.valid(g) || !r.any_of<RideWalk, Golfer>(g); };
                    std::vector<entt::entity> out;
                    std::ranges::copy_if(ride.riders, std::back_inserter(out), walked);
                    if (!out.empty())
                    {
                        unload(out, 0);
                        std::erase_if(ride.riders, walked);
                    }
                }
                // Its riders react to the ride while it runs.
                for (const entt::entity guest : ride.riders)
                    if (const auto* mood = r.valid(guest) && !r.any_of<RideWalk, Golfer>(guest) ? r.try_get<Mood>(guest) : nullptr)
                    {
                        enum : u64
                        {
                            Hands = 21,
                            Eyes = 23
                        };
                        const auto* taste = r.try_get<Taste>(guest);
                        const f32 over = ride.intensity.value - (taste != nullptr ? taste->most.value : 1.0f);
                        auto& thrill = r.get_or_emplace<Thrill>(guest);
                        thrill.reaction = react_flat(thrill.reaction, ride.phase == RidePhase::Running, mood->happiness, over, Leanings { .hands = fixed_share(guest, Hands), .eyes = fixed_share(guest, Eyes) }, &r.get<Dice>(guest).state, dt);
                    }
                // Its boats cast off one after another, each once the one before is clear of the dock.
                // shortcut: empty boats go too, and a transport boat's riders stay on past its other docks back to
                // the one they boarded at; upgrade when each boat loads on its own and riders get off where they choose.
                if (boats != nullptr && water != nullptr && was != RidePhase::Running && ride.phase == RidePhase::Running)
                    boats->launched = 0;
                if (boats != nullptr && water != nullptr && ride.phase == RidePhase::Running && boats->launched < boats->boats.size())
                    if (boats->launched == 0 || glm::distance(boats->boats[boats->launched - 1].at, boats->dock.leave) > kTuning.boats.clear_of_dock.value)
                        cast_off(&boats->boats[boats->launched++], &boats->dock, boats->roams, boats->calls);
            }

            // On a ride with ways on, riders walk to their seats one by one past the ticket spot, the next
            // setting off in time to step up as the one ahead has handed over their ticket.
            const auto on_their_way = [&](entt::entity g) {
                const auto* walk = r.valid(g) ? r.try_get<RideWalk>(g) : nullptr;
                return walk != nullptr && !walk->off;
            };
            const auto holds_ticket_spot = [&](entt::entity g, entt::entity next) {
                if (!on_their_way(g))
                    return false;
                const auto& walk = r.get<RideWalk>(g);
                // With no one next to time against, the spot is held while they are at it or on the way.
                if (!r.valid(next))
                    return walk.next == 0 || walk.pause.value > 0;
                if (walk.pause.value <= 0)
                    return walk.next == 0;
                const auto to_spot = [&](entt::entity who) { return glm::distance(r.get<Pose>(who).position, walk.points.front()) / std::max(r.get<Stride>(who).speed.value, 0.1f); };
                f32 still_needs = walk.pause.value;
                if (walk.next == 0)
                    still_needs += to_spot(g);
                return still_needs > to_spot(next);
            };

            // 6. Loads once the first in line has reached the front, as many as there are seats left, and leaves when
            // its departure settings say.
            // shortcut: the rest of a load boards from wherever they stand in the line, upgrade when guests are shown boarding.
            // On a ride whose trains stop at more than one station, each station's in turn, riders only walking on at
            // the first.
            for (usize station = 0; station <= ride.stops.size(); ++station)
            {
                auto& queue = station == 0 ? ride.queue : ride.stops[station - 1].queue;
                const auto& line = station == 0 ? ride.line : ride.stops[station - 1].line;
                units::Seconds& timer = station == 0 ? ride.loading : ride.stops[station - 1].loading;
                const bool walk_on = station == 0 && ((walks != nullptr && !walks->on.empty()) || through != nullptr);
                const bool at_front = !queue.empty() && (line.empty() || !r.valid(queue.front()) || r.get<Stride>(queue.front()).along.value < 0.5f);
                const bool ready = fleet != nullptr ? standing[station] && fleet->trains[*standing[station]].doors == Doors::Open : ride.phase == RidePhase::Loading;
                auto* riders = !ready ? nullptr : fleet != nullptr ? &fleet->riders[*standing[station]] : &ride.riders;
                // 1. Board: each pays, or rides free, and walks to their seat where the ride has ways on. Riders walking
                // on to a train one by one keep coming while there are seats and a queue, whatever load it waits for:
                // in the game's own saves trains told to wait for any load, or for three quarters, still fill up. They
                // stop once its longest wait is up, so that it goes once they sit.
                const auto* settings = r.try_get<Departure>(e);
                // The karts of a race set off only with a driver in every kart, however long they have waited, as
                // every race in the game's own saves does: the load and longest wait set for the ride do not count.
                const Departure race_rules { .wait_for = LoadWait::Full, .min_wait = settings != nullptr ? settings->min_wait : std::nullopt };
                const Departure* departure = race != nullptr ? &race_rules : settings;
                const bool leaving_soon = walk_on && fleet != nullptr && riders != nullptr && !attraction.testing && departure != nullptr && departure->max_wait && timer.value >= departure->max_wait->value;
                if (riders != nullptr && at_front && riders->size() < ride.capacity && !(walk_on && std::ranges::any_of(*riders, [&](entt::entity g) { return holds_ticket_spot(g, queue.front()); })) && !leaving_soon)
                {
                    usize boarding = std::min<usize>(ride.capacity - riders->size(), queue.size());
                    // A party in line boards as far as the seats go, as in the game: one cut through by the seats left
                    // rides over two loads, the rest of it on the next.
                    if (boarding > 0 && boarding < queue.size())
                    {
                        const auto party_of = [&](entt::entity g) {
                            const auto* m = r.valid(g) ? r.try_get<Member>(g) : nullptr;
                            return m != nullptr ? m->party : entt::null;
                        };
                        if (const entt::entity cut = party_of(queue[boarding]); cut != entt::null && party_of(queue[boarding - 1]) == cut)
                            ++r.ctx().emplace<PartyBoarding>().split;
                    }
                    if (walk_on)
                        boarding = std::min<usize>(boarding, 1);
                    for (usize i = 0; i < boarding; ++i)
                    {
                        const entt::entity guest = queue[i];
                        if (!r.valid(guest))
                            continue;
                        // An inspector rides free, telling the player when they queued for ages; a swimmer rides a pool
                        // slide free, on the complex's ticket.
                        const bool inspector = r.all_of<Staff>(guest);
                        // One with a coupon for this ride rides free, giving it up.
                        const auto* coupon = r.try_get<Coupon>(guest);
                        const bool free = coupon != nullptr && coupon->ride == attraction.saved && attraction.open;
                        if (free)
                        {
                            r.remove<Coupon>(guest);
                            ++r.ctx().emplace<CouponsUsed>().rides;
                        }
                        const units::Money price = free || r.all_of<Swimmer>(guest) ? units::Money { } : ride_price(&r, &attraction);
                        if (!attraction.open || (!inspector && !pay(&r, guest, price, &Wallet::spent_rides, park::LedgerLine::RideTickets)))
                        {
                            if (attraction.open)
                            {
                                think(&r, guest, ThoughtKind::CantAfford, e, now);
                                r.get<Wallet>(guest).needs_cash = true;
                                if (auto* opinion = r.try_get<Opinion>(e))
                                    turned_away(opinion);
                            }
                            r.get<Errand>(guest) = after_ride(&r, guest, e);
                            continue;
                        }
                        if (!inspector)
                        {
                            attraction.income.value += price.value;
                            ++attraction.customers;
                            if (auto* opinion = r.try_get<Opinion>(e))
                                took(opinion);
                        }
                        else if (r.get<Errand>(guest).queued.value >= kLongQueue.value)
                            tell(&r, guest, Finding::LongQueue, e, now);
                        r.get<Errand>(guest).kind = ErrandKind::Riding;
                        if (through != nullptr && r.all_of<GolfCourse>(e))
                        {
                            // Players hand over their ticket and go round the holes (simulation/golf.cpp).
                            const auto* member = r.try_get<Member>(guest);
                            r.emplace_or_replace<Golfer>(guest, Golfer { .party = member != nullptr && r.valid(member->party) ? member->party : guest });
                            r.emplace_or_replace<RideWalk>(guest, RideWalk { .points = { paths.centre(*entrance_of(&r, e, 0)) }, .pause = { kTuning.queues.ticket.value } });
                        }
                        else if (through != nullptr)
                        {
                            const std::optional<NodeId> out = exit_of(&r, e);
                            RideWalk walk { .points = way_through(through, paths.centre(*entrance_of(&r, e, 0)), paths.centre(*out)), .pause = { kTuning.queues.ticket.value } };
                            walk.points.push_back(paths.centre(*out));
                            r.emplace_or_replace<RideWalk>(guest, std::move(walk));
                        }
                        else if (const usize seat = riders->size(); walk_on && seat < walks->on.size())
                        {
                            RideWalk walk { .points = { walks->ticket }, .pause = { kTuning.queues.ticket.value } };
                            walk.points.insert(walk.points.end(), walks->on[seat].begin(), walks->on[seat].end());
                            r.emplace_or_replace<RideWalk>(guest, std::move(walk));
                        }
                        riders->push_back(guest);
                    }
                    queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(boarding));
                }

                // 2. Leave, or wait on. A walk-through never leaves: each walks out on their own.
                if (riders != nullptr && !upkeep.broken && through == nullptr)
                {
                    // It waits for those still walking to their seats, but for a ride without trains whose longest
                    // wait is up: that shuts its gates on them and starts once they sit.
                    const Departure& rules = departure != nullptr ? *departure : Departure { };
                    const bool walking = std::ranges::any_of(*riders, on_their_way);
                    const bool out_of_wait = fleet == nullptr && rules.max_wait && timer.value >= rules.max_wait->value;
                    // The karts of a race go together, once all are in and open, their seats filled as one.
                    const bool karts_ready = race == nullptr || std::ranges::all_of(fleet->trains, [](const Coaster& c) { return c.doors == Doors::Open; });
                    const usize seated = race == nullptr ? riders->size() : std::ranges::fold_left(fleet->riders, usize { 0 }, [](usize n, const auto& seats) { return n + seats.size(); });
                    const usize seats = race == nullptr ? ride.capacity : ride.capacity * fleet->trains.size();
                    bool go = karts_ready && (attraction.testing ? !walking : departs(&rules, seated, seats, timer.value) && (!walking || out_of_wait));
                    // Told to, a ready train waits for one ready at each station beside it told the same; then all go.
                    // shortcut: only the stations right beside count, not those beside them in turn; upgrade if a row of
                    // three or more synced stations turns up in a park.
                    const auto* beside = r.try_get<StationNeighbours>(e);
                    if (go && station == 0 && fleet != nullptr && !attraction.testing && settings != nullptr && settings->sync && beside != nullptr)
                    {
                        const auto told = [&](entt::entity b) {
                            const auto* d = r.valid(b) ? r.try_get<Departure>(b) : nullptr;
                            return d != nullptr && d->sync && r.all_of<CycleRide>(b);
                        };
                        ride.synced = true;
                        go = ride.released || std::ranges::all_of(beside->rides, [&](entt::entity b) { return !told(b) || r.get<CycleRide>(b).synced; });
                        if (go && !ride.released)
                            for (const entt::entity b : beside->rides)
                                if (told(b))
                                    r.get<CycleRide>(b).released = true;
                    }
                    if (go)
                    {
                        ride.synced = false;
                        ride.released = false;
                        depart(race != nullptr ? seated : static_cast<usize>(std::ranges::count_if(*riders, [&](entt::entity g) { return r.valid(g) && r.get<Errand>(g).station == station; })), timer);
                        if (race != nullptr)
                        {
                            for (Coaster& kart : fleet->trains)
                            {
                                kart.doors = Doors::Closing;
                                kart.doors_for = { };
                            }
                            start_race(race, fleet->trains, &r.get<Dice>(e).state);
                        }
                        else if (fleet != nullptr)
                        {
                            fleet->trains[*standing[station]].doors = Doors::Closing;
                            fleet->trains[*standing[station]].doors_for = { };
                        }
                        else
                        {
                            // A flat ride loads all at once: no shipped ride model has the animations to turn a step
                            // per load. shortcut: a ride in sections runs as one, upgrade if more than the trampoline
                            // splits its seats.
                            ride.phase = RidePhase::Starting;
                            ride.in_phase.value = 0;
                        }
                    }
                    else
                        timer.value += dt;
                }
            }

            // 7. Each station's queue thins in the rain, and empties while the ride is broken or once a train has crashed.
            for (usize station = 0; station <= ride.stops.size(); ++station)
            {
                auto& queue = station == 0 ? ride.queue : ride.stops[station - 1].queue;
                const std::optional<NodeId> entrance = entrance_of(&r, e, station);
                // In the rain, guests with nothing over them leave an open-air ride's queue.
                if (weather.rain && ride.cover.value < kTuning.weather.covered.value)
                {
                    std::erase_if(queue, [&](entt::entity guest) {
                        if (!r.valid(guest) || r.all_of<Umbrella>(guest) || paths.nodes()[r.get<Stride>(guest).from.value].covered || !random::chance(&r.get<Dice>(guest).state, kTuning.weather.rain_leave.value * (weather.storm ? 3 : 1) * dt))
                            return false;
                        think(&r, guest, ThoughtKind::RainKeepsMeOff, e, now);
                        leave_queue(guest, entrance);
                        return true;
                    });
                }
                // A broken ride's queue gives up, put out at the far end of the line; so does a crashed one's, all at once.
                if (upkeep.broken || crashed_now)
                {
                    for (const entt::entity guest : queue)
                    {
                        if (!r.valid(guest))
                            continue;
                        if (upkeep.broken)
                        {
                            auto& mood = r.get<Mood>(guest);
                            mood.happiness.value = clamp01(mood.happiness.value - kTuning.wear.breakdown_gloom.value);
                        }
                        leave_queue(guest, entrance);
                    }
                    queue.clear();
                }
            }

            // 8. When the player asks, a train standing at the start goes, empty if need be, once it has waited its least
            // and another is held up behind it (within a centimetre: positions far round a long track lose that much
            // to rounding).
            const auto* leaving = r.try_get<Departure>(e);
            if (fleet != nullptr && standing[0] && leaving != nullptr && leaving->leave_on_arrival && fleet->trains[*standing[0]].doors == Doors::Open && ride.loading.value >= (leaving->min_wait ? leaving->min_wait->value : 0.0f) && !upkeep.broken && std::ranges::none_of(fleet->riders[*standing[0]], on_their_way))
            {
                for (usize t = 0; t < fleet->trains.size(); ++t)
                    if (t != *standing[0] && fleet->trains[t].running && room_ahead(fleet->trains, t) < 0.01f)
                    {
                        fleet->trains[*standing[0]].doors = Doors::Closing;
                        fleet->trains[*standing[0]].doors_for = { };
                        depart(fleet->riders[*standing[0]].size(), ride.loading);
                    }
            }
        }
    }

    std::optional<NodeId> entrance_of(const entt::registry* r, entt::entity ride, usize station)
    {
        const CycleRide& cycle = r->get<CycleRide>(ride);
        return station > 0 && station <= cycle.stops.size() ? cycle.stops[station - 1].entrance : r->get<Attraction>(ride).entrance;
    }

    std::optional<NodeId> exit_of(const entt::registry* r, entt::entity ride, usize station)
    {
        const CycleRide& cycle = r->get<CycleRide>(ride);
        // A station no path reaches yet lets its riders out where the first station does.
        if (station > 0 && station <= cycle.stops.size())
            if (const auto out = cycle.stops[station - 1].exit.or_else([&] { return cycle.stops[station - 1].entrance; }))
                return out;
        return cycle.exit.or_else([&] { return r->get<Attraction>(ride).entrance; });
    }

    void let_out(entt::registry* r, const PathNetwork* paths, entt::entity guest, entt::entity ride, std::optional<GestureKind> gesture)
    {
        const NodeId out = *exit_of(r, ride, r->get<Errand>(guest).off);
        r->get<Errand>(guest) = after_ride(r, guest, ride);
        stop_at(paths, out, &r->get<Stride>(guest), &r->get<Pose>(guest));
        // Riding across the park, they walk on where they were going; one in a party waits for the others
        // first (phase 5).
        if (auto* crossing = r->try_get<Crossing>(guest); crossing != nullptr && crossing->ride == ride && !r->all_of<Member>(guest))
        {
            r->get<Errand>(guest) = crossing->errand;
            r->get<Stride>(guest).route = std::move(crossing->route);
            r->remove<Crossing>(guest);
        }
        auto& dice = r->get<Dice>(guest).state;
        if (gesture && random::chance(&dice, kTuning.gestures.chance.value))
            r->emplace_or_replace<Gesture>(guest, *gesture, kTuning.gestures.shown.value);
        if (r->get<Mood>(guest).nausea.value >= kTuning.sickness.sick.value && random::chance(&dice, kTuning.sickness.sick_after_ride.value))
            be_sick(r, guest, out);
    }

    RideReaction react(RideReaction now, Felt feel, TrainRun run, units::Share happiness, f32 over, Leanings leanings, CarPlace car, random::RandomState* dice, f32 dt)
    {
        const auto& k = kTuning.reactions;
        if (run != TrainRun::Free)
            return RideReaction::Waiting;
        if (leanings.brace >= k.stoic.value && (feel.vertical > k.strain || std::abs(feel.lateral) > k.strain_across))
            return RideReaction::Strained;
        if (over > k.too_wild.value && leanings.eyes < k.hide_eyes.value && feel.slope < k.diving)
            return RideReaction::CoverEyes;
        bool hands = now == RideReaction::HandsUp && feel.vertical < k.hands_down && std::abs(feel.lateral) < k.hands_down;
        if (!hands && leanings.hands >= (car == CarPlace::Front ? k.timid_front : k.timid).value)
        {
            if (happiness.value > k.thrilled.value)
                hands = random::chance(dice, k.hands_up.value * dt);
            else if (feel.vertical < k.airtime)
                hands = random::chance(dice, k.floating.value * dt);
        }
        return hands ? RideReaction::HandsUp : RideReaction::Calm;
    }

    RideReaction react_flat(RideReaction now, bool running, units::Share happiness, f32 over, Leanings leanings, random::RandomState* dice, f32 dt)
    {
        const auto& k = kTuning.reactions;
        if (!running)
            return RideReaction::Waiting;
        if (over > k.too_wild.value && leanings.eyes < k.hide_eyes.value)
            return RideReaction::CoverEyes;
        if (now == RideReaction::HandsUp)
            return now;
        const bool thrilled = happiness.value > k.thrilled.value || over > -k.suits.value;
        return thrilled && leanings.hands >= k.timid.value && random::chance(dice, k.hands_up.value * dt) ? RideReaction::HandsUp : RideReaction::Calm;
    }

    f32 felt_excitement(f32 excitement, bool coaster, AgeGroup age, bool night)
    {
        if (!coaster || !night)
            return excitement;
        return excitement * (age == AgeGroup::Teen ? 1 + kTuning.night.thrill.value : 1 - kTuning.night.dread.value);
    }

    units::Money ride_worth(const CycleRide* ride)
    {
        const auto& k = kTuning.arrivals;
        const f32 worth = k.ride_worth.value * (ride->excitement.value + k.intensity_worth.value * ride->intensity.value);
        return { std::lround(ride->intensity.value > k.too_intense.value ? worth / 2 : worth) };
    }

} // namespace rct3::simulation
