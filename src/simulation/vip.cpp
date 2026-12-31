// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/vip.hpp"

#include "core/types.hpp"
#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/objectives.hpp"
#include "simulation/ratings.hpp"
#include "simulation/rides.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "strings/ascii.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace rct3::simulation
{
    namespace
    {
        constexpr f32 kMonth = save::model::GameClock::kUnitsPerMonth;
        constexpr f32 kWeek = save::model::GameClock::kUnitsPerWeek;

        /// Whether `ride` has a train lying wrecked.
        bool crashed(const entt::registry* r, entt::entity ride)
        {
            const auto* wrecks = r->try_get<Wrecks>(ride);
            return wrecks != nullptr && std::ranges::any_of(wrecks->trains, [](const auto& t) { return !t.empty(); });
        }

        bool broken(const entt::registry* r, entt::entity ride)
        {
            const auto* upkeep = r->try_get<Upkeep>(ride);
            return upkeep != nullptr && upkeep->broken;
        }
    } // namespace

    std::string_view vip_name_key(u8 who) noexcept
    {
        // The name each celebrity's own data file gives them, by the number the goals use.
        constexpr std::array<std::string_view, 7> kNames { "", "PoliticianName", "PopStarName", "MovieStarName", "SportsStar1Name", "BobWatermanName", "SmytheName" };
        return who < kNames.size() ? kNames[who] : std::string_view { };
    }

    f32 vip_opinion(const Vip* vip, const save::model::VipTarget* target, f32 happiness)
    {
        using T = save::model::VipTarget;
        i32 wanted = 0;
        i32 seen = 0;
        const auto tick = [&](u32 wish, i32 needed, i32 done) {
            if ((target->wishes & wish) == 0)
                return;
            wanted += needed;
            seen += std::min(done, needed);
        };
        tick(T::kCoasters, std::max(target->coasters_needed, 0), static_cast<i32>(vip->coasters.size()));
        tick(T::kFireworks, 1, vip->fireworks ? 1 : 0);
        tick(T::kThemedArea, 1, vip->themed ? 1 : 0);
        tick(T::kPool, 1, vip->pool ? 1 : 0);
        tick(T::kGalleries, std::max(target->galleries_needed, 0), static_cast<i32>(vip->galleries.size()));
        tick(T::kAnimals, std::max(target->animals_needed, 1), static_cast<i32>(vip->animals.size()));
        return wanted > 0 ? static_cast<f32>(seen) / static_cast<f32>(wanted) : happiness;
    }

    void advance_vips(SimWorld* world, save::model::ObjectiveSet* set, f32 time, f32 game_seconds, park::ParkMessages* messages, const VipSurroundings* around)
    {
        using T = save::model::VipTarget;
        entt::registry& r = world->registry;
        const tuning::Vips& tune = kTuning.vips;
        const i32 level = level_playing(set);
        // 1. Messages naming the VIP, and the rides that count as coasters for them.
        const auto name_of = [&](u8 who) { return around->name ? around->name(who) : std::string { }; };
        const auto tell = [&](std::string_view key, u8 who) { park::post(messages, { .text_key = std::string(key), .subject_name = name_of(who) }); };
        // shortcut: any ride with trains counts as a coaster, as the simulation does not tell coasters from other
        // tracked rides, but a pool's slides do not; tell them apart once it keeps a ride's kind.
        const auto coaster = [&](entt::entity ride, const T& goal) -> std::optional<f32> {
            const auto* cycle = r.try_get<CycleRide>(ride);
            if (cycle == nullptr || !r.all_of<Trains, Attraction>(ride) || pool_ride_pool(world, ride) || cycle->excitement.value * kRatingTop < goal.min_excitement)
                return std::nullopt;
            return cycle->excitement.value;
        };
        // 2. Each VIP goal: a visit judged, one begun, or one under way.
        // shortcut: VIP messages name the VIP but have no camera on them, as guests who came in since the park
        // was loaded have no id a message can keep; point them at the VIP once such guests are given one.
        for (save::model::Condition& c : set->conditions)
        {
            if (!c.vip || c.objective_id != 0)
                continue;
            T& goal = *c.vip;
            // 1. A VIP who has gone home: the visit is judged.
            const auto here = r.view<Vip>();
            const auto mine = std::ranges::find_if(here, [&](entt::entity e) { return here.get<Vip>(e).goal == c.id; });
            if (mine != here.end() && r.all_of<Left>(*mine))
            {
                const Vip& vip = r.get<Vip>(*mine);
                const f32 average = vip.looks > 0 ? vip.happiness_sum / static_cast<f32>(vip.looks) : 0.0f;
                const bool pleased = vip.patience.value > 0 && ((goal.wishes & T::kHappiness) == 0 || average >= goal.target_happiness);
                const bool wishes = (goal.wishes & (T::kCoasters | T::kFireworks | T::kThemedArea | T::kPool | T::kGalleries | T::kAnimals)) != 0;
                const bool well = pleased && (!wishes || vip_opinion(&vip, &goal, average) >= 1.0f);
                tell("VIP_LeftPark", vip.who);
                tell(well ? "VIPCondition_Success" : "VIPCondition_Failure", vip.who);
                if (well)
                    goal.met = true;
                else
                    goal.next_visit = time + static_cast<f32>(goal.retry_months) * kMonth;
                goal.started = goal.seen_fireworks = goal.seen_scenery = goal.been_to_pool = false;
                goal.animals_seen = 0;
                goal.coasters_done.clear();
                goal.galleries_done.clear();
                goal.average_happiness = goal.happiness_known = 0;
                r.remove<Vip>(*mine);
                continue;
            }
            // 2. Met already, or not this level's goal.
            if (goal.met)
                continue;
            if (c.difficulty != level)
            {
                // Not this level's goal yet: its date keeps a little ahead of the calendar.
                while (goal.next_visit < time)
                    goal.next_visit += kMonth;
                continue;
            }
            // 3. Not here yet: warned of a month and a week ahead, then they come in at the gate with their
            // bodyguards.
            if (mine == here.end())
            {
                if (!goal.warned_week && time >= goal.next_visit - kWeek)
                {
                    goal.warned_week = goal.warned_month = true;
                    tell("VIPCondition_WeekNotice", goal.who);
                }
                else if (!goal.warned_month && time >= goal.next_visit - kMonth)
                {
                    goal.warned_month = true;
                    tell("VIPCondition_MonthNotice", goal.who);
                }
                if (time < goal.next_visit)
                    continue;
                const auto gates = r.view<const ParkGate, Dice>();
                if (gates.begin() == gates.end())
                    continue; // The park has no gate yet; they come once it does
                const entt::entity gate = *gates.begin();
                // Celebrities 2 and 3 are women, as their models are. Their bodyguards walk with them as their party.
                constexpr std::array<u8, 2> kWomen { 2, 3 };
                constexpr i32 kMostGuards = 7; ///< Chosen by eye: a party of eight at most keeps the walk together
                const i32 guards = std::clamp(goal.guards, 0, kMostGuards);
                std::vector<Newcomer> who(static_cast<usize>(guards) + 1, Newcomer { AgeGroup::Adult, false });
                who.front().is_female = std::ranges::contains(kWomen, goal.who);
                const NodeId at = gates.get<const ParkGate>(gate).node;
                const std::vector<entt::entity> party = admit_guests(world, &gates.get<Dice>(gate).state, at, who, &kTuning.parties.middle);
                const entt::entity guest = party.front();
                r.get<Visitor>(guest).name = name_of(goal.who);
                for (const entt::entity guard : party | std::views::drop(1))
                    r.emplace<Bodyguard>(guard, guest);
                // Their stops: the coasters they want, most exciting first, then the galleries likewise, then the pool
                // nearest the gate.
                struct ExcitingStop
                {
                    f32 excitement = 0;
                    entt::entity ride { entt::null };
                };
                std::vector<ExcitingStop> coasters;
                if ((goal.wishes & T::kCoasters) != 0)
                    for (const entt::entity ride : sorted(r.view<const CycleRide>()))
                        if (const auto excitement = coaster(ride, goal))
                            coasters.push_back({ .excitement = *excitement, .ride = ride });
                std::ranges::stable_sort(coasters, std::greater { }, &ExcitingStop::excitement);
                std::vector<entt::entity> stops { std::from_range, coasters | std::views::transform(&ExcitingStop::ride) };
                // shortcut: any gallery counts, however exciting, as enclosures rate on a scale of their own and not
                // the one min_gallery_excitement is on; hold galleries to it once their ratings are fitted to saves.
                if ((goal.wishes & T::kGalleries) != 0)
                {
                    std::vector<ExcitingStop> galleries;
                    for (const entt::entity gallery : sorted(r.view<const Gallery, const Attraction>()))
                        if (r.get<const Attraction>(gallery).entrance)
                            galleries.push_back({ .excitement = r.get<const Gallery>(gallery).excitement.value, .ride = gallery });
                    std::ranges::stable_sort(galleries, std::greater { }, &ExcitingStop::excitement);
                    stops.append_range(galleries | std::views::transform(&ExcitingStop::ride));
                }
                if ((goal.wishes & T::kPool) != 0)
                {
                    std::vector<entt::entity> doors;
                    std::vector<NodeId> entrances;
                    for (const entt::entity door : sorted(r.view<const PoolDoor, const Attraction>()))
                        if (const auto& entrance = r.get<const Attraction>(door).entrance)
                        {
                            doors.push_back(door);
                            entrances.push_back(*entrance);
                        }
                    if (auto nearest = world->paths.route_nearest(at, entrances))
                        stops.push_back(doors[nearest->target]);
                    else if (!doors.empty())
                        stops.push_back(doors.front()); // They say there is no way to it
                }
                // A visit cut short by the park being saved and loaded again goes on from what they had done.
                // shortcut: the time they had spent in the park is not kept, so they stay their full months again;
                // keep it once the VIP themselves are saved.
                std::vector<entt::entity> ridden;
                std::vector<entt::entity> watched;
                // shortcut: animals seen before are kept only as a count, so one of them may count again; keep
                // which ones once animals are saved with ids the goal can name.
                std::vector<entt::entity> seen(goal.started ? static_cast<usize>(std::max(goal.animals_seen, 0)) : 0, entt::null);
                if (goal.started)
                    for (const auto [ride, attraction] : r.view<const Attraction>().each())
                    {
                        if (attraction.saved != 0 && std::ranges::contains(goal.coasters_done, attraction.saved))
                            ridden.push_back(ride);
                        if (attraction.saved != 0 && std::ranges::contains(goal.galleries_done, attraction.saved))
                            watched.push_back(ride);
                    }
                const u32 looks = goal.started ? static_cast<u32>(std::max(goal.happiness_known, 0.0f)) : 0;
                r.emplace<Vip>(guest, Vip { .goal = c.id, .who = goal.who, .coasters = std::move(ridden), .fireworks = goal.started && goal.seen_fireworks, .themed = goal.started && goal.seen_scenery, .came = time, .look = tune.look, .happiness_sum = goal.average_happiness * static_cast<f32>(looks), .looks = looks, .pool = goal.started && goal.been_to_pool, .stops = std::move(stops), .galleries = std::move(watched), .animals = std::move(seen) });
                goal.started = goal.ever_visited = true;
                goal.warned_week = goal.warned_month = false;
                tell("VIP_ArrivedInPark", goal.who);
                continue;
            }
            // 4. In the park: they look round every so often.
            const entt::entity guest = *mine;
            Vip& vip = r.get<Vip>(guest);
            vip.look.value -= game_seconds;
            if (vip.look.value > 0 || vip.leaving)
                continue;
            vip.look = tune.look;
            const f32 happiness = r.all_of<Mood>(guest) ? r.get<Mood>(guest).happiness.value : 0.0f;
            vip.happiness_sum += happiness;
            ++vip.looks;
            if (vip.patience.value > 0)
                vip.patience.value = std::min(vip.patience.value + happiness * tune.cheer.value, 1.0f);
            const auto lose = [&](f32 tolerance, f32 share) {
                if (tolerance > 0)
                    vip.patience.value = std::max(vip.patience.value - share / tolerance, 0.0f);
            };
            // 5. Litter round them and rides breaking down wear their patience; coasters ridden and a swim count.
            if ((goal.wishes & T::kLitter) != 0)
                if (const auto* stride = r.try_get<Stride>(guest))
                {
                    const auto near = std::ranges::count_if(r.view<const Litter>().each(), [&](const auto& l) { return std::get<1>(l).node == stride->from || std::get<1>(l).node == stride->to; });
                    if (near > 0)
                        lose(goal.litter_tolerance, near >= tune.heap ? 1.0f : tune.few.value);
                }
            // Dung about them wears a VIP who minds it as litter does, and each different animal of the species they
            // came for counts once it is out in sight, up to as many as they want to see.
            if (const auto* pose = r.try_get<Pose>(guest))
            {
                const auto within = [&](glm::vec3 at, units::Distance reach) { return glm::distance(at, pose->position) <= reach.value; };
                if ((goal.wishes & T::kDung) != 0)
                {
                    const auto near = std::ranges::count_if(r.view<const Dung, const Pose>().each(), [&](const auto& d) { return within(std::get<2>(d).position, tune.dung_reach); });
                    if (near > 0)
                        lose(goal.dung_tolerance, near >= tune.heap ? 1.0f : tune.few.value);
                }
                if ((goal.wishes & T::kAnimals) != 0)
                    for (const auto [e, animal, at] : r.view<const Animal, const Pose>(entt::exclude<Held>).each())
                        if (std::cmp_less(vip.animals.size(), std::max(goal.animals_needed, 1)) && animal.job != AnimalJob::Crated && strings::equals_ignoring_case(animal.species, goal.species) && within(at.position, tune.sight) && !std::ranges::contains(vip.animals, e))
                            vip.animals.push_back(e);
            }
            Errand& errand = r.get<Errand>(guest);
            if (errand.kind == ErrandKind::Riding && r.valid(errand.target))
            {
                const entt::entity ride = errand.target;
                if ((goal.wishes & T::kBreakdowns) != 0 && (broken(&r, ride) || crashed(&r, ride)))
                    lose(goal.breakdown_tolerance, 1.0f);
                if (coaster(ride, goal) && !std::ranges::contains(vip.coasters, ride))
                    vip.coasters.push_back(ride);
            }
            if (errand.kind == ErrandKind::Swimming)
                vip.pool = true;
            if (errand.kind == ErrandKind::Buying && r.valid(errand.target) && r.all_of<Gallery>(errand.target) && !std::ranges::contains(vip.galleries, errand.target))
                vip.galleries.push_back(errand.target);
            // 6. On to their next stop once free, past those they are done with: a coaster ridden (or as many as they
            // want), a pool swum in, one pulled down. Held up there, they say why, again later, then give it up.
            {
                const auto done_with = [&](entt::entity stop) {
                    if (!r.valid(stop) || !r.all_of<Attraction>(stop))
                        return true;
                    if (r.all_of<PoolDoor>(stop))
                        return vip.pool;
                    if (r.all_of<Gallery>(stop))
                        return std::ranges::contains(vip.galleries, stop) || std::cmp_greater_equal(vip.galleries.size(), goal.galleries_needed);
                    return std::ranges::contains(vip.coasters, stop) || std::cmp_greater_equal(vip.coasters.size(), goal.coasters_needed);
                };
                while (vip.next_stop < vip.stops.size() && done_with(vip.stops[vip.next_stop]))
                {
                    ++vip.next_stop;
                    vip.snag = VipSnag::None;
                }
                // On the way there too: a stop that closes, breaks down or crashes meanwhile stops them.
                const bool on_way = vip.next_stop < vip.stops.size() && errand.kind == ErrandKind::Heading && errand.target == vip.stops[vip.next_stop];
                if (vip.next_stop < vip.stops.size() && (errand.kind == ErrandKind::Wandering || on_way))
                {
                    const entt::entity stop = vip.stops[vip.next_stop];
                    const Attraction& attraction = r.get<Attraction>(stop);
                    Stride& stride = r.get<Stride>(guest);
                    auto walk = !on_way && attraction.entrance ? world->paths.route(stride.to, *attraction.entrance, Walker::Guest, r.get<Wallet>(guest).cash.value) : std::nullopt;
                    const VipSnag snag = crashed(&r, stop) ? VipSnag::Crashed : broken(&r, stop) ? VipSnag::Broken : !attraction.open ? VipSnag::Closed : !on_way && !walk ? VipSnag::NoWay : VipSnag::None;
                    // What they say, first and again, by VipSnag.
                    constexpr std::array<std::array<std::string_view, 2>, 5> kSay { {
                        { },
                        { "VIP_AttractionClosed", "VIP_AttractionClosed2" },
                        { "VIP_AttractionBroken", "VIP_AttractionBroken2" },
                        { "VIP_AttractionCrashed", "VIP_AttractionCrashed2" },
                        { "VIP_CantGetToWaypoint", "VIP_CantGetToWaypoint2" },
                    } };
                    const auto& say = kSay[std::to_underlying(snag)];
                    if (on_way && snag != VipSnag::None)
                    {
                        errand = { ErrandKind::Wandering, entt::null, 0 };
                        stride.route.clear();
                    }
                    if (snag == VipSnag::None)
                    {
                        if (walk)
                        {
                            errand = { ErrandKind::Heading, stop, 0 };
                            stride.route = std::move(*walk);
                        }
                        vip.snag = VipSnag::None;
                    }
                    else if (snag != vip.snag)
                    {
                        tell(say[0], vip.who);
                        vip.snag = snag;
                        vip.snagged = { };
                        vip.nagged = false;
                    }
                    else if (vip.snagged.value += tune.look.value; !vip.nagged && vip.snagged.value >= tune.nag.value)
                    {
                        tell(say[1], vip.who);
                        vip.snagged = { };
                        vip.nagged = true;
                    }
                    else if (vip.nagged && vip.snagged.value >= tune.give_up.value)
                    {
                        tell("VIP_GivenUpTryingToGetToWaypoint", vip.who);
                        ++vip.next_stop;
                        vip.snag = VipSnag::None;
                    }
                }
            }
            // 7. A display counts once they have stopped to watch it; one going up elsewhere in the park does not.
            if (const auto* watcher = r.try_get<FireworkWatcher>(guest); watcher != nullptr && watcher->stage == entt::null)
                vip.fireworks = true;
            if ((goal.wishes & T::kThemedArea) != 0 && around->themed && r.all_of<Pose>(guest) && around->themed(r.get<Pose>(guest).position, goal.theme, tune.reach) >= goal.scenery_needed)
                vip.themed = true;
            // 8. What they have done so far goes with the goal, for a park saved during the visit.
            goal.seen_fireworks = vip.fireworks;
            goal.seen_scenery = vip.themed;
            goal.been_to_pool = vip.pool;
            goal.animals_seen = static_cast<i32>(vip.animals.size());
            goal.coasters_done.clear();
            for (const entt::entity ride : vip.coasters)
                if (const auto* attraction = r.try_get<Attraction>(ride); attraction != nullptr && attraction->saved != 0)
                    goal.coasters_done.push_back(attraction->saved);
            goal.galleries_done.clear();
            for (const entt::entity gallery : vip.galleries)
                if (const auto* attraction = r.try_get<Attraction>(gallery); attraction != nullptr && attraction->saved != 0)
                    goal.galleries_done.push_back(attraction->saved);
            goal.average_happiness = vip.happiness_sum / static_cast<f32>(vip.looks);
            goal.happiness_known = static_cast<f32>(vip.looks);
            // 9. Each autograph signed since the last look wears a VIP who minds hunters down a little.
            if ((goal.wishes & T::kAutographs) != 0)
                lose(goal.autograph_tolerance, static_cast<f32>(vip.signatures));
            vip.signatures = 0;
            if (vip.patience.value <= 0 || time - vip.came >= static_cast<f32>(goal.months_to_stay) * kMonth)
            {
                vip.leaving = true;
                tell("VIP_IsLeavingPark", vip.who);
            }
        }
    }

} // namespace rct3::simulation
