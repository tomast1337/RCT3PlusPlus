// SPDX-License-Identifier: GPL-3.0-or-later
//
// Steps 6 and 7 of a tick of the guests: rides that take them across the park, and walking the paths and
// choosing where to go next.
#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/components.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/guests.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/souvenirs.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

namespace rct3::simulation::guests
{
    namespace
    {
        struct Offer
        {
            entt::entity entity { entt::null };
            AttractionKind kind { };
            Product product { };
            NodeId entrance { };
            units::Money price { };
            f32 intensity = 0;
            f32 cover = 0;
            Serve serve { };
            bool splash = false;
            f32 excitement = 0;
            f32 nausea = 0;
            units::Money worth { };
            bool untested = false;
            usize queued = 0;     ///< Guests in the queue at this entrance
            bool tracked = false; ///< A ride whose cars run on track
            bool no_children = false;
            bool chairlift = false;
        };

        /// Fills `offered` with what is on offer.
        void offers(const entt::registry* r, std::vector<Offer>* offered)
        {
            // Kept on the thread, like the offers themselves.
            thread_local std::vector<entt::entity> attractions;
            sorted(r->view<const Attraction>(), &attractions);
            std::vector<Offer>& out = *offered;
            out.clear();
            for (const entt::entity e : attractions)
            {
                const Attraction& a = r->get<Attraction>(e);
                if (!a.open || !a.entrance)
                    continue;
                if (const auto* shop = r->try_get<Shop>(e))
                {
                    out.push_back({ .entity = e, .kind = AttractionKind::Shop, .product = shop->product, .entrance = *a.entrance, .price = a.price, .intensity = 0, .cover = 1, .serve = shop->serve, .splash = false });
                    if (const auto map = std::ranges::find(shop->menu, Product::Map, &Ware::product); map != shop->menu.end() && shop->product != Product::Map)
                        out.push_back({ .entity = e, .kind = AttractionKind::Shop, .product = Product::Map, .entrance = *a.entrance, .price = map->price, .intensity = 0, .cover = 1, .serve = Serve::Any, .splash = false });
                }
                else if (const auto* ride = r->try_get<CycleRide>(e))
                {
                    // A ride with more than one station is on offer at each, guests going to the nearest.
                    out.push_back(
                        { .entity = e, .kind = AttractionKind::Ride, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, &a), .intensity = ride->intensity.value, .cover = ride->cover.value, .serve = Serve::Any, .splash = ride->splash, .excitement = ride->excitement.value, .nausea = ride->nausea.value, .worth = ride_worth(&*ride), .untested = ride->untested, .queued = ride->queue.size(), .tracked = r->all_of<Trains>(e), .no_children = ride->no_children, .chairlift = ride->chairlift });
                    for (const Stop& stop : ride->stops)
                        if (stop.entrance)
                            out.push_back(
                                { .entity = e,
                                  .kind = AttractionKind::Ride,
                                  .product = Product::Drink,
                                  .entrance = *stop.entrance,
                                  .price = ride_price(r, &a),
                                  .intensity = ride->intensity.value,
                                  .cover = ride->cover.value,
                                  .serve = Serve::Any,
                                  .splash = ride->splash,
                                  .excitement = ride->excitement.value,
                                  .nausea = ride->nausea.value,
                                  .worth = ride_worth(&*ride),
                                  .untested = ride->untested,
                                  .queued = stop.queue.size(),
                                  .tracked = r->all_of<Trains>(e),
                                  .no_children = ride->no_children,
                                  .chairlift = ride->chairlift });
                }
                else if (const auto* door = r->try_get<PoolDoor>(e))
                {
                    // A full pool is not on offer till some leave.
                    if (pool_full(r, door->pool, Counting::AndOnTheWay))
                        continue;
                    out.push_back({ .entity = e, .kind = AttractionKind::Pool, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, &a), .intensity = 0, .cover = 0, .serve = Serve::Any, .splash = false });
                }
                else if (const auto* gallery = r->try_get<Gallery>(e))
                {
                    // Nor a gallery with every window taken; those in it are its queue.
                    const usize in = watching(&*r, e);
                    if (in >= gallery->windows)
                        continue;
                    out.push_back({ .entity = e, .kind = AttractionKind::Gallery, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, &a), .intensity = 0, .cover = 1, .serve = Serve::Any, .splash = false, .excitement = gallery->excitement.value, .nausea = 0, .worth = gallery_worth(&*gallery), .untested = false, .queued = in });
                }
            }
        }

        /// The nearest offer the guest can pay for that `wanted` picks, with the walk there.
        template<typename Pick> std::optional<Destination> nearest_offer(const PathNetwork* paths, NodeId at, const std::vector<Offer>* offers, const Wallet* wallet, const Pick& pick)
        {
            // Per thread: the step's workers choose at once. Kept, so a guest choosing allocates nothing.
            thread_local std::vector<entt::entity> wanted;
            thread_local std::vector<NodeId> entrances;
            wanted.clear();
            entrances.clear();
            units::Money dearest { };
            for (const Offer& o : *offers)
            {
                if (o.price > wallet->cash || !pick(o))
                    continue;
                wanted.push_back(o.entity);
                entrances.push_back(o.entrance);
                dearest = std::max(dearest, o.price);
            }
            if (wanted.empty())
                return std::nullopt;
            // A ride there on the way only with what they would still have left for it.
            auto found = paths->route_nearest(at, entrances, Walker::Guest, (wallet->cash - dearest).value);
            if (!found)
                return std::nullopt;
            return Destination { .target = wanted[found->target], .walk = std::move(found->walk) };
        }

        /// How far off an offer is, in tiles, as the crow flies.
        f32 tiles_off(const PathNetwork* paths, NodeId at, const Offer* offer)
        {
            return glm::distance(paths->centre(at), paths->centre(offer->entrance)) / paths->tile_size;
        }

        /// Any offer within reach (Needs::reach) that the guest can pay for, has a way to, and `pick` picks, the likelier
        /// the nearer it is (chosen by eye: the odds fall off in a straight line to the edge of reach), with the walk there.
        /// Where there is none, those with a map go to any past it.
        template<typename Pick> std::optional<Destination> offer_in_reach(const PathNetwork* paths, NodeId at, const std::vector<Offer>* offers, const Wallet* wallet, Dice* dice, bool with_map, const Pick& pick)
        {
            using Weighed = std::vector<std::pair<const Offer*, f32>>;
            // Per thread and kept, like nearest_offer's lists.
            thread_local Weighed in_reach;
            thread_local Weighed farther;
            in_reach.clear();
            farther.clear();
            for (const Offer& o : *offers)
            {
                if (o.price > wallet->cash || !pick(o))
                    continue;
                const f32 tiles = tiles_off(paths, at, &o);
                if (tiles <= kTuning.needs.reach.value)
                    in_reach.emplace_back(&o, kTuning.needs.reach.value + 1 - tiles);
                else if (with_map)
                    farther.emplace_back(&o, 1.0f); // shortcut: all as likely; weigh them by distance once saves show how it counts out there.
            }
            // One with no way there (over water, on paths not joined to theirs) is dropped and another picked.
            const auto draw = [&](Weighed* weighed) -> std::optional<Destination> {
                f32 total = 0;
                for (const auto& [offer, weight] : *weighed)
                    total += weight;
                while (!weighed->empty())
                {
                    f32 roll = static_cast<f32>(random::unit(&dice->state)) * total;
                    auto chosen = weighed->end() - 1;
                    for (auto it = weighed->begin(); it != weighed->end(); ++it)
                    {
                        if ((roll -= it->second) <= 0)
                        {
                            chosen = it;
                            break;
                        }
                    }
                    const Offer* offer = chosen->first;
                    // On the way only with what they would still have left for it.
                    if (auto found = paths->route_nearest(at, std::span(&offer->entrance, 1), Walker::Guest, (wallet->cash - offer->price).value))
                        return Destination { .target = offer->entity, .walk = std::move(found->walk) };
                    total -= chosen->second;
                    weighed->erase(chosen);
                }
                return std::nullopt;
            };
            if (auto found = draw(&in_reach))
                return found;
            return draw(&farther);
        }

        /// Where the guest goes next: a shop or facility for the most pressing need there is one for, else now
        /// and then a ride. Food, drink and toilets only within reach unless they have a map, any there but the last place they were at. In the rain with no umbrella, a guest getting wet wants one first, and rides only
        /// under cover. On a hot day food and drink is best cold, on a cold day hot; a guest burning in the sun with no sun cream on wants some; a guest too hot wants
        /// something cold to eat or drink, or a ride that splashes them. A party with a map goes for rides more
        /// often; one without now and then goes to buy one, and one with cash to spare a souvenir (souvenirs.hpp). A child never picks a ride not for children, and a party
        /// with `children` among them seldom does.
        /// What else about a guest (or their party) sways where they go next.
        struct Chooser
        {
            bool rained_on = false; ///< Getting wet, with no umbrella
            bool sunlit = false;    ///< Out in the sun, with no sun cream on
            f32 daring = 0;         ///< Added to the wildest ride they would go on
            units::Degrees temperature { };
            bool with_map = false; ///< They or their party carry a park map
            entt::entity last_ridden { entt::null };
            entt::entity favourite { entt::null };
            bool child = false;
            bool children = false; ///< A child among their party
            f32 souvenir_keen = 0;
            std::span<const entt::entity> just_been { }; ///< Where each of their party was last
        };

        std::optional<Destination> choose(const PathNetwork* paths, NodeId at, const std::vector<Offer>* offers, Needs needs, const Mood* mood, const Wallet* wallet, Dice* dice, Taste taste, NameCheats cheats, const Chooser* guest)
        {
            struct Want
            {
                f32 need;
                Product product;
                bool cold = false; ///< Only something cold will do
            };
            const f32 hot = mood->heat.value;
            std::array<Want, 9> wants { {
                { guest->rained_on && mood->wet.value > 0 ? 1.0f : 0.0f, Product::Umbrella },
                { guest->sunlit ? mood->sunburn.value : 0.0f, Product::SunCream },
                { needs.thirst.value, Product::Drink },
                { needs.hunger.value, Product::Food },
                { hot, Product::Drink, true },
                { hot, Product::Food, true },
                { needs.bladder.value, Product::Toilet },
                { mood->nausea.value, Product::FirstAid },
                { (wallet->cash.value < kTuning.facilities.low_cash.value || wallet->needs_cash) && wallet->bank.value > 0 ? 1.0f : 0.0f, Product::CashMachine },
            } };
            // Most pressing first, ties kept in order: an insertion sort, as stable as std::stable_sort without
            // the scratch list it allocates.
            for (usize i = 1; i < wants.size(); ++i)
                for (usize j = i; j > 0 && wants[j - 1].need < wants[j].need; --j)
                    std::swap(wants[j - 1], wants[j]);
            const Serve suits = hot >= kTuning.needs.want.value || guest->temperature.value >= kTuning.weather.hot.value ? Serve::Cold : guest->temperature.value < kTuning.weather.cold.value ? Serve::Hot : Serve::Any;
            const Serve wrong = suits == Serve::Cold ? Serve::Hot : suits == Serve::Hot ? Serve::Cold : Serve::Any;
            // What suits the weather, else anything but what does not.
            enum class Fit : u8
            {
                Suits,
                NotWrong,
            };
            const auto shop = [&](Product product, Fit fit) {
                const auto fits = [&](const Offer& o) {
                    if (o.kind != AttractionKind::Shop || o.product != product)
                        return false;
                    if (fit == Fit::Suits)
                        return o.serve == suits;
                    return o.serve != wrong || wrong == Serve::Any;
                };
                if (product != Product::Food && product != Product::Drink && product != Product::Toilet)
                    return nearest_offer(paths, at, offers, wallet, fits);
                // shortcut: toilets skip the last one too, though saves cannot tell two toilets apart; measure it when they can.
                return offer_in_reach(paths, at, offers, wallet, dice, guest->with_map, [&](const Offer& o) { return fits(o) && !std::ranges::contains(guest->just_been, o.entity); });
            };
            for (const Want& want : wants)
            {
                if (want.need < kTuning.needs.want.value)
                    break;
                // Hungry, thirsty or in need of a toilet, they go only once it is worse; what comes after may still do.
                const bool eats = !want.cold && (want.product == Product::Food || want.product == Product::Drink);
                units::Share sets_out { };
                if (eats)
                    sets_out = kTuning.needs.seek;
                else if (want.product == Product::Toilet)
                    sets_out = kTuning.needs.seek_toilet;
                if (want.need < sets_out.value)
                    continue;
                if (want.cold)
                {
                    if (auto found = offer_in_reach(paths, at, offers, wallet, dice, guest->with_map, [&](const Offer& o) { return o.kind == AttractionKind::Shop && o.product == want.product && o.serve == Serve::Cold && !std::ranges::contains(guest->just_been, o.entity); }))
                        return found;
                    continue;
                }
                if (suits != Serve::Any)
                    if (auto found = shop(want.product, Fit::Suits))
                        return found;
                if (auto found = shop(want.product, Fit::NotWrong))
                    return found;
                // Only dearer ones than they can pay for: off for more cash first.
                const bool nearby = eats || want.product == Product::Toilet;
                if (wallet->bank.value > 0 && std::ranges::any_of(*offers, [&](const Offer& o) { return o.kind == AttractionKind::Shop && o.product == want.product && o.price > wallet->cash && (!nearby || tiles_off(paths, at, &o) <= kTuning.needs.reach.value); }))
                    if (auto found = shop(Product::CashMachine, Fit::NotWrong))
                        return found;
            }
            // A swim, when they wish for one enough for the weather.
            if (needs.swim.value >= swim_wish_needed(guest->temperature.value))
                if (auto found = nearest_offer(paths, at, offers, wallet, [](const Offer& o) { return o.kind == AttractionKind::Pool; }))
                    return found;
            const bool maps_sold = std::ranges::any_of(*offers, [](const Offer& o) { return o.product == Product::Map && o.kind == AttractionKind::Shop; });
            if (!guest->with_map && maps_sold && random::chance(&dice->state, kTuning.surroundings.map_wish.value))
                if (auto found = shop(Product::Map, Fit::NotWrong))
                    return found;
            const bool souvenirs_sold = std::ranges::any_of(*offers, [](const Offer& o) { return o.product == Product::Souvenir && o.kind == AttractionKind::Shop; });
            if (souvenirs_sold && wallet->cash.value >= kTuning.facilities.low_cash.value && random::chance(&dice->state, kSetOutForSouvenir.value * guest->souvenir_keen))
                if (auto found = shop(Product::Souvenir, Fit::NotWrong))
                    return found;
            const f64 ride_chance = std::min(1.0, kTuning.needs.ride_chance.value * (guest->with_map ? kTuning.surroundings.map_rides : 1));
            if (mood->nausea.value >= kTuning.needs.max_nausea.value || !random::chance(&dice->state, ride_chance))
                return std::nullopt;
            const f32 wildest = std::min(mood->tolerance.value + kTuning.sickness.wildest.value, taste.most.value) + guest->daring;
            const f32 least_cover = guest->rained_on ? kTuning.weather.covered.value : 0;
            const glm::vec3 here = paths->centre(at);
            const f32 reach = (guest->with_map ? kTuning.choosing.map_reach : kTuning.choosing.reach) * paths->tile_size;
            // Any ride in reach that suits them and that they want enough, the likelier the more they want it, the
            // nearer it is and the shorter its queue.
            enum class Rides : u8
            {
                Splashing,
                Any,
            };
            const auto ride = [&](Rides rides) -> std::optional<Destination> {
                // Per thread and kept, like nearest_offer's lists.
                thread_local std::vector<std::pair<const Offer*, f32>> weighed;
                weighed.clear();
                f32 total = 0;
                for (const Offer& o : *offers)
                {
                    // An untested ride's intensity is not known yet, so it puts no one off; nor does a ride a cheat has
                    // them try whatever it is like.
                    const bool tried = o.tracked ? cheats.ride_all_tracked : cheats.ride_all_flat;
                    // A gallery is taken as a ride of no intensity, that suits those wanting a calm one.
                    const bool gallery = o.kind == AttractionKind::Gallery;
                    if ((o.kind != AttractionKind::Ride && !gallery) || o.price > wallet->cash || (!o.untested && !tried && !gallery && (o.intensity > wildest || o.intensity < taste.least.value)) || (o.cover < least_cover && !tried) || (rides == Rides::Splashing && !o.splash))
                        continue;
                    if (o.no_children && (guest->child || (guest->children && !random::chance(&dice->state, kTuning.choosing.with_children.value))))
                        continue;
                    const RideInMind in_mind { .excitement = { o.excitement }, .intensity = { o.intensity }, .nausea = { o.nausea }, .price = o.price, .worth = o.worth, .favourite = o.entity == guest->favourite, .just_been = o.entity == guest->last_ridden, .untested = o.untested };
                    const f32 wants = tried ? std::max(ride_appeal(&in_mind, taste, &*mood), kTuning.choosing.bar) : ride_appeal(&in_mind, taste, &*mood);
                    const f32 near = 1 - glm::distance(here, paths->centre(o.entrance)) / reach;
                    if (wants < kTuning.choosing.bar || near <= 0)
                        continue;
                    weighed.emplace_back(&o, ride_pull(wants, near, o.queued));
                    total += weighed.back().second;
                }
                f32 roll = static_cast<f32>(random::unit(&dice->state)) * total;
                for (const auto& [o, weight] : weighed)
                {
                    roll -= weight;
                    if (roll > 0 && o != weighed.back().first)
                        continue;
                    // On the way only with what they would still have left for it.
                    auto found = paths->route_nearest(at, std::span(&o->entrance, 1), Walker::Guest, (wallet->cash - o->price).value);
                    if (!found)
                        return std::nullopt;
                    return Destination { .target = o->entity, .walk = std::move(found->walk) };
                }
                return std::nullopt;
            };
            if (hot >= kTuning.needs.want.value)
                if (auto found = ride(Rides::Splashing))
                    return found;
            return ride(Rides::Any);
        }

        /// The lane of the `place`th of `of` standing together in a ring on a tile, the ring turned by `turn`: the
        /// more of them, the wider the ring, so neighbours keep apart.
        glm::vec2 ring_lane(usize place, usize of, units::Radians turn = { })
        {
            const f32 n = static_cast<f32>(std::max<usize>(of, 1));
            const f32 radius = std::min(kTuning.walking.ring_radius.value + kTuning.walking.ring_widening.value * n, kLaneReach);
            const f32 angle = 2 * glm::pi<f32>() * static_cast<f32>(place) / n + turn.value;
            return radius * glm::vec2(math::sin(angle), math::cos(angle));
        }

        /// The guest's place among their party's members, and how many there are.
        struct PartyPlace
        {
            usize place = 0;
            usize of = 1;
        };
        PartyPlace place_in_party(const entt::registry* r, entt::entity guest)
        {
            const auto* member = r->try_get<Member>(guest);
            if (member == nullptr)
                return { };
            const auto& members = r->get<Party>(member->party).members;
            return { .place = static_cast<usize>(std::ranges::find(members, guest) - members.begin()), .of = members.size() };
        }

        /// A wandering guest (with their party, all walking with them) that may go home now: one done with
        /// the park. Where they go, and the way there: out of the gate and on to the nearest spawn point, or the
        /// gate itself when no spawn point can be reached from it. Each member fed up, worn out or broke may take the
        /// whole party home; a long stay counts once for the party. Neither the dark nor a storm sends anyone home,
        /// as measured from the original's saves (see #623 and #624). `cash_machine` is whether the park has one open.
        std::optional<Destination> going_home(const entt::registry* r, const PathNetwork* paths, const MoodTuning* k, entt::entity guest, NodeId at, Dice* dice, bool cash_machine, u64 tick)
        {
            // A guest of honour stays for their whole visit, then heads straight out.
            const auto* vip = r->try_get<Vip>(guest);
            if (vip != nullptr && !vip->leaving)
                return std::nullopt;
            // One who decided before the park was saved goes now, and their party with them.
            const auto* member = r->try_get<Member>(guest);
            const bool decided = member != nullptr ? std::ranges::any_of(r->get<Party>(member->party).members, [&](entt::entity m) { return r->get<Visitor>(m).leaving; }) : r->get<Visitor>(guest).leaving;
            const auto done = [&](entt::entity g) {
                f64 chance = 0;
                if (const auto* mood = r->try_get<Mood>(g))
                {
                    if (mood->happiness.value < k->fed_up.value)
                        chance += k->fed_up_leave.value;
                    if (mood->energy.value < k->worn_out.value)
                        chance += k->worn_out_leave.value;
                }
                if (const auto* wallet = r->try_get<Wallet>(g); wallet != nullptr && wallet->cash.value < kTuning.facilities.low_cash.value && (!cash_machine || wallet->bank.value <= 0))
                    chance += kTuning.leaving.broke.value;
                return chance;
            };
            f64 chance = 0;
            if (member != nullptr)
                for (const entt::entity m : r->get<Party>(member->party).members)
                    chance += done(m);
            else
                chance = done(guest);
            if (static_cast<f32>(static_cast<i64>(tick) - r->get<Visitor>(guest).arrived) * kTickSeconds >= k->stay_from.value)
                chance += k->stay.value;
            if (vip == nullptr && !decided && (chance == 0 || !random::chance(&dice->state, chance * kTuning.needs.idle.value)))
                return std::nullopt;
            if (member != nullptr && (!r->get<Party>(member->party).away.empty() || std::ranges::any_of(r->get<Party>(member->party).members, [&](entt::entity m) { return m != guest && r->get<Errand>(m).kind != ErrandKind::Following; })))
                return std::nullopt;
            for (const auto [gate, at_gate] : r->view<const ParkGate>().each())
                if (auto walk = paths->route(at, at_gate.node, Walker::Guest, r->get<Wallet>(guest).cash.value))
                {
                    if (auto off = way_off(r, paths, at_gate.node))
                    {
                        walk->append_range(off->walk);
                        return Destination { .target = off->target, .walk = std::move(*walk) };
                    }
                    return Destination { .target = gate, .walk = std::move(*walk) };
                }
            return std::nullopt;
        }
    } // namespace

    glm::vec2 party_slot(const entt::registry* r, entt::entity guest)
    {
        const auto [place, of] = place_in_party(r, guest);
        return of > 1 ? ring_lane(place, of) : glm::vec2 { 0.0f };
    }

    f32 souvenir_keenness_of(const entt::registry* r, entt::entity guest)
    {
        // shortcut: rides counted as the different ones a guest has been on, not every go; upgrade once guests
        // count each go.
        const auto* ridden = r->try_get<Ridden>(guest);
        const auto* held = r->try_get<Souvenirs>(guest);
        return souvenir_keenness(age_of(r, guest) == AgeGroup::Adult, r->get<Mood>(guest).happiness, ridden != nullptr ? ridden->rides.size() : 0, held != nullptr ? held->bought : u8 { 0 });
    }

    void link_stations(SimWorld* world)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        if (world->tick % ticks(kTuning.transport.refresh.value) == 0)
        {
            world->paths.clear_links();
            for (const auto [e, ride, attraction] : r.view<const CycleRide, const Attraction>().each())
            {
                const auto* fleet = r.try_get<Trains>(e);
                const auto* upkeep = r.try_get<Upkeep>(e);
                if (ride.stops.empty() || fleet == nullptr || fleet->trains.empty() || !attraction.open || attraction.testing || (upkeep != nullptr && upkeep->broken))
                    continue;
                const Coaster& track = fleet->trains.front();
                const f32 length = track.length();
                // Timed by its last lap, or by one driven now without stops when it has none.
                const f32 lap = ride.run.value > 0 ? ride.run.value : lap_seconds(track).value_or(0);
                if (length <= 0 || lap <= 0 || track.stops.size() != ride.stops.size())
                    continue;
                const f32 pace = kTuning.walking.speed[2].value / paths.tile_size;
                for (usize from = 0; from <= ride.stops.size(); ++from)
                {
                    const auto& queue = from == 0 ? ride.queue : ride.stops[from - 1].queue;
                    // The wait: the queue ahead at the rate the ride takes riders, or a load at a time by laps
                    // before it has a rate.
                    const f32 wait = ride.per_hour > 0 ? static_cast<f32>(queue.size()) * units::kHour.value / ride.per_hour : static_cast<f32>(queue.size() / std::max<u32>(ride.capacity, 1)) * lap;
                    // How far on round the track from this station each is.
                    const auto ahead = [&](usize k) { return std::fmod((k == 0 ? 0 : track.stops[k - 1]) - (from == 0 ? 0 : track.stops[from - 1]) + length, length); };
                    for (usize to = 0; to <= ride.stops.size(); ++to)
                    {
                        if (to == from || (to > 0 && !ride.stops[to - 1].exit))
                            continue;
                        const f32 along = ahead(to);
                        // Stations passed on the way, where the train stands too.
                        usize passed = 0;
                        for (usize k = 0; k <= ride.stops.size(); ++k)
                            passed += k != from && ahead(k) < along;
                        const f32 seconds = kTuning.transport.boarding.value + wait + lap * along / length + kTuning.transport.dwell.value * static_cast<f32>(passed);
                        // A station with no way in or out takes no one across.
                        const std::optional<NodeId> in = entrance_of(&r, e, from);
                        const std::optional<NodeId> out = exit_of(&r, e, to);
                        if (in && out)
                        {
                            const PathLink across { .from = *in, .to = *out, .length = seconds * pace, .toll = ride_price(&r, &attraction), .owner = entt::to_integral(e) };
                            world->paths.link(&across);
                        }
                    }
                }
            }
        }
    }

    Walked walk_paths(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool night, bool sun, f32 dt)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        const auto shops = r.view<const Shop>();
        const bool cash_machine = std::ranges::any_of(shops, [&](entt::entity e) { return shops.get<const Shop>(e).product == Product::CashMachine; });
        const auto movers_view = r.view<Errand, Stride, Pose, Dice, const Needs, const Mood, const Wallet>();
        std::vector<entt::entity>& movers = world->buffers.movers;
        sorted(movers_view, &movers);
        std::vector<entt::entity>& arrived = world->buffers.arrived;
        arrived.assign(movers.size(), entt::null);
        // Of those come to a station to ride on across the park: the rest of their way, from its exit.
        std::vector<std::vector<NodeId>>& crossing = world->buffers.crossing;
        crossing.resize(movers.size());
        for (std::vector<NodeId>& rest : crossing)
            rest.clear();
        // Kept on the step's thread, so its memory is reused from tick to tick; the workers reach it through the
        // reference, not their own thread's.
        thread_local std::vector<Offer> kept_offers;
        std::vector<Offer>& on_offer = kept_offers;
        offers(&r, &on_offer);
        // Footpath tiles under cover and in the shade, where guests go out of the rain or the sun.
        std::vector<NodeId>& covers = world->buffers.covers;
        std::vector<NodeId>& shades = world->buffers.shades;
        covers.clear();
        shades.clear();
        for (u32 k = 0; k < paths.nodes().size(); ++k)
        {
            const PathNode& node = paths.nodes()[k];
            if (node.queue || node.removed)
                continue;
            if (node.covered)
                covers.push_back(NodeId { k });
            if (node.shaded)
                shades.push_back(NodeId { k });
        }
        // Tiles with a whole bench that has a seat free, where worn-out guests go to sit.
        std::vector<NodeId>& free_benches = world->buffers.free_benches;
        std::vector<entt::entity>& sat_on = world->buffers.sat_on;
        free_benches.clear();
        sat_on.clear();
        for (const auto [g, linger] : r.view<const Linger>().each())
            if (linger.at == PathItemKind::Bench)
                sat_on.push_back(linger.bench);
        std::ranges::sort(sat_on);
        for (const auto [e, item] : r.view<const PathItem>().each())
            if (item.kind == PathItemKind::Bench && !item.broken && std::ranges::equal_range(sat_on, e).size() < item.seats)
                free_benches.push_back(item.node);
        // Of those off to a ride with a map: the guest, whose party's map holder then looks at it.
        std::vector<entt::entity>& map_readers = world->buffers.map_readers;
        map_readers.assign(movers.size(), entt::null);
        // Of those who walked on with no ride near they would take: the guest, whose party's members may wish for more.
        std::vector<entt::entity>& wishers = world->buffers.wishers;
        wishers.assign(movers.size(), entt::null);
        if (!paths.nodes().empty())
        {
            share(workers, movers.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    auto [errand, stride, pose, dice, needs, mood, wallet] = movers_view.get(movers[i]);
                    // 1. Those not walking this tick stop here: busy elsewhere, off the paths, sitting, watching, showing how
                    // they feel, among fans, or standing with their party.
                    stride.fresh = false;
                    // Served at a counter; a party member's turn there ends with the party (step_parties).
                    if (errand.kind == ErrandKind::Buying && !r.all_of<Member>(movers[i]) && (errand.rest == 0 || --errand.rest == 0))
                        errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    if (errand.kind != ErrandKind::Wandering && errand.kind != ErrandKind::Heading && errand.kind != ErrandKind::Waiting)
                        continue;
                    if (stride.from.value >= paths.nodes().size() || stride.to.value >= paths.nodes().size())
                        continue; // Off the paths; nothing to walk on
                    if (const auto* watching = r.try_get<Watching>(movers[i]); r.any_of<Linger, Gesture>(movers[i]) || (watching != nullptr && !watching->chasing))
                        continue; // Sitting, watching or showing how they feel
                    if (const auto* vip = r.try_get<Vip>(movers[i]); vip != nullptr && vip->fans > 0 && !vip->leaving)
                        continue; // A VIP stops for the fans round them
                    if (errand.rest > 0)
                        --errand.rest;
                    // A leader is the only one to write their party, so this is safe beside the other guests.
                    const auto* member = r.try_get<Member>(movers[i]);
                    Party* party = member != nullptr && r.get<Party>(member->party).leader == movers[i] ? &r.get<Party>(member->party) : nullptr;
                    if (party != nullptr && party->huddle > 0 && errand.kind == ErrandKind::Wandering)
                    {
                        --party->huddle;
                        continue; // Standing with the others
                    }

                    // 2. A tick's walk along their step; short of its end, that is all.
                    f32 left = 0;
                    if (stride.from != stride.to)
                    {
                        const f32 length = step_length(&paths, &stride);
                        stride.progress.value += length > 0 ? gait_pace(stride.speed, mood.energy, stride.gait).value * dt / length : 1;
                        left = (stride.progress.value - 1) * length;
                    }
                    if (stride.progress.value < 1)
                    {
                        place(&paths, &stride, &pose);
                        continue;
                    }

                    // 3. At the tile `to`: a new step starts there.
                    const NodeId came = stride.from;
                    const NodeId at = stride.to;
                    stride.from = at;
                    stride.progress.value = 0;
                    stride.fresh = true;
                    if (const auto* visitor = r.try_get<Visitor>(movers[i]))
                        stride.gait = pick_gait(visitor->age, &mood, needs, &dice.state);
                    stride.lane_from = stride.lane_to;
                    bool ringed = false;

                    // 4. Where next: across the park on a ride, on along their way, there, or wandering on (now and then
                    // choosing somewhere to go).
                    if (const auto link = stride.route.empty() ? std::nullopt : paths.link_between(at, stride.route.front()); link && r.valid(entt::entity { link->owner }) && r.all_of<CycleRide>(entt::entity { link->owner }))
                    {
                        arrived[i] = entt::entity { link->owner };
                        crossing[i] = std::move(stride.route);
                        stride.route.clear();
                        stride.to = at;
                        stride.progress.value = 1;
                    }
                    else if (!stride.route.empty())
                    {
                        stride.to = stride.route.front();
                        stride.route.erase(stride.route.begin());
                        // Waiting for the others: in a ring with them round the middle of the party's own tile.
                        if (stride.route.empty() && errand.kind == ErrandKind::Waiting)
                        {
                            const auto [place, of] = place_in_party(&r, movers[i]);
                            // Each party's ring turned its own way, so two parties a crowd leaves on one tile do
                            // not stand in each other's places. The golden angle keeps parties one after another
                            // far apart in turn.
                            constexpr units::Radians kGoldenAngle { 2.39996f };
                            const auto* waits_with = r.try_get<Member>(movers[i]);
                            const f32 turn = waits_with != nullptr ? std::fmod(static_cast<f32>(entt::to_entity(waits_with->party)) * kGoldenAngle.value, 2 * glm::pi<f32>()) : 0.0f;
                            stride.lane_to = ring_lane(place, of, { turn });
                            ringed = true;
                        }
                        // The last step to a stall: up to its counter; to a gallery: up to its window.
                        if (const auto* shop = stride.route.empty() && errand.kind == ErrandKind::Heading ? r.try_get<Shop>(errand.target) : nullptr)
                        {
                            stride.lane_to = counter_lane(shop->counter, movers[i]);
                            ringed = true;
                        }
                        else if (const auto* gallery = stride.route.empty() && errand.kind == ErrandKind::Heading ? r.try_get<Gallery>(errand.target) : nullptr)
                        {
                            stride.lane_to = counter_lane(gallery->window, movers[i]);
                            ringed = true;
                        }
                    }
                    else if (errand.kind != ErrandKind::Wandering)
                    {
                        if (errand.kind == ErrandKind::Heading)
                            arrived[i] = errand.target;
                        stride.to = at;
                        stride.progress.value = 1;
                        // Standing in the ring, facing its middle.
                        if (errand.kind == ErrandKind::Waiting && glm::length(stride.lane_from) > 0.01f)
                            pose.heading.value = math::atan2(-stride.lane_from.x, -stride.lane_from.y);
                    }
                    else
                    {
                        if (errand.rest == 0)
                        {
                            errand.rest = ticks(kTuning.needs.idle.value);
                            // A party goes where its neediest member needs to; whoever is sickest decides on rides.
                            Needs want = needs;
                            Mood feel = mood;
                            const bool child = age_of(&r, movers[i]) == AgeGroup::Child;
                            bool children = child;
                            // Per thread and kept, as a guest choosing allocates nothing.
                            thread_local std::vector<entt::entity> just_been;
                            just_been.clear();
                            const auto was_at = [&](entt::entity g) {
                                if (const auto* last = r.try_get<LastVisit>(g))
                                    just_been.push_back(last->at);
                            };
                            was_at(movers[i]);
                            if (const auto* member = r.try_get<Member>(movers[i]))
                            {
                                for (const entt::entity m : r.get<Party>(member->party).members)
                                {
                                    children = children || age_of(&r, m) == AgeGroup::Child;
                                    was_at(m);
                                    const Needs& n = r.get<Needs>(m);
                                    want = { std::max(want.hunger.value, n.hunger.value), std::max(want.thirst.value, n.thirst.value), std::max(want.bladder.value, n.bladder.value), std::max(want.swim.value, n.swim.value) };
                                    feel.nausea.value = std::max(feel.nausea.value, r.get<Mood>(m).nausea.value);
                                    feel.tolerance.value = std::min(feel.tolerance.value, r.get<Mood>(m).tolerance.value);
                                    feel.wet.value = std::max(feel.wet.value, r.get<Mood>(m).wet.value);
                                    feel.heat.value = std::max(feel.heat.value, r.get<Mood>(m).heat.value);
                                    feel.sunburn.value = std::max(feel.sunburn.value, r.get<Mood>(m).sunburn.value);
                                    feel.energy.value = std::min(feel.energy.value, r.get<Mood>(m).energy.value);
                                }
                            }
                            // Not more to eat or drink while still at what they have.
                            if (munching(&r, movers[i]))
                                want.hunger.value = want.thirst.value = 0;
                            auto goal = going_home(&r, &paths, &world->moods, movers[i], at, &dice, cash_machine, world->tick);
                            const bool with_map = party_map(&r, movers[i]);
                            if (!goal)
                            {
                                const Chooser chooser {
                                    .rained_on = weather.rain && !r.all_of<Umbrella>(movers[i]),
                                    .sunlit = weather.sunny && !r.all_of<SunCream>(movers[i]),
                                    .daring = night && age_of(&r, movers[i]) == AgeGroup::Teen ? kTuning.night.daring.value : 0,
                                    .temperature = weather.temperature,
                                    .with_map = with_map,
                                    .last_ridden = r.all_of<Ridden>(movers[i]) ? r.get<Ridden>(movers[i]).last : entt::null,
                                    .favourite = r.all_of<Favourite>(movers[i]) ? r.get<Favourite>(movers[i]).ride : entt::null,
                                    .child = child,
                                    .children = children,
                                    .souvenir_keen = souvenir_keenness_of(&r, movers[i]),
                                    .just_been = just_been,
                                };
                                const Taste taste = taste_of(&r, movers[i]);
                                goal = choose(&paths, at, &on_offer, want, &feel, &wallet, &dice, taste, world->cheats, &chooser);
                                // Walking on, they may wish for more rides, unless one they would take is near
                                // with a short enough line.
                                const f32 wildest = std::min(feel.tolerance.value + kTuning.sickness.wildest.value, taste.most.value) + chooser.daring;
                                const f32 wish_reach = world->moods.wish_reach.value * paths.tile_size;
                                const auto keeps_quiet = [&](const Offer& o) { return o.kind == AttractionKind::Ride && !o.chairlift && o.queued < world->moods.wish_queue && (o.untested || (o.intensity <= wildest && o.intensity >= taste.least.value)) && glm::distance(paths.centre(at), paths.centre(o.entrance)) <= wish_reach; };
                                if (!goal && !std::ranges::any_of(on_offer, keeps_quiet))
                                    wishers[i] = movers[i];
                            }
                            // Off to a ride: whoever holds the party's map looks at it, once every guest has
                            // stepped, as that may be another member.
                            if (goal && with_map && r.all_of<CycleRide>(goal->target))
                                map_readers[i] = movers[i];
                            // Nowhere to go: out of the rain under the nearest roof (in a storm even with an
                            // umbrella), or out of the sun into the nearest shade.
                            const bool rained_on = weather.rain && (!r.all_of<Umbrella>(movers[i]) || weather.storm);
                            const bool sweltering = sun && feel.heat.value >= kTuning.needs.want.value;
                            if (!goal && (rained_on ? !paths.nodes()[at.value].covered : sweltering && !paths.nodes()[at.value].shaded))
                                if (auto refuge = paths.route_nearest(at, rained_on ? covers : shades); refuge && !refuge->walk.empty())
                                    stride.route = std::move(refuge->walk);
                            // Nowhere to go and worn out: to a free bench not far off, to sit down on.
                            if (!goal && stride.route.empty() && !rained_on && !sweltering && !free_benches.empty() && feel.energy.value < kTuning.facilities.tired.value)
                                if (auto bench = paths.route_nearest(at, free_benches); bench && !bench->walk.empty() && static_cast<f32>(bench->walk.size()) <= kTuning.facilities.bench_reach.value)
                                    stride.route = std::move(bench->walk);
                            if (goal)
                            {
                                errand = { ErrandKind::Heading, goal->target, 0 };
                                stride.route = std::move(goal->walk);
                                if (stride.route.empty())
                                {
                                    arrived[i] = errand.target;
                                    stride.to = at;
                                    stride.progress.value = 1;
                                }
                                else
                                {
                                    stride.to = stride.route.front();
                                    stride.route.erase(stride.route.begin());
                                }
                            }
                        }
                        // Staying under cover while it rains, or in the shade until cooled.
                        const bool refuge = (weather.rain && (!r.all_of<Umbrella>(movers[i]) || weather.storm) && paths.nodes()[at.value].covered) || (sun && mood.heat.value >= kTuning.needs.want.value / 2 && paths.nodes()[at.value].shaded);
                        if (errand.kind == ErrandKind::Wandering && !stride.route.empty())
                        {
                            stride.to = stride.route.front();
                            stride.route.erase(stride.route.begin());
                        }
                        else if (errand.kind == ErrandKind::Wandering && refuge)
                        {
                            stride.to = at;
                            stride.progress.value = 1;
                        }
                        else if (errand.kind == ErrandKind::Wandering && party != nullptr && errand.rest == ticks(kTuning.needs.idle.value) && (world->parties_huddle_often || random::chance(&dice.state, kTuning.walking.huddle_chance.value)))
                        {
                            party->huddle = ticks(static_cast<f32>(random::between(&dice.state, f64 { kTuning.walking.shortest_huddle.value }, f64 { kTuning.walking.longest_huddle.value })));
                            stride.to = at;
                            stride.progress.value = 1;
                        }
                        else if (errand.kind == ErrandKind::Wandering)
                            stride.to = wander(&paths, at, came, &dice, Walker::Guest);
                    }

                    // 5. The lane for the next step, then the rest of the tick's walk along it.
                    if (stride.to == at)
                        stride.lane_to = stride.lane_from;
                    else if (!ringed)
                    {
                        stride.lane_to = new_lane(&dice, stride.lane_from, party_slot(&r, movers[i]));
                        // Turning on the next tile: across its inside corner, not out round its middle.
                        if (!stride.route.empty())
                        {
                            const glm::vec3 in = paths.centre(stride.to) - paths.centre(at);
                            const glm::vec3 out = paths.centre(stride.route.front()) - paths.centre(stride.to);
                            const glm::vec2 inside = glm::vec2(out.x, out.z) / std::max(glm::length(glm::vec2(out.x, out.z)), 0.001f) - glm::vec2(in.x, in.z) / std::max(glm::length(glm::vec2(in.x, in.z)), 0.001f);
                            if (glm::length(inside) > 0.5f)
                                stride.lane_to = glm::clamp(stride.lane_to + glm::normalize(inside) * kTuning.walking.corner_cut.value, -kLaneReach, kLaneReach);
                        }
                    }
                    walk_on(&paths, &stride, left);
                    place(&paths, &stride, &pose);
                }
            });
            // In entity order, on one thread: these change guests other than the one stepped.
            for (const entt::entity reader : map_readers)
            {
                if (reader == entt::null)
                    continue;
                const auto* member = r.try_get<Member>(reader);
                for (const entt::entity m : member != nullptr && r.valid(member->party) ? std::span<const entt::entity>(r.get<Party>(member->party).members) : std::span<const entt::entity>(&reader, 1))
                    if (r.all_of<ParkMap>(m))
                        r.emplace_or_replace<Gesture>(m, Gesture { .kind = GestureKind::LookMap, .left = kTuning.gestures.shown });
            }
            const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
            for (const entt::entity wisher : wishers)
            {
                if (wisher == entt::null)
                    continue;
                const auto* member = r.try_get<Member>(wisher);
                for (const entt::entity m : member != nullptr && r.valid(member->party) ? std::span<const entt::entity>(r.get<Party>(member->party).members) : std::span<const entt::entity>(&wisher, 1))
                {
                    // Not again while the wish is still among their thoughts.
                    const auto* thoughts = r.try_get<Thoughts>(m);
                    if (!r.all_of<Mood, Dice>(m) || (thoughts != nullptr && std::ranges::contains(thoughts->recent, ThoughtKind::MoreRides, &Thought::kind)) || !random::chance(&r.get<Dice>(m).state, world->moods.wish.value))
                        continue;
                    // Glum for it only when it is a new thought, not one they had a moment ago.
                    const u32 had = thoughts != nullptr ? thoughts->had : 0;
                    think(&r, m, ThoughtKind::MoreRides, entt::null, now);
                    if (r.get<Thoughts>(m).had == had)
                        continue;
                    auto& happiness = r.get<Mood>(m).happiness.value;
                    happiness = clamp01(happiness - kTuning.surroundings.wish_gloom.value);
                }
            }
        }
        return Walked { .movers = std::move(movers), .arrived = std::move(arrived), .crossing = std::move(crossing) };
    }

} // namespace rct3::simulation::guests
