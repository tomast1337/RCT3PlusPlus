// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/guests.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "park/person/group_editing.hpp"
#include "profiling/profiler.hpp"
#include "simulation/animals.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/name_cheats.hpp"
#include "simulation/opinion.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/souvenirs.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/workers.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace rct3::simulation
{
    namespace guests
    {
        std::optional<Destination> way_off(const entt::registry* r, const PathNetwork* paths, NodeId from)
        {
            std::vector<entt::entity> spawns;
            std::vector<NodeId> nodes;
            for (const auto [e, spawn] : r->view<const GuestSpawn>().each())
            {
                spawns.push_back(e);
                nodes.push_back(spawn.node);
            }
            auto found = nodes.empty() ? std::nullopt : paths->route_nearest(from, nodes);
            if (!found)
                return std::nullopt;
            return Destination { .target = spawns[found->target], .walk = std::move(found->walk) };
        }

        bool pay_entry(entt::registry* r, std::span<const entt::entity> party)
        {
            const units::Money fee = r->ctx().contains<Draw>() ? r->ctx().get<Draw>().entrance_fee : units::Money { };
            if (fee.value <= 0)
                return true;
            const auto free = [&](entt::entity m) {
                const auto* coupon = r->try_get<Coupon>(m);
                return coupon != nullptr && !coupon->ride;
            };
            const auto paying = std::ranges::count_if(party, [&](entt::entity m) { return !free(m); });
            if (std::ranges::fold_left(party, i64 { 0 }, [&](i64 sum, entt::entity m) { return sum + r->get<Wallet>(m).cash.value; }) >= fee.value * static_cast<i64>(paying))
            {
                for (const entt::entity m : party)
                    if (free(m))
                    {
                        r->remove<Coupon>(m);
                        ++r->ctx().emplace<CouponsUsed>().entries;
                    }
                    else
                        pay(r, m, fee, &Wallet::spent_entry, park::LedgerLine::ParkEntranceTickets);
                return true;
            }
            for (const entt::entity m : party)
                --r->ctx().emplace<Turnstile>().in[std::to_underlying(r->get<Visitor>(m).age)];
            ++r->ctx().emplace<Turnstile>().turned_away;
            return false;
        }

        void share(std::optional<Workers&> workers, usize count, std::function<void(usize, usize)> body)
        {
            if (workers)
                workers->for_ranges(count, body);
            else
                body(0, count);
        }

        bool party_map(const entt::registry* r, entt::entity guest)
        {
            if (r->all_of<ParkMap>(guest))
                return true;
            const auto* member = r->try_get<Member>(guest);
            return member != nullptr && r->valid(member->party) && std::ranges::any_of(r->get<Party>(member->party).members, [&](entt::entity m) { return r->all_of<ParkMap>(m); });
        }

        bool pool_full(const entt::registry* r, entt::entity pool, Counting counting)
        {
            const auto* water = r->valid(pool) ? r->try_get<SwimPool>(pool) : nullptr;
            if (water == nullptr)
                return false;
            usize n = 0;
            for (const auto [e, errand] : r->view<const Errand>().each())
            {
                const auto* swimmer = r->try_get<Swimmer>(e);
                const entt::entity room = errand.kind == ErrandKind::Swimming || (counting == Counting::AndOnTheWay && errand.kind == ErrandKind::Heading) ? errand.target : swimmer != nullptr ? swimmer->room : entt::null;
                n += r->valid(room) && r->all_of<PoolDoor>(room) && r->get<PoolDoor>(room).pool == pool;
            }
            return static_cast<f32>(n) >= kTuning.pools.crowd * static_cast<f32>(water->water.size());
        }

        glm::vec2 lane_towards(glm::vec2 was, glm::vec2 want)
        {
            const f32 most = kTuning.walking.lane_drift.value;
            return glm::clamp(was + glm::clamp(want - was, -most, most), -kLaneReach, kLaneReach);
        }

        glm::vec2 counter_lane(glm::vec2 counter, entt::entity guest)
        {
            constexpr f32 kReach = 1.2f;                                       ///< Chosen by eye: just short of kLaneReach
            constexpr std::array<f32, 4> kPlaces { -0.9f, -0.3f, 0.3f, 0.9f }; ///< Chosen by eye: along the counter
            const glm::vec2 across { -counter.y, counter.x };
            return counter * kReach + across * kPlaces[entt::to_integral(guest) % kPlaces.size()];
        }
    } // namespace guests

    namespace
    {
        glm::vec3 lane_point(const PathNetwork* paths, NodeId node, glm::vec2 lane)
        {
            return paths->centre(node) + glm::vec3(lane.x, 0.0f, lane.y);
        }
    } // namespace

    f32 clamp01(f32 v)
    {
        return std::clamp(v, 0.0f, 1.0f);
    }

    f32 swim_wish_needed(f32 temperature)
    {
        const auto& pools = kTuning.pools;
        const f32 cold = pools.chill.value * std::max(0.0f, pools.cool.value - temperature);
        const f32 hot = pools.heat.value * std::max(0.0f, temperature - pools.warm.value);
        return std::max(pools.least_wish.value, kTuning.needs.want.value + cold - hot);
    }

    units::Money worth_of(const Ware* ware, units::Money flat, f32 temperature)
    {
        const usize band = temperature < kTuning.weather.cold.value ? 1 : temperature >= kTuning.weather.hot.value ? 2 : 0;
        return ware->worth[band].value > 0 ? ware->worth[band] : flat;
    }

    bool pay(entt::registry* r, entt::entity guest, units::Money price, units::Money Wallet::* on, park::LedgerLine line)
    {
        // Kept on the thread, so a purchase allocates nothing; pay calls nothing that pays again.
        thread_local std::vector<entt::entity> payers;
        payers.assign(1, guest);
        if (const auto* member = r->try_get<Member>(guest); member != nullptr && r->valid(member->party))
            for (const entt::entity m : r->get<Party>(member->party).members)
                if (m != guest && r->all_of<Wallet>(m))
                    payers.push_back(m);
        // The others richest first, ties kept in order: an insertion sort, as stable as std::stable_sort without the
        // scratch list it allocates.
        const auto cash = [&](entt::entity m) { return r->get<Wallet>(m).cash.value; };
        for (usize i = 2; i < payers.size(); ++i)
            for (usize j = i; j > 1 && cash(payers[j - 1]) < cash(payers[j]); --j)
                std::swap(payers[j - 1], payers[j]);
        if (std::ranges::fold_left(payers, i64 { 0 }, [&](i64 sum, entt::entity m) { return sum + r->get<Wallet>(m).cash.value; }) < price.value)
            return false;
        i64 owed = price.value;
        for (const entt::entity m : payers)
        {
            Wallet& wallet = r->get<Wallet>(m);
            const i64 part = std::clamp(wallet.cash.value, i64 { 0 }, owed);
            wallet.cash.value -= part;
            wallet.spent.value += part;
            if (on != nullptr)
                (wallet.*on).value += part;
            owed -= part;
        }
        r->ctx().emplace<Receipts>().paid[std::to_underlying(line)].value += price.value;
        return true;
    }

    NodeId wander(const PathNetwork* paths, NodeId at, std::optional<NodeId> came, Dice* dice, Walker who, const staff::Patrol* patrol)
    {
        std::array<NodeId, 4> ways { };
        usize count = 0;
        for (const std::optional<NodeId> n : paths->nodes()[at.value].next)
            if (n && n != came && !paths->nodes()[n->value].queue && paths->may_step(at, *n, who) && (patrol == nullptr || patrol->covers(paths->nodes()[n->value].tile)))
                ways[count++] = *n;
        if (count == 0)
            return came && paths->may_step(at, *came, who) ? *came : at;
        return ways[random::below(&dice->state, count)];
    }

    glm::vec2 new_lane(Dice* dice, glm::vec2 was, glm::vec2 slot)
    {
        const glm::vec2 drift { static_cast<f32>(random::between(&dice->state, -kTuning.walking.lane_drift.value, kTuning.walking.lane_drift.value)), static_cast<f32>(random::between(&dice->state, -kTuning.walking.lane_drift.value, kTuning.walking.lane_drift.value)) };
        const f32 reach = kLaneReach - glm::length(slot);
        return guests::lane_towards(was, glm::clamp(was - slot + drift, -reach, reach) + slot);
    }

    f32 step_length(const PathNetwork* paths, const Stride* s)
    {
        return glm::distance(lane_point(paths, s->from, s->lane_from), lane_point(paths, s->to, s->lane_to));
    }

    void walk_on(const PathNetwork* paths, Stride* s, f32 left)
    {
        if (s->from == s->to || s->progress.value != 0 || left <= 0)
            return;
        const f32 length = step_length(paths, s);
        s->progress.value = length > 0 ? std::min(left / length, 1.0f) : 1;
    }

    void face_moved(Pose* pose, f32 dt)
    {
        const glm::vec2 moved { pose->position.x - pose->was.x, pose->position.z - pose->was.z };
        if (glm::dot(moved, moved) < 0.0001f)
            return;
        const f32 turn = std::remainder(math::atan2(moved.x, moved.y) - pose->was_heading.value, 2 * glm::pi<f32>()) / 2;
        const f32 most = kTuning.walking.turn_rate.value * dt;
        pose->heading.value = pose->was_heading.value + std::clamp(turn, -most, most);
    }

    void place(const PathNetwork* paths, const Stride* s, Pose* pose)
    {
        const glm::vec3 a = lane_point(paths, s->from, s->lane_from);
        const glm::vec3 b = lane_point(paths, s->to, s->lane_to);
        pose->position = glm::mix(a, b, clamp01(s->progress.value)); // Within the step, whatever pace a file gave them
        pose->position.y = paths->surface(s->from, s->to, { pose->position.x, pose->position.z });
    }

    bool eating(const entt::registry* r, entt::entity guest)
    {
        const auto* carried = r->try_get<Carried>(guest);
        return carried != nullptr && carried->food && carried->bites > 0;
    }

    bool munching(const entt::registry* r, entt::entity guest)
    {
        const auto* carried = r->try_get<Carried>(guest);
        return carried != nullptr && carried->held && carried->bites > 0;
    }

    void free_hand(entt::registry* r, entt::entity guest, Carried* carried, NodeId at)
    {
        if (carried->pocketed < Carried::kPockets)
            ++carried->pocketed;
        else
            r->emplace<Litter>(r->create(), Litter { at, carried->kind, 0 });
        carried->held = false;
        if (carried->pocketed == 0)
            r->remove<Carried>(guest);
    }

    void bin_empties(entt::registry* r, entt::entity guest, Carried* carried, entt::entity bin)
    {
        auto& b = r->get<Bin>(bin);
        for (bool hand = carried->held && carried->bites == 0; (hand || carried->pocketed > 0) && b.contents + 1 <= b.capacity; hand = false)
        {
            b.contents += 1;
            if (hand)
                carried->held = false;
            else
                --carried->pocketed;
        }
        r->emplace_or_replace<Gesture>(guest, Gesture { .kind = GestureKind::HandOver, .left = kTuning.gestures.shown, .at = bin });
        if (!carried->held && carried->pocketed == 0)
            r->remove<Carried>(guest);
    }

    entt::entity be_sick(entt::registry* r, entt::entity guest, NodeId at)
    {
        const entt::entity mess = r->create();
        r->emplace<Litter>(mess, Litter { .node = at, .vomit = true });
        auto& mood = r->get<Mood>(guest);
        mood.nausea.value = clamp01(mood.nausea.value - kTuning.sickness.relief.value);
        r->emplace_or_replace<Gesture>(guest, GestureKind::Retch, kTuning.gestures.shown.value);
        return mess;
    }

    AgeGroup age_of(const entt::registry* r, entt::entity guest)
    {
        const auto* visitor = r->try_get<Visitor>(guest);
        return visitor != nullptr ? visitor->age : AgeGroup::Adult;
    }

    Taste taste_of(const entt::registry* r, entt::entity guest)
    {
        const auto* taste = r->try_get<Taste>(guest);
        return taste != nullptr ? *taste : Taste { };
    }

    f32 time_of_day(const entt::registry* r)
    {
        const auto* found = r->ctx().find<Daylight>();
        return found != nullptr ? found->time.value : Daylight { }.time.value;
    }

    Weather weather_in(const entt::registry* r)
    {
        const auto* found = r->ctx().find<Weather>();
        return found != nullptr ? *found : Weather { };
    }

    f32 side_after(random::RandomState* dice, f32 ahead)
    {
        const f32 side = kTuning.queues.reach.value * static_cast<f32>(random::between(dice, kTuning.queues.nearest_side.value, 1.0));
        return ahead > 0 || (ahead == 0 && random::chance(dice, 0.5)) ? -side : side;
    }

    void step_guests(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool night, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;

        // 1. What the rest needs: the tick's time, the hurry cheat run down, and whether the sun beats down.
        // shortcut: what counts in steps (rests, huddles, timers) runs at full speed in slow motion; upgrade if
        // slow motion is ever more than a look.
        const f32 dt = kTickSeconds / current_guest_slowdown(&*world);
        world->cheats.hurry.value = std::max(world->cheats.hurry.value - kTickSeconds, 0.0f);
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
        const bool sun = weather.sunny && weather.temperature.value >= kTuning.weather.hot.value;

        phase->emplace("Needs");
        // 2. Needs and moods.
        guests::meet_needs(world, workers, weather, sun, dt);

        // 3. Gestures shown long enough end.
        for (auto [g, gesture] : r.view<Gesture>().each())
            if ((gesture.left.value -= dt) <= 0)
                r.remove<Gesture>(g);

        // 4. Set on edge by a cheat, guests on foot now and then stop to look round behind them, sure they are
        // watched; or, in the other, to take a photo. Under the third they stand and stare at the player till it
        // ends, now and then looking at their watch or shaking their head, fed up with it.
        // shortcut: anyone takes photos, as guests carry no cameras yet; only those with one once they do.
        // shortcut: a staring guest does not react to being clicked, upgrade when clicking a guest can do more
        // than open their window.
        NameCheats& spells = world->cheats;
        for (units::Seconds* left : { &spells.nervous, &spells.photos, &spells.staring })
            left->value = std::max(left->value - kTickSeconds, 0.0f);
        if (spells.nervous.value > 0 || spells.photos.value > 0 || spells.staring.value > 0)
        {
            const auto on_foot = r.view<const Visitor, const Stride, Dice>(entt::exclude<Left, Linger, Watching, Held>) | std::ranges::to<std::vector<entt::entity>>();
            for (const entt::entity g : on_foot)
            {
                random::RandomState* dice = &r.get<Dice>(g).state;
                Gesture* gesture = r.try_get<Gesture>(g);
                if (spells.staring.value > 0)
                {
                    if (gesture == nullptr)
                        r.emplace<Gesture>(g, GestureKind::Stare, spells.staring);
                    else if (gesture->kind == GestureKind::Stare && random::chance(dice, dt / kFidget.value))
                    {
                        *gesture = { .kind = random::chance(dice, 0.5) ? GestureKind::LookWatch : GestureKind::Grumble, .left = kTuning.gestures.shown };
                        think(&r, g, ThoughtKind::Bothered, entt::null, now);
                    }
                    continue;
                }
                if (gesture != nullptr || !random::chance(dice, dt / kSpellGap.value))
                    continue;
                const bool nervous = spells.nervous.value > 0;
                r.emplace<Gesture>(g, nervous ? GestureKind::LookRound : GestureKind::Photo, kTuning.gestures.shown.value);
                if (nervous)
                    think(&r, g, ThoughtKind::Watched, entt::null, now);
            }
        }

        // 5. Glances end, and everyone posed adds the way they moved last tick to how far they walked.
        for (auto [g, glance] : r.view<Glance>().each())
            if ((glance.left.value -= dt) <= 0)
                r.remove<Glance>(g);
        for (auto [_, pose] : r.view<Pose>().each())
        {
            pose.walked.value += glm::distance(glm::vec2(pose.was.x, pose.was.z), glm::vec2(pose.position.x, pose.position.z));
            pose.was = pose.position;
            pose.was_heading.value = pose.heading.value;
        }

        phase->emplace("Walking");
        // 6. Now and then, each open, working ride with more than one station becomes a set of links between them,
        // as long as the wait at the station boarded at, the ride on to the other and getting through both,
        // walked at an adult's pace. Its ticket is the toll.
        guests::link_stations(world);

        // 7. Walking and deciding. Arrivals are noted per guest and dealt with after.
        guests::Walked walked = guests::walk_paths(world, workers, weather, night, sun, dt);

        phase->emplace("Followers");
        // 8. Followers take their leader's step, each in their own place round the party's middle.
        guests::follow_leaders(world, workers, dt);

        phase->emplace("Spacing");
        // 9. People walking the paths near one another step apart, a little at a time, and keep to the right so two
        // meeting head on go round each other. Only those in the same or a neighbouring cell of a grid as fine as
        // the space each keeps are compared. Those sitting, watching, showing how they feel or standing with their
        // party stand still. The grid is a checkerboard: each tick only those in cells of one colour step, twice as
        // far, so half the searching is done for the same push (one crossing into the other colour may step twice running or
        // miss two, which evens out). Each reads the others where they stood before
        // anyone stepped and moves only themselves, so any split of the people can step at once.
        guests::keep_apart(world, workers, dt);

        // 10. Those walking, and staff, face the way they moved.
        for (const auto [e, stride, pose] : r.view<const Stride, Pose>().each())
        {
            const auto* errand = r.try_get<Errand>(e);
            if (errand != nullptr ? errand->kind == ErrandKind::Wandering || errand->kind == ErrandKind::Heading || errand->kind == ErrandKind::Following || errand->kind == ErrandKind::Waiting || errand->kind == ErrandKind::Queueing : r.all_of<Staff>(e))
                face_moved(&pose, dt);
        }

        phase->emplace("Arrivals");
        // 11. Arrivals, in entity order. A leader's followers arrive with them.
        guests::arrive(world, &walked, weather, now);
        // The lists go back to the step's buffers, so the next tick's walking fills them again in place.
        world->buffers.movers = std::move(walked.movers);
        world->buffers.arrived = std::move(walked.arrived);
        world->buffers.crossing = std::move(walked.crossing);
    }

    void step_gates(SimWorld* world, Weather weather)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        constexpr f32 dt = kTickSeconds;
        // 1. Guests outside the park with nowhere to go (just loaded, or put down there by the player) go on to the
        // gate to come in, or off to the nearest spawn point. With no way there they count as in the park.
        for (const entt::entity g : sorted(r.view<const Outside, Errand, Stride>()))
        {
            auto& errand = r.get<Errand>(g);
            auto& stride = r.get<Stride>(g);
            const auto* member = r.try_get<Member>(g);
            if (errand.kind != ErrandKind::Wandering || stride.to.value >= paths.nodes().size() || (member != nullptr && r.get<Party>(member->party).leader != g))
                continue;
            std::optional<guests::Destination> goal;
            if (r.get<Outside>(g).way != Outside::Way::In)
                goal = guests::way_off(&r, &paths, stride.to);
            else
                for (const auto [gate, at_gate] : r.view<const ParkGate>().each())
                    if (auto walk = paths.route(stride.to, at_gate.node))
                    {
                        goal = guests::Destination { .target = gate, .walk = std::move(*walk) };
                        break;
                    }
            if (!goal)
            {
                if (member != nullptr)
                    for (const entt::entity m : r.get<Party>(member->party).members)
                        r.remove<Outside>(m);
                r.remove<Outside>(g);
                continue;
            }
            errand = { ErrandKind::Heading, goal->target, 0 };
            stride.route = std::move(goal->walk);
        }

        // 2. How often parties come: families by day, mostly teens after dark, appearing at one of the park's spawn
        // points to walk to the gate; at the gate itself where no spawn point has a way there.
        f64 arrivals = arrivals_per_second(weather);
        if (const auto* draw = r.ctx().find<Draw>(); draw != nullptr && !r.view<const ParkGate>().empty())
        {
            const auto guests = static_cast<u32>(std::ranges::distance(r.view<const Visitor>(entt::exclude<Left>)));
            const u32 ideal = ideal_guests(&*world);
            // A bigger park draws more till it is full: enough to fill its room in a day's opening, never fewer
            // than a small one's. Once full only the few of a small park still come.
            const f64 fill = guests < ideal ? std::max(1.0, ideal / (kTuning.arrivals.fill.value * kTuning.arrivals.rate.value)) : 1.0;
            arrivals *= fill * drawn(&*draw, guests, ideal, fair_entrance_fee(&*world)) * (1 + draw->advertised);
        }
        if (world->cheats.ghost_town)
            arrivals = 0;
        // 3. The open gates. The park draws its parties as a whole, however many gates it has; each heads for the
        // open gate nearest the spawn point it appears at.
        const auto gates = sorted(r.view<const ParkGate>());
        std::vector<entt::entity> open;
        std::vector<NodeId> entries;
        for (const entt::entity gate : gates)
            if (!r.get<ParkGate>(gate).closed)
            {
                open.push_back(gate);
                entries.push_back(r.get<ParkGate>(gate).node);
            }
        // 4. Now and then a party comes, at a spawn point or the gate.
        if (!gates.empty())
        {
            // The roll is kept on the first gate's dice, so a park with one gate draws as it always did.
            if (!r.all_of<Dice>(gates.front()))
                r.emplace<Dice>(gates.front(), dice_for(&*world, gates.front()));
            auto& dice = r.get<Dice>(gates.front()).state;
            if (!random::chance(&dice, arrivals * dt) || open.empty())
                return;
            const auto spawns = sorted(r.view<const GuestSpawn>());
            std::optional<PathNetwork::NearestRoute> walk;
            NodeId from { };
            for (usize k = 0, first = spawns.empty() ? 0 : random::below(&dice, spawns.size()); k < spawns.size() && !walk; ++k)
            {
                from = r.get<GuestSpawn>(spawns[(first + k) % spawns.size()]).node;
                walk = paths.route_nearest(from, entries);
            }
            const entt::entity gate = open[walk ? walk->target : random::below(&dice, open.size())];
            const NodeId entry = r.get<ParkGate>(gate).node;
            const std::vector<entt::entity> party = admit_party(&*world, &dice, walk ? from : entry);
            // A party a campaign drew may come with its coupons, one each.
            // shortcut: those with a ride's coupon choose rides as anyone does, so some never use it; send them to
            // it first if players notice coupons going unused.
            if (const auto* draw = r.ctx().find<Draw>(); draw != nullptr && draw->advertised > 0)
            {
                const f64 drawn_by = random::unit(&dice) * (1 + draw->advertised) - 1; // Below nought: the park's own
                const bool entry_coupon = drawn_by >= 0 && drawn_by < draw->entry_coupons;
                const bool ride_coupon = draw->coupon_ride && drawn_by >= draw->entry_coupons && drawn_by < draw->entry_coupons + draw->ride_coupons;
                if (entry_coupon || ride_coupon)
                    for (const entt::entity m : party)
                        r.emplace_or_replace<Coupon>(m, Coupon { .ride = ride_coupon ? draw->coupon_ride : std::nullopt });
            }
            if (walk)
            {
                for (const entt::entity m : party)
                    r.emplace<Outside>(m);
                r.get<Errand>(party.front()) = { ErrandKind::Heading, gate, 0 };
                r.get<Stride>(party.front()).route = std::move(walk->walk);
                return;
            }
            // At the gate they pay at once; a party that cannot is gone again.
            if (guests::pay_entry(&r, party))
                return;
            if (const auto* member = r.try_get<Member>(party.front()))
                r.destroy(member->party);
            for (const entt::entity m : party)
                r.destroy(m);
        }
    }

    Gait pick_gait(AgeGroup age, const Mood* mood, Needs needs, random::RandomState* dice)
    {
        const auto& gaits = kTuning.gaits;
        if (mood->nausea.value >= kTuning.sickness.sick.value)
            return Gait::Queasy;
        if (needs.bladder.value >= gaits.bursting.value)
            return Gait::Bursting;
        if (mood->energy.value < gaits.weary.value)
            return Gait::Weary;
        return random::chance(dice, gaits.run[std::to_underlying(age)].value * mood->energy.value) ? Gait::Run : Gait::Walk;
    }

    units::Pace gait_pace(units::Pace walk, units::Share energy, Gait gait)
    {
        const auto& gaits = kTuning.gaits;
        const f64 by_gait = gait == Gait::Run ? gaits.run_pace.value : gait == Gait::Weary ? gaits.weary_pace.value : gait == Gait::Queasy ? gaits.queasy_pace.value : gait == Gait::Bursting ? gaits.bursting_pace.value : 1.0;
        const f64 by_energy = gaits.drained.value + (gaits.fresh.value - gaits.drained.value) * std::clamp(energy.value, 0.0f, 1.0f);
        return { static_cast<f32>(walk.value * by_energy * by_gait) };
    }

    f64 arrivals_per_second(Weather weather)
    {
        f64 rate = kTuning.arrivals.rate.value * (weather.storm ? kTuning.arrivals.storm.value : weather.rain ? kTuning.arrivals.rain.value : 1);
        if (weather.temperature.value < kTuning.weather.cold.value)
            rate *= kTuning.arrivals.cold.value;
        else if (weather.sunny && !weather.rain)
            rate *= kTuning.arrivals.sunny.value;
        return rate;
    }

    u32 ideal_guests(const SimWorld* world)
    {
        const entt::registry& r = world->registry;
        u32 room = 0;
        for (const auto [e, ride, at] : r.view<const CycleRide, const Attraction>().each())
        {
            const auto* upkeep = r.try_get<Upkeep>(e);
            if (at.open && (upkeep == nullptr || !upkeep->broken))
                room += ride.room > 0 ? ride.room : ride.capacity * kTuning.arrivals.guests_per_seat;
        }
        const auto* draw = r.ctx().find<Draw>();
        room += draw != nullptr ? draw->pool_squares * kTuning.arrivals.guests_per_pool_square : 0;
        if (const auto* elsewhere = r.ctx().find<RoomElsewhere>())
            room += elsewhere->guests;
        return static_cast<u32>(std::lround(room * kTuning.arrivals.room_to_spare.value));
    }

    units::Money fair_entrance_fee(const SimWorld* world)
    {
        const entt::registry& r = world->registry;
        i64 over = 0;
        for (const auto [e, ride, at] : r.view<const CycleRide, const Attraction>().each())
        {
            if (!at.open)
                continue;
            over += std::max<i64>(0, ride_worth(&ride).value - ride_price(&r, &at).value);
        }
        return { std::llround(static_cast<f64>(over) * kTuning.arrivals.fair_fee.value) };
    }

    f64 drawn(const Draw* draw, u32 guests, u32 ideal, units::Money fair_fee)
    {
        // Against the plain rate: an unknown park's share, rising in step with the rating to all of it at the plain
        // rating and on past it, up to the famous rating. The park's own generation rate scales all of it: in the
        // original's saves an empty park set to 0.65 drew 0.62 of the guests.
        const tuning::Arrivals& a = kTuning.arrivals;
        const f32 known = std::clamp(draw->rating.value_or(a.plain_rating.value), a.unknown_rating.value, a.famous_rating.value) - a.unknown_rating.value;
        f64 rate = draw->generation_rate * (a.unknown_draw.value + (1 - a.unknown_draw.value) * known / (a.plain_rating.value - a.unknown_rating.value));
        if (guests >= ideal)
            rate *= kTuning.arrivals.crowded.value;
        if (draw->entrance_fee > fair_fee)
            rate *= kTuning.arrivals.overpriced.value;
        if (draw->entrance_fee > fair_fee + fair_fee)
            rate *= kTuning.arrivals.overpriced.value;
        return rate;
    }

    void start_walking(SimWorld* world, entt::entity guest, NodeId at)
    {
        auto& r = world->registry;
        // A guest who already stands somewhere keeps to where they stand on the tile.
        glm::vec2 lane { 0.0f };
        if (const auto* pose = r.try_get<Pose>(guest))
        {
            const glm::vec3 off = pose->position - world->paths.centre(at);
            lane = glm::clamp(glm::vec2(off.x, off.z), -kLaneReach, kLaneReach);
        }
        r.emplace_or_replace<Errand>(guest);
        const auto* visitor = r.try_get<Visitor>(guest);
        const f32 speed = visitor != nullptr ? kTuning.walking.speed[std::to_underlying(visitor->age)].value : Stride { }.speed.value;
        r.emplace_or_replace<Stride>(guest, Stride { .from = at, .to = at, .progress = { 1 }, .speed = { speed }, .lane_from = lane, .lane_to = lane });
        r.emplace_or_replace<Dice>(guest, dice_for(world, guest));
        auto& pose = r.get_or_emplace<Pose>(guest);
        place(&world->paths, &r.get<Stride>(guest), &pose);
        pose.was = pose.position;
        pose.was_heading.value = pose.heading.value;
    }

    std::vector<entt::entity> admit_party(SimWorld* world, random::RandomState* dice, NodeId at)
    {
        entt::registry& r = world->registry;
        // 1. While one of the player's own groups is away it comes in place of strangers, the first in their order,
        // the leader first.
        if (const auto* designed = r.ctx().find<DesignedParties>(); designed != nullptr && !designed->groups.empty())
        {
            std::vector<bool> in(std::min<usize>(designed->groups.size(), usize { std::numeric_limits<u16>::max() } + 1));
            for (const auto [e, d] : r.view<const Designed>(entt::exclude<Left>).each())
                if (d.group < in.size())
                    in[d.group] = true;
            usize g = 0;
            while (g < in.size() && (in[g] || designed->groups[g].members.empty()))
                ++g;
            if (g < in.size())
            {
                const rct3::park::person::GuestGroupFile& group = designed->groups[g];
                const auto leader = static_cast<usize>(std::clamp<i32>(group.leader, 0, static_cast<i32>(group.members.size()) - 1));
                std::vector<usize> order { leader };
                for (usize m = 0; m < group.members.size() && order.size() < kTuning.parties.most_designed; ++m)
                    if (m != leader)
                        order.push_back(m);
                std::vector<Newcomer> who;
                for (const usize m : order)
                {
                    const auto kind = std::to_underlying(rct3::park::person::member_kind(&group.members[m]).value_or(rct3::park::person::PersonKind::AdultMale));
                    who.push_back({ static_cast<AgeGroup>(kind / 2), kind % 2 == 1 });
                }
                std::vector<entt::entity> members = admit_guests(world, dice, at, who, &kTuning.parties.middle);
                for (usize k = 0; k < members.size(); ++k)
                {
                    const rct3::park::person::GroupMember& m = group.members[order[k]];
                    auto& visitor = r.get<Visitor>(members[k]);
                    visitor.name = m.name;
                    visitor.avatar = true;
                    const tuning::TasteBand& band = kTuning.parties.designed[static_cast<usize>(std::clamp(m.ride_intensity, 0, 3))];
                    auto& taste = r.get<Taste>(members[k]);
                    taste.least = band.least;
                    taste.most = band.most;
                    r.emplace<Designed>(members[k], static_cast<u16>(g), static_cast<u16>(order[k]));
                }
                return members;
            }
        }
        // 2. Otherwise a party of the park's mix.
        const auto weights = party_weights(world, is_night(time_of_day(&r)));
        f64 roll = random::unit(dice) * std::reduce(weights.begin(), weights.end());
        usize pick = 0;
        while (pick + 1 < kPartyKinds && roll >= weights[pick])
            roll -= weights[pick++];
        const auto kind = static_cast<PartyKind>(pick);
        const auto* mix = r.ctx().find<PartyMix>();
        // Who comes, the leader first: an adult wherever there are children.
        std::vector<Newcomer> who;
        const bool female = random::chance(dice, 0.5);
        const auto children = [&] {
            for (auto n = random::between(dice, i64 { 1 }, kTuning.parties.most_children); n > 0; --n)
                who.emplace_back(AgeGroup::Child, random::chance(dice, 0.5));
        };
        switch (kind)
        {
            case PartyKind::LoneTeen:
            case PartyKind::LoneAdult:
                who.emplace_back(kind == PartyKind::LoneTeen ? AgeGroup::Teen : AgeGroup::Adult, female);
                break;
            case PartyKind::TeenCouple:
            case PartyKind::AdultCouple:
            {
                const AgeGroup age = kind == PartyKind::TeenCouple ? AgeGroup::Teen : AgeGroup::Adult;
                who = { { age, female }, { age, !female } };
                break;
            }
            case PartyKind::TeenGang:
            case PartyKind::AdultParty:
                for (auto n = random::between(dice, i64 { 2 }, kTuning.parties.most_friends); n > 0; --n)
                    who.emplace_back(kind == PartyKind::TeenGang ? AgeGroup::Teen : AgeGroup::Adult, random::chance(dice, 0.5));
                break;
            case PartyKind::Family:
                who.emplace_back(AgeGroup::Adult, female);
                if (!random::chance(dice, mix != nullptr ? mix->single_parent.value : kTuning.parties.single_parent.value))
                    who.emplace_back(AgeGroup::Adult, !female);
                children();
                break;
            case PartyKind::DayTrip:
                who.emplace_back(AgeGroup::Adult, female);
                children();
                break;
        }
        const tuning::TasteBand band = kind == PartyKind::LoneTeen || kind == PartyKind::TeenGang ? kTuning.parties.thrill : kind == PartyKind::Family || kind == PartyKind::DayTrip ? kTuning.parties.gentle : kTuning.parties.middle;
        return admit_guests(world, dice, at, who, &band);
    }

    std::vector<entt::entity> admit_guests(SimWorld* world, random::RandomState* dice, NodeId at, std::span<const Newcomer> who, const tuning::TasteBand* band)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        std::vector<entt::entity> members;
        for (const auto [age, is_female] : who)
        {
            const entt::entity guest = members.emplace_back(r.create());
            r.emplace<Visitor>(guest, Visitor { .age = age, .female = is_female, .arrived = static_cast<i64>(world->tick) });
            r.emplace<Pose>(guest, paths.centre(at), 0.0f);
            // Some come wishing for a swim already, however much they like pools, and some needing the toilet.
            const auto liking = std::clamp(static_cast<f32>(random::unit(dice)), kTuning.pools.least_liking.value, kTuning.pools.most_liking.value);
            const auto swim = static_cast<f32>(random::unit(dice)) * kTuning.pools.arrival_wish.value;
            r.emplace<Needs>(guest, Needs { .bladder = { static_cast<f32>(random::unit(dice)) * kTuning.arrivals.bladder.value }, .swim = { swim } });
            f64 stomach = random::unit(dice);
            usize level = 0;
            for (; level + 1 < kTuning.arrivals.stomachs.size() && stomach >= kTuning.arrivals.stomachs[level].value; ++level)
                stomach -= kTuning.arrivals.stomachs[level].value;
            const f32 burnt = static_cast<f32>(random::unit(dice)) * kTuning.weather.burnt_on_arrival * std::max(weather_in(&r).temperature.value, 0.0f);
            r.emplace<Mood>(guest, Mood { .happiness = kTuning.arrivals.mood, .energy = world->moods.rested, .tolerance = { kTuning.sickness.tolerance_per_saved_level.value * static_cast<f32>(level + 1) }, .sunburn = { clamp01(burnt) } });
            const auto* draw = r.ctx().find<Draw>();
            // Where the park sets how guests come in, each comes in a little over its setting.
            if (draw != nullptr)
            {
                const auto over = [&](f32 setting, units::Share least, units::Share most) { return std::min(setting + static_cast<f32>(random::between(dice, least.value, most.value)), 1.0f); };
                const auto& lift = kTuning.arrivals;
                if (draw->start_happiness)
                    r.get<Mood>(guest).happiness.value = over(*draw->start_happiness, lift.mood_over_least, lift.mood_over_most);
                if (draw->start_food)
                    r.get<Needs>(guest).hunger.value = 1 - over(*draw->start_food, lift.fullness_over_least, lift.fullness_over_most);
                if (draw->start_drink)
                    r.get<Needs>(guest).thirst.value = 1 - over(*draw->start_drink, lift.fullness_over_least, lift.fullness_over_most);
            }
            const auto spread = [&] { return static_cast<f32>(random::between(dice, -1.0, 1.0)) * kTuning.parties.taste_spread.value; };
            const f32 least = std::clamp(band->least.value + spread(), 0.0f, 1.0f);
            r.emplace<Taste>(guest, least, std::clamp(band->most.value + spread(), least, 1.0f), liking);
            // Around the park's averages, each on its own.
            const auto around = [&](units::Money average, units::Money fallback) { return units::Money { std::llround(static_cast<f64>(average.value > 0 ? average.value : fallback.value) * (1 + random::between(dice, -1.0, 1.0) * kTuning.arrivals.cash_spread.value)) }; };
            const units::Money cash = around(draw != nullptr ? draw->guest_cash : units::Money { }, kTuning.arrivals.cash);
            // Generosity a little either side of 1 for most; some well over, a few far over, as in the original game.
            f32 generosity = 0.9f + 0.2f * static_cast<f32>(random::between(dice, 0.0, 1.0));
            if (random::chance(dice, 0.4))
                generosity += 0.6f * static_cast<f32>(random::between(dice, 0.0, 1.0));
            if (random::chance(dice, 0.05))
                generosity += static_cast<f32>(random::between(dice, 0.0, 1.0));
            r.emplace<Wallet>(guest, Wallet { .cash = cash, .bank = around(draw != nullptr ? draw->guest_bank : units::Money { }, kTuning.arrivals.bank), .generosity = generosity });
            start_walking(world, guest, at);
            ++r.ctx().emplace<Turnstile>().in[static_cast<usize>(age)];
        }
        if (members.size() > 1)
        {
            const entt::entity party = r.create();
            for (const entt::entity m : members)
            {
                r.emplace<Member>(m, party);
                if (m != members.front())
                    r.get<Errand>(m) = { ErrandKind::Following, entt::null, 0 };
            }
            r.emplace<Party>(party, members.front(), members);
        }
        return members;
    }

} // namespace rct3::simulation