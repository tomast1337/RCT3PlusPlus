// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/systems.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "park/terrain_mesh.hpp"
#include "profiling/profiler.hpp"
#include "simulation/animal_looks.hpp"
#include "simulation/animals.hpp"
#include "simulation/balloons.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/crowds.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/golf.hpp"
#include "simulation/guest_edits.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/state.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/work.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/workers.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <queue>
#include <ranges>
#include <set>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    void think(entt::registry* r, entt::entity guest, ThoughtKind kind, entt::entity about, f32 now)
    {
        auto& thoughts = r->get_or_emplace<Thoughts>(guest);
        if (std::ranges::any_of(thoughts.recent, [&](const Thought& t) { return t.kind == kind && t.about == about && now - t.time.value < kTuning.thoughts.rethink.value; }))
            return;
        const auto variant = static_cast<u32>(random::next(&r->get<Dice>(guest).state));
        thoughts.recent.insert(thoughts.recent.begin(), Thought { kind, about, now, variant });
        if (thoughts.recent.size() > kTuning.thoughts.kept)
            thoughts.recent.pop_back();
        ++thoughts.had;
    }

    void stop_at(const PathNetwork* paths, NodeId node, Stride* stride, Pose* pose)
    {
        stride->from = node;
        stride->to = node;
        stride->progress.value = 1;
        stride->route.clear();
        place(paths, stride, pose);
    }

    void tell(entt::registry* r, entt::entity inspector, Finding finding, entt::entity about, f32 now)
    {
        auto& told = r->get_or_emplace<staff::Rounds>(inspector).told;
        std::erase_if(told, [&](const auto& t) { return now - t.when.value >= kTuning.inspector.quiet.value; });
        if (std::ranges::any_of(told, [&](const auto& t) { return t.about == about && t.finding == finding; }))
            return;
        told.emplace_back(about, finding, units::Seconds { now });
        r->ctx().emplace<Findings>().found.emplace_back(finding, about);
    }

    Pose between_steps(const Pose* pose, f32 along)
    {
        const f32 turn = std::remainder(pose->heading.value - pose->was_heading.value, 2 * glm::pi<f32>());
        const f32 walked = pose->walked.value + along * glm::distance(glm::vec2(pose->was.x, pose->was.z), glm::vec2(pose->position.x, pose->position.z));
        return { glm::mix(pose->was, pose->position, along), pose->was_heading.value + turn * along, pose->was, pose->was_heading.value, walked };
    }

    std::optional<f32> cannon_turn(f32 heading, glm::vec2 way, f32 most)
    {
        const f32 turn = std::remainder(math::atan2(way.x, way.y) - heading, 2 * glm::pi<f32>());
        if (std::abs(turn) > most)
            return std::nullopt;
        return turn;
    }

    bool is_night(f32 time)
    {
        return time >= kTuning.night.dusk.value || time < kTuning.night.dawn.value;
    }

    u32 ticks(f32 seconds)
    {
        return static_cast<u32>(std::ceil(std::max(seconds, 0.0f) / kTickSeconds));
    }

    namespace
    {
        /// Whether a guest doing `kind` is walking the paths.
        bool walking(ErrandKind kind)
        {
            return kind == ErrandKind::Wandering || kind == ErrandKind::Heading || kind == ErrandKind::Following || kind == ErrandKind::Waiting;
        }

        /// The gates, litter, path items and vandals, then the staff and the crowds, for one tick: after the guests
        /// have walked and bought.
        void tidy(SimWorld* world)
        {
            entt::registry& r = world->registry;
            const PathNetwork& paths = world->paths;
            constexpr f32 dt = kTickSeconds;
            const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
            const Weather weather = weather_in(&r);
            auto& vandalism = r.ctx().emplace<Vandalism>();
            // 1. Guests outside the park walk to the gate, and new parties come (simulation/guests.cpp); vandalism
            // fades from memory.
            step_gates(world, weather);
            vandalism.recent *= math::exp(-dt / kTuning.vandals.fade.value);
            if (vandalism.since_warning)
                vandalism.since_warning->value += dt;

            // 2. What lies and stands on each tile, in entity order. Emptying a tile's list keeps its memory for the next tick.
            StepBuffers& buffers = world->buffers;
            auto& litter_at = buffers.litter_at;
            auto& items_at = buffers.items_at;
            for (auto& [node, list] : litter_at)
                list.clear();
            for (auto& [node, list] : items_at)
                list.clear();
            for (const entt::entity e : sorted(r.view<Litter>()))
            {
                auto& piece = r.get<Litter>(e);
                piece.age.value += dt;
                litter_at[piece.node].push_back(e);
            }
            auto& speakers = buffers.speakers;
            speakers.clear();
            for (const entt::entity e : sorted(r.view<const PathItem>()))
            {
                items_at[r.get<PathItem>(e).node].push_back(e);
                // A speaker switched off is not heard.
                if (const auto* setup = r.try_get<ItemSetup>(e); r.get<PathItem>(e).kind == PathItemKind::Speaker && (setup == nullptr || setup->playing))
                    speakers.push_back(e);
            }
            const auto items = [&](NodeId node) -> std::span<const entt::entity> {
                const auto found = items_at.find(node);
                return found != items_at.end() ? std::span<const entt::entity>(found->second) : std::span<const entt::entity> { };
            };
            const auto litter_on = [&](NodeId node) {
                const auto found = litter_at.find(node);
                return found != litter_at.end() ? found->second.size() : 0;
            };
            // 3. The tiles guards keep vandals off: theirs and those a few steps along the paths from it.
            auto& guarded = buffers.guarded;
            guarded.assign(paths.nodes().size(), false);
            f32 guards = 0;
            for (const auto [e, staff, stride] : r.view<const Staff, const Stride>().each())
            {
                if (staff.role != StaffRole::Guard || stride.to.value >= paths.nodes().size())
                    continue;
                ++guards;
                auto& ring = buffers.ring;
                auto& next = buffers.next;
                ring.assign(1, stride.to);
                guarded[stride.to.value] = true;
                for (i32 step = 0; step < kTuning.vandals.guard_reach; ++step)
                {
                    next.clear();
                    for (const NodeId n : ring)
                        for (const std::optional<NodeId> m : paths.nodes()[n.value].next)
                            if (m && !guarded[m->value])
                            {
                                guarded[m->value] = true;
                                next.push_back(*m);
                            }
                    std::swap(ring, next);
                }
            }

            // 4. Guests: glum on dirty or vandalised paths, binning or dropping their rubbish, and the angriest breaking things.
            {
                const auto guests_view = r.view<const Errand, const Stride, Mood, Dice, const Needs>(entt::exclude<Staff>); // Not an inspector on a visit
                const bool pool_open = std::ranges::any_of(r.view<const PoolDoor, const Attraction>().each(), [](const auto& room) { return std::get<2>(room).open; });
                // Who sits on seat `seat` of bench `bench`, if anyone, and whether they are getting up.
                const auto sitter = [&](entt::entity bench, i32 seat) -> std::optional<const Linger&> {
                    for (const auto [g, linger] : r.view<const Linger>().each())
                        if (linger.bench == bench && linger.seat == seat)
                            return linger;
                    return std::nullopt;
                };
                // How often a guest with empties drops one, for the guards about.
                std::vector<entt::entity>& guests = buffers.litterers;
                sorted(guests_view, &guests);
                const bool animals_about = !r.view<const Animal>().empty();
                const f64 littering = world->moods.drop.value / (1 + guards * world->moods.guard_calm / std::max(static_cast<f32>(guests.size()), 1.0f));
                for (const entt::entity g : guests)
                {
                    auto [errand, stride, mood, dice, needs] = guests_view.get(g);
                    if (!walking(errand.kind) || stride.from.value >= paths.nodes().size() || stride.to.value >= paths.nodes().size())
                        continue;
                    // 1. Every so often, once the park has run a while, a guest takes in what is round them, walking or
                    // stopped, unless taken up with a show: sick or litter on the path, or else plenty of scenery, or else
                    // a tidy, unspoilt path. Each at their own moment, by who they are.
                    const f32 look = kTuning.surroundings.look.value;
                    constexpr u32 kPhases = 101; ///< Moments of the interval their looks are spread over, by id
                    const f32 phase = static_cast<f32>(entt::to_integral(g) % kPhases) / kPhases * look;
                    if (now > look && r.all_of<Visitor>(g) && !r.any_of<Watching, Gesture>(g) && std::floor((now + phase) / look) != std::floor((now - dt + phase) / look))
                    {
                        const NodeId here = stride.from;
                        const auto* near = r.ctx().find<SceneryNear>();
                        const bool clean = litter_on(here) == 0 && std::ranges::none_of(paths.nodes()[here.value].next, [&](std::optional<NodeId> m) { return m && litter_on(*m) > 0; });
                        const bool whole = std::ranges::none_of(items(here), [&](entt::entity i) { return r.get<PathItem>(i).broken; });
                        const auto dirt = litter_at.find(here);
                        const bool sick = dirt != litter_at.end() && std::ranges::any_of(dirt->second, [&](entt::entity l) { return r.get<Litter>(l).vomit; });
                        if (sick || litter_on(here) >= kTuning.litter.dirty_path)
                        {
                            think(&r, g, sick ? ThoughtKind::Vomit : ThoughtKind::Litter, entt::null, now);
                            mood.happiness.value = clamp01(mood.happiness.value - kTuning.surroundings.dirt_gloom.value);
                        }
                        else if (near != nullptr && here.value < near->by_node.size() && near->by_node[here.value] >= kTuning.surroundings.great)
                        {
                            think(&r, g, ThoughtKind::GreatScenery, entt::null, now);
                            mood.happiness.value = clamp01(mood.happiness.value + kTuning.surroundings.great_cheer.value);
                        }
                        else if (clean && whole)
                        {
                            think(&r, g, ThoughtKind::ReallyTidy, entt::null, now);
                            mood.happiness.value = clamp01(mood.happiness.value + kTuning.surroundings.tidy_cheer.value);
                        }
                    }
                    // 2. In a park with animals, a guest walking about looks at the nearest in sight every so often, each at
                    // a moment of their own.
                    if (animals_about && r.all_of<Visitor>(g) && !r.any_of<Watching, Gesture>(g))
                    {
                        const auto& k = kAnimalLookRates;
                        const auto again = [&] { return units::Seconds { now + k.every.value + k.spread.value * static_cast<f32>(random::between(&dice.state, 0.0, 1.0)) }; };
                        auto& watch = r.get_or_emplace<AnimalWatch>(g, AnimalWatch { .next = again() });
                        if (now >= watch.next.value)
                        {
                            watch.next = again();
                            if (const auto seen = animal_in_sight(&r, r.get<Pose>(g).position))
                                (void)look_at_animal(&r, g, *seen, &k.walking, now);
                        }
                    }
                    // 3. Sitting rests a guest, watching cheers them; then they walk on.
                    if (auto* linger = r.try_get<Linger>(g))
                    {
                        linger->left.value -= dt;
                        if (linger->at != PathItemKind::Bench)
                        {
                            if (linger->at != PathItemKind::PassportPost)
                                mood.happiness.value = clamp01(mood.happiness.value + kTuning.facilities.sight_cheer.value * dt);
                            // Firing a water cannon: they keep it on one guest a while, then now and then swing it on to
                            // another in reach, who gets soaked while it is on them.
                            if (linger->at == PathItemKind::WaterCannon && r.all_of<Pose>(g))
                            {
                                const glm::vec3 from = r.get<Pose>(g).position;
                                const f32 reach = kTuning.surroundings.cannon_reach.value;
                                // Only those in front of it: it turns so far, and never back on its firer. Riders are
                                // where the middle of their car is, or their boat once it is out; those on other rides
                                // are out of its reach. Swimmers riding a slide or a river move with it, so they are where
                                // they stand.
                                const auto* cannon = r.valid(linger->bench) ? r.try_get<PathItem>(linger->bench) : nullptr;
                                const auto where = [&](entt::entity t) -> std::optional<glm::vec3> {
                                    const auto* errand = r.try_get<Errand>(t);
                                    if (errand == nullptr || errand->kind != ErrandKind::Riding || r.all_of<Swimmer>(t))
                                        return r.get<Pose>(t).position;
                                    if (!r.valid(errand->target))
                                        return std::nullopt;
                                    const auto* ride = r.try_get<CycleRide>(errand->target);
                                    // Seated front to back, the ride's seats shared out evenly over each train's cars.
                                    if (const auto* fleet = r.try_get<Trains>(errand->target))
                                        for (usize k = 0; k < fleet->trains.size() && k < fleet->riders.size(); ++k)
                                            if (const Coaster& train = fleet->trains[k]; train.points.size() >= 2 && train.points.size() == train.distance.size() && std::ranges::contains(fleet->riders[k], t))
                                            {
                                                const usize cars = static_cast<usize>(std::max(train.cars, 1));
                                                const usize per_car = std::max<usize>((ride != nullptr ? ride->capacity : 0) / cars, 1);
                                                const usize seat = static_cast<usize>(std::ranges::find(fleet->riders[k], t) - fleet->riders[k].begin());
                                                const f32 car = static_cast<f32>(std::min(seat / per_car, cars - 1));
                                                return track_point(&train, train.at - (car + 0.5f) * train.train_length / static_cast<f32>(cars));
                                            }
                                    // shortcut: a boat's riders are taken to fill its boats in turn, as many to each as
                                    // its seats share out; upgrade when each boat keeps its own riders. Boats are on the
                                    // firer's level.
                                    const auto* boats = r.try_get<Boats>(errand->target);
                                    if (boats == nullptr || ride == nullptr || boats->boats.empty())
                                        return std::nullopt;
                                    const auto seat = std::ranges::find(ride->riders, t);
                                    const usize each = std::max<usize>(ride->capacity / boats->boats.size(), 1);
                                    const usize k = static_cast<usize>(seat - ride->riders.begin()) / each;
                                    if (seat == ride->riders.end() || k >= boats->boats.size() || boats->boats[k].state == Sailing::Docked)
                                        return std::nullopt;
                                    return glm::vec3 { boats->boats[k].at.x, from.y, boats->boats[k].at.y };
                                };
                                const auto in_reach = [&](entt::entity t) {
                                    if (t == g || cannon == nullptr || !r.valid(t) || !r.all_of<Pose, Mood, Visitor>(t) || r.any_of<Staff>(t))
                                        return false;
                                    const std::optional<glm::vec3> spot = where(t);
                                    if (!spot)
                                        return false;
                                    const glm::vec3 to = *spot - from;
                                    return glm::length(to) <= reach && cannon_turn(cannon->heading, { to.x, to.z }, kTuning.surroundings.cannon_swing.value).has_value();
                                };
                                linger->sat.value += dt;
                                if (!in_reach(linger->target) || (linger->sat.value >= kTuning.surroundings.cannon_hold.value && random::chance(&dice.state, kTuning.surroundings.retarget.value * dt)))
                                {
                                    linger->sat = { };
                                    std::vector<entt::entity> near;
                                    for (const entt::entity t : r.view<const Pose, const Visitor>())
                                        if (in_reach(t))
                                            near.push_back(t);
                                    std::ranges::sort(near);
                                    linger->target = near.empty() ? entt::null : near[random::below(&dice.state, near.size())];
                                }
                                // A rider goes by in a moment, so one hit drenches them, though seated they neither
                                // flinch nor think of it then.
                                if (r.valid(linger->target))
                                {
                                    Mood& soaked = r.get<Mood>(linger->target);
                                    const auto* errand = r.try_get<Errand>(linger->target);
                                    soaked.wet.value = errand != nullptr && errand->kind == ErrandKind::Riding ? 1.0f : clamp01(soaked.wet.value + kTuning.surroundings.soaking.value * dt);
                                }
                            }
                            if (linger->left.value <= 0)
                                r.remove<Linger>(g);
                            continue;
                        }
                        // Rested up to where guests keep their energy, never down from above it.
                        mood.energy.value = std::max(mood.energy.value, std::min(mood.energy.value + world->moods.rest.value * dt, world->moods.rested.value));
                        mood.nausea.value = clamp01(mood.nausea.value - world->moods.sitting_settle.value * dt);
                        linger->sat.value += dt;
                        // Nobody stays sitting once they, or their party, set off home.
                        if (!linger->rising && going_home(&r, g))
                        {
                            linger->rising = true;
                            linger->left = kTuning.facilities.rise;
                        }
                        if (linger->rising)
                        {
                            if (linger->left.value <= 0)
                                r.remove<Linger>(g);
                            continue;
                        }
                        // Up once no longer worn out or sick and done eating, the more rested the sooner; someone beside them
                        // keeps them chatting.
                        const bool needy = mood.energy.value < world->moods.tired.value || mood.nausea.value >= kTuning.needs.want.value || munching(&r, g);
                        const auto mate = [&](i32 seat) { return r.valid(linger->bench) && seat >= 0 && sitter(linger->bench, seat) && !sitter(linger->bench, seat)->rising; };
                        const f32 chat = mate(linger->seat - 1) || mate(linger->seat + 1) ? world->moods.chatting : 1;
                        if (linger->left.value <= 0 && !needy && random::chance(&dice.state, world->moods.stand.value * dt * mood.energy.value / chat))
                        {
                            linger->rising = true;
                            linger->left = kTuning.facilities.rise;
                        }
                        continue;
                    }
                    // 4. What a guest just come to a tile thinks of themselves and of the path.
                    if (stride.fresh)
                    {
                        const auto about = [&](ThoughtKind kind, bool when) {
                            if (when)
                                think(&r, g, kind, entt::null, now);
                        };
                        about(ThoughtKind::Hungry, needs.hunger.value >= kTuning.needs.seek.value);
                        about(ThoughtKind::Thirsty, needs.thirst.value >= kTuning.needs.seek.value);
                        about(ThoughtKind::Toilet, needs.bladder.value >= kTuning.needs.seek_toilet.value);
                        about(ThoughtKind::Tired, mood.energy.value < world->moods.tired.value);
                        about(mood.nausea.value >= kTuning.sickness.sick.value ? ThoughtKind::VerySick : ThoughtKind::Sick, mood.nausea.value >= kTuning.needs.want.value);
                        about(ThoughtKind::Broke, r.get<Wallet>(g).cash.value < kTuning.facilities.low_cash.value);
                        about(ThoughtKind::Raining, weather.rain && !r.all_of<Umbrella>(g));
                        about(ThoughtKind::Soaked, mood.wet.value >= kTuning.needs.want.value);
                        // Burning in the sun, they say they need some shade: the fifth of the six ways to say it being hot.
                        // shortcut: picks that text by its place in the English texts; upgrade if a language orders them otherwise.
                        const bool burning = weather.sunny && mood.sunburn.value >= kTuning.needs.want.value;
                        about(ThoughtKind::Hot, weather.temperature.value >= kTuning.weather.hot.value || mood.heat.value >= kTuning.needs.want.value || burning);
                        if (auto* said = r.try_get<Thoughts>(g); burning && said != nullptr && !said->recent.empty() && said->recent.front().kind == ThoughtKind::Hot && said->recent.front().time.value == now)
                            said->recent.front().variant = 4;
                        about(ThoughtKind::Thunder, weather.storm);
                        about(ThoughtKind::GoHome, going_home(&r, g));
                        about(ThoughtKind::Cold, weather.temperature.value < kTuning.weather.cold.value);
                        const bool swim = needs.swim.value >= kTuning.needs.want.value;
                        about(ThoughtKind::NoPools, swim && !pool_open);
                        about(ThoughtKind::TooColdForPools, swim && pool_open && needs.swim.value < swim_wish_needed(weather.temperature.value));
                        about(ThoughtKind::Vandalism, std::ranges::any_of(items(stride.from), [&](entt::entity i) { return r.get<PathItem>(i).broken; }));
                        // Within earshot of a loudspeaker a guest may like its music, once in a while whichever it is.
                        // shortcut: a speaker switched on pleases whatever it plays, even no tune; upgrade when guests
                        // have a taste in music.
                        const PathTileSpot& tile = paths.nodes()[stride.from.value].tile;
                        const auto heard = std::ranges::find_if(speakers, [&](entt::entity s) {
                            const PathTileSpot& at = paths.nodes()[r.get<PathItem>(s).node.value].tile;
                            return std::abs(at.col - tile.col) <= kTuning.surroundings.earshot && std::abs(at.row - tile.row) <= kTuning.surroundings.earshot;
                        });
                        const auto* thoughts = r.try_get<Thoughts>(g);
                        const bool lately = thoughts != nullptr && std::ranges::any_of(thoughts->recent, [&](const Thought& t) { return t.kind == ThoughtKind::NiceMusic && now - t.time.value < kTuning.thoughts.rethink.value; });
                        if (heard != speakers.end() && !lately && random::chance(&dice.state, kTuning.surroundings.music_thought.value))
                            think(&r, g, ThoughtKind::NiceMusic, *heard, now);
                    }
                    // 5. Every guest walking by a passport post they have no stamp from stops at it to have their passport
                    // stamped, their party waiting, but VIPs and those already given the park's gift. With enough stamps
                    // the park gives them its gift, if it can pay for it.
                    const bool on_foot = errand.kind == ErrandKind::Wandering || errand.kind == ErrandKind::Heading || errand.kind == ErrandKind::Following;
                    const std::span<const entt::entity> passed = stride.fresh && on_foot && !r.all_of<Vip>(g) ? items(stride.from) : std::span<const entt::entity> { };
                    if (const auto post = std::ranges::find_if(passed, [&](entt::entity i) { return r.get<PathItem>(i).kind == PathItemKind::PassportPost && !r.get<PathItem>(i).broken; }); post != passed.end())
                    {
                        Passport& passport = r.get_or_emplace<Passport>(g);
                        if (!passport.gift && std::ranges::none_of(passport.stamps, [&](const Passport::Stamp& s) { return s.post == r.get<PathItem>(*post).object; }))
                        {
                            const auto* colour = r.try_get<StampColour>(*post);
                            const auto& ink = kTuning.surroundings.stamp_inks[r.get<PathItem>(*post).object % kTuning.surroundings.stamp_inks.size()];
                            const auto inked = static_cast<i32>(0xFFU << 24U | u32 { ink[0] } << 16U | u32 { ink[1] } << 8U | ink[2]);
                            passport.stamps.push_back({ .post = r.get<PathItem>(*post).object, .colour = colour != nullptr ? colour->value : inked, .at = { static_cast<f32>(random::unit(&dice.state)), static_cast<f32>(random::unit(&dice.state)) } });
                            r.emplace_or_replace<Gesture>(g, Gesture { .kind = GestureKind::HandOver, .left = kTuning.gestures.shown, .at = *post });
                            r.emplace_or_replace<Linger>(g, Linger { .at = PathItemKind::PassportPost, .left = kTuning.surroundings.stamping, .bench = *post });
                            mood.happiness.value = clamp01(mood.happiness.value + kTuning.surroundings.stamp_cheer.value);
                            if (auto* rules = r.ctx().find<PassportRules>(); rules != nullptr && rules->stamps_for_gift > 0 && passport.stamps.size() >= rules->stamps_for_gift)
                            {
                                if (rules->park_cash && rules->park_cash->value < rules->gift_cost.value)
                                    mood.happiness.value = clamp01(mood.happiness.value - kTuning.surroundings.no_gift_gloom.value);
                                else
                                {
                                    passport.gift = true;
                                    r.ctx().emplace<Supplies>().paid[std::to_underlying(park::LedgerLine::ShopStock)].value += rules->gift_cost.value;
                                    if (rules->park_cash)
                                        rules->park_cash->value -= rules->gift_cost.value;
                                    mood.happiness.value = clamp01(mood.happiness.value + kTuning.surroundings.gift_cheer.value);
                                }
                            }
                        }
                    }
                    // 6. A wandering guest just come to a tile may sit on a bench there when tired or eating, or stop at a
                    // sight; one following their party may sit too, the others waiting for them (simulation/parties.cpp, 5.),
                    // but not on the way home. Not one just stopped at a passport post (5.).
                    if ((errand.kind == ErrandKind::Wandering || errand.kind == ErrandKind::Following) && stride.fresh && !r.all_of<Linger>(g))
                    {
                        const NodeId here = stride.from;
                        const auto sight = std::ranges::find_if(items(here), [&](entt::entity i) { return r.get<PathItem>(i).kind == PathItemKind::Sight || r.get<PathItem>(i).kind == PathItemKind::PhotoSpot; });
                        // Jumping fountains catch a passer's eye for a moment, and often please them.
                        const bool following = errand.kind == ErrandKind::Following;
                        if (const auto fountain = std::ranges::find_if(items(here), [&](entt::entity i) { return r.get<PathItem>(i).kind == PathItemKind::Fountain; }); !following && fountain != items(here).end() && random::chance(&dice.state, kTuning.surroundings.glance.value))
                        {
                            r.emplace_or_replace<Glance>(g, Glance { .at = *fountain, .left = kTuning.surroundings.glancing });
                            if (random::chance(&dice.state, kTuning.surroundings.fountain_thought.value))
                            {
                                think(&r, g, ThoughtKind::JumpingFountainsGood, entt::null, now);
                                mood.happiness.value = clamp01(mood.happiness.value + kTuning.surroundings.fountain_cheer.value);
                            }
                            continue;
                        }
                        // A free water cannon tempts some passers to fire it a while, one at a time.
                        const auto cannon = std::ranges::find_if(items(here), [&](entt::entity i) { return r.get<PathItem>(i).kind == PathItemKind::WaterCannon && !r.get<PathItem>(i).broken; });
                        if (!following && cannon != items(here).end() && std::ranges::none_of(r.view<const Linger>().each(), [&](const auto& other) { return std::get<1>(other).bench == *cannon; }) && random::chance(&dice.state, kTuning.surroundings.fire_cannon.value))
                        {
                            r.emplace<Linger>(g, Linger { .at = PathItemKind::WaterCannon, .left = kTuning.surroundings.firing, .bench = *cannon });
                            continue;
                        }
                        // The first free seat of a whole bench on their tile.
                        struct Seat
                        {
                            entt::entity bench { entt::null };
                            u8 place = 0;
                        };
                        const auto seat = [&]() -> std::optional<Seat> {
                            for (const entt::entity i : items(here))
                                if (const auto& item = r.get<PathItem>(i); item.kind == PathItemKind::Bench && !item.broken)
                                    for (u8 s = 0; s < item.seats; ++s)
                                        if (!sitter(i, s))
                                            return Seat { .bench = i, .place = s };
                            return std::nullopt;
                        };
                        // Worn out, sick, or with something to eat or drink in hand.
                        const bool worn_out = mood.energy.value < world->moods.tired.value;
                        if ((worn_out || mood.nausea.value >= kTuning.needs.want.value || munching(&r, g)) && !going_home(&r, g))
                            if (const auto free = seat(); free && (worn_out || random::chance(&dice.state, world->moods.sit_chance.value)))
                            {
                                r.emplace<Linger>(g, Linger { .at = PathItemKind::Bench, .left = world->moods.sit, .bench = free->bench, .seat = free->place });
                                continue;
                            }
                        // Most walk past an effect or animatronic, taking it in as scenery; a view is worth a stop.
                        if (!following && sight != items(here).end() && random::chance(&dice.state, r.get<PathItem>(*sight).kind == PathItemKind::Sight ? kTuning.surroundings.stop.value : kTuning.facilities.watch_chance.value))
                        {
                            const PathItemKind kind = r.get<PathItem>(*sight).kind;
                            r.emplace<Linger>(g, Linger { .at = kind, .left = kTuning.facilities.watch, .bench = *sight });
                            // At a view the whole party stops to take it in, in a row along it, and judges it by the scenery
                            // round it: a fine one pleases them, a bare one gets folded arms. The player keeps a photo of each
                            // stop their own guest's party makes, one of the others taking it.
                            if (kind == PathItemKind::PhotoSpot)
                            {
                                const auto* member = r.try_get<Member>(g);
                                const std::vector<entt::entity> party = member != nullptr ? r.get<Party>(member->party).members : std::vector { g };
                                const auto* near = r.ctx().find<SceneryNear>();
                                const bool fine = near != nullptr && here.value < near->by_node.size() && near->by_node[here.value] >= kTuning.surroundings.great;
                                entt::entity avatar = entt::null;
                                for (const entt::entity m : party)
                                {
                                    if (avatar == entt::null && r.get<Visitor>(m).avatar)
                                        avatar = m;
                                    if (!r.all_of<Mood, Stride>(m))
                                        continue;
                                    if (m != g && !r.all_of<Linger>(m))
                                        r.emplace<Linger>(m, Linger { .at = kind, .left = kTuning.facilities.watch, .bench = *sight });
                                    if (!fine)
                                    {
                                        r.emplace_or_replace<Gesture>(m, GestureKind::Disapproval, kTuning.gestures.shown.value);
                                        continue;
                                    }
                                    think(&r, m, ThoughtKind::PhotoSpotGood, entt::null, now);
                                    auto& happiness = r.get<Mood>(m).happiness.value;
                                    happiness = clamp01(happiness + kTuning.surroundings.view_cheer.value);
                                }
                                if (avatar != entt::null)
                                {
                                    r.ctx().emplace<Photos>().taken.push_back({ avatar, here });
                                    think(&r, avatar, ThoughtKind::Photographee, entt::null, now);
                                }
                                // One of a party films the rest: the player's guest's party has their photo taken.
                                const entt::entity posing = avatar != entt::null ? avatar : g;
                                if (const auto other = std::ranges::find_if(party, [&](entt::entity m) { return m != posing; }); other != party.end())
                                {
                                    if (avatar != entt::null)
                                        think(&r, *other, ThoughtKind::Photographer, entt::null, now);
                                    if (auto* taking = r.try_get<Linger>(*other); taking != nullptr && taking->bench == *sight)
                                        taking->camera = true;
                                }
                            }
                            continue;
                        }
                    }

                    // 7. The path under them: sick makes them queasy, broken things gloom them, and a sick one may be sick
                    // there. Dirt and sick take their happiness only as they look round (1.).
                    const NodeId at = stride.progress.value < 0.5f ? stride.from : stride.to;
                    if (const auto here = litter_at.find(at); here != litter_at.end() && std::ranges::any_of(here->second, [&](entt::entity l) { return r.get<Litter>(l).vomit; }))
                        mood.nausea.value = clamp01(mood.nausea.value + kTuning.sickness.queasy.value * dt);
                    if (mood.nausea.value >= kTuning.sickness.sick.value && random::chance(&dice.state, kTuning.sickness.sick_walking.value * dt))
                    {
                        litter_at[at].push_back(be_sick(&r, g, at));
                    }
                    if (std::ranges::any_of(items(at), [&](entt::entity i) { return r.get<PathItem>(i).broken; }))
                        mood.happiness.value = clamp01(mood.happiness.value - kTuning.vandals.gloom.value * dt);
                    // 8. Empties go in a bin with room on their tile, all they have, as many as fit; one held a while goes
                    // in a pocket if one is free. Now and then one is dropped on the path instead, less often the more
                    // guards the park has.
                    if (auto* rubbish = r.try_get<Carried>(g); rubbish != nullptr && (rubbish->bites == 0 || !rubbish->held))
                    {
                        const bool in_hand = rubbish->held && rubbish->bites == 0;
                        if (in_hand)
                            rubbish->since.value += dt;
                        const auto bin = std::ranges::find_if(items(at), [&](entt::entity i) { return r.all_of<Bin>(i) && !r.get<PathItem>(i).broken && r.get<Bin>(i).contents + 1 <= r.get<Bin>(i).capacity; });
                        if (bin != items(at).end())
                            bin_empties(&r, g, rubbish, *bin);
                        else if (in_hand && rubbish->since.value >= world->moods.carry.value && rubbish->pocketed < Carried::kPockets)
                            free_hand(&r, g, rubbish, at);
                        else if (random::chance(&dice.state, littering * dt))
                        {
                            r.emplace<Litter>(r.create(), Litter { at, rubbish->kind, 0 });
                            if (in_hand)
                                rubbish->held = false;
                            else
                                --rubbish->pocketed;
                            if (!rubbish->held && rubbish->pocketed == 0)
                                r.remove<Carried>(g);
                        }
                    }
                    // 9. The angriest break something on a tile no guard keeps; the player is warned when it happens
                    // often.
                    if (mood.happiness.value < kTuning.vandals.mood.value && !guarded[at.value] && random::chance(&dice.state, kTuning.vandals.breaking.value * dt))
                    {
                        const auto whole = std::ranges::find_if(items(at), [&](entt::entity i) { return !r.get<PathItem>(i).broken && breakable(r.get<PathItem>(i).kind); });
                        if (whole != items(at).end())
                        {
                            r.get<PathItem>(*whole).broken = true;
                            ++vandalism.broken;
                            vandalism.recent += 1;
                            if (vandalism.recent >= kTuning.vandals.bad && (!vandalism.since_warning || vandalism.since_warning->value >= kTuning.vandals.warning_every.value))
                            {
                                ++vandalism.warnings;
                                vandalism.since_warning = units::Seconds { };
                            }
                        }
                    }
                }
            }

            // 5. Staff: paid, at their posts and walking the paths at their jobs (simulation/staff/work.cpp).
            staff::step_work(world);

            // 6. Loan interest and rides' running costs (simulation/park/finance.cpp).
            park::step_charges(world);

            // 7. Crowds round entertainers and VIPs (simulation/crowds.cpp).
            step_crowds(world);
        }
    } // namespace

    Replacement replacement(const SimWorld* world, const std::function<units::Money(u64 object)>& price)
    {
        Replacement out;
        for (const auto [e, item] : world->registry.view<const PathItem>().each())
            if (item.broken)
            {
                ++out.items;
                out.cost += price(item.object);
            }
        return out;
    }

    void replace_broken(SimWorld* world)
    {
        for (const auto [e, item] : world->registry.view<PathItem>().each())
            item.broken = false;
    }

    void pull_down(SimWorld* world, entt::entity attraction)
    {
        entt::registry& r = world->registry;
        if (!r.valid(attraction) || !r.all_of<Attraction>(attraction))
            return;
        const bool ride = r.all_of<CycleRide>(attraction);
        for (const auto [guest, errand, stride, pose] : r.view<Errand, Stride, Pose>().each())
        {
            if (errand.target != attraction)
                continue;
            const ErrandKind was = errand.kind;
            const std::optional<NodeId> entrance = ride ? entrance_of(&r, attraction, errand.station) : r.get<Attraction>(attraction).entrance;
            const std::optional<NodeId> exit = ride ? exit_of(&r, attraction, errand.off) : entrance;
            // A party goes on together behind its leader, who picks somewhere else to go.
            const auto* member = r.try_get<Member>(guest);
            const bool follows = member != nullptr && r.valid(member->party) && r.get<Party>(member->party).leader != guest;
            errand = follows ? Errand { ErrandKind::Following, entt::null, 0 } : Errand { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
            r.remove<RideWalk, Swimmer, PoolRoute>(guest);
            // Out of the queue at its entrance, riders off at its exit, swimmers out at the door; those on their
            // way walk on from where they are.
            if ((was == ErrandKind::Queueing || was == ErrandKind::Swimming) && entrance)
                stop_at(&world->paths, *entrance, &stride, &pose);
            else if (was == ErrandKind::Riding && exit)
                stop_at(&world->paths, *exit, &stride, &pose);
            else
                stride.route.clear();
        }
        r.destroy(attraction);
    }

    i32 old_litter(const SimWorld* world)
    {
        const auto view = world->registry.view<const Litter>();
        return static_cast<i32>(std::ranges::count_if(view, [&](entt::entity e) { return view.get<const Litter>(e).age.value >= kTuning.litter.old.value; }));
    }

    void step(SimWorld* world, std::optional<Workers&> workers)
    {
        entt::registry& r = world->registry;

        std::optional<profiling::Scope> phase; // Each phase timed in turn, for the profiler's table
        const Weather weather = weather_in(&r);
        const bool night = is_night(time_of_day(&r));

        // Guests: their needs, walking, following, spacing out and arriving (simulation/guests.cpp).
        step_guests(world, workers, weather, night, &phase);

        // Stalls and cash machines wear and break down (simulation/stalls.cpp).
        step_stalls(world, &phase);

        // Pools, swimmers, lazy rivers and slides climbed on foot (simulation/swimming.cpp).
        step_pools(world, &phase);

        // Riders on their feet walk to their seats or off to the paths (simulation/ride_walks.cpp).
        step_ride_walks(world, &phase);

        // Crazy golf players go round the holes (simulation/golf.cpp).
        step_golf(world, &phase);

        // Those the player let go of, or a crash threw, fall and walk back to the paths (simulation/holding.cpp).
        step_let_go(world, &phase);

        // Guests let their balloons go, and loose ones float off (simulation/balloons.cpp).
        step_balloons(world, &phase);

        // Queues, riders and trains of the rides (simulation/rides.cpp).
        step_rides(world, weather, night, &phase);

        // Scenery the trains set off, and what their riders say of it (simulation/ride_events.cpp).
        step_ride_events(world, &phase);

        // Parties wait for and gather their members (simulation/parties.cpp).
        step_parties(world, &phase);

        // Guests near a firework display stop to watch it (simulation/fireworks.cpp).
        watch_fireworks(world);

        phase.emplace("Tidy");
        tidy(world);
        // Guests gone home a while are let go of for good; a VIP once their visit is judged (vip.hpp).
        std::vector<entt::entity> forgotten;
        for (auto [e, left] : r.view<Left>(entt::exclude<Vip>).each())
            if ((left.since.value += kTickSeconds) >= kTuning.leaving.forgotten.value)
                forgotten.push_back(e);
        r.destroy(forgotten.begin(), forgotten.end());
        phase.reset();
        // Levels held by hand from the developer windows (simulation/guest_edits.hpp).
        keep_held_levels(&r);
        ++world->tick;
    }

} // namespace rct3::simulation
