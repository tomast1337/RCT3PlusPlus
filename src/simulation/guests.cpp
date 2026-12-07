// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/guests.hpp"

#include "core/types.hpp"
#include "math/portable.hpp"
#include "profiling/profiler.hpp"
#include "simulation/animals.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/galleries.hpp"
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
    namespace
    {
        /// Where a guest is off to, and the path nodes of the way there.
        struct Destination
        {
            entt::entity target { entt::null };
            std::vector<NodeId> walk { };
        };

        /// The nearest spawn point a guest on path node `from` can walk to, and the way there; none without one.
        std::optional<Destination> way_off(const entt::registry& r, const PathNetwork& paths, NodeId from)
        {
            std::vector<entt::entity> spawns;
            std::vector<NodeId> nodes;
            for (const auto [e, spawn] : r.view<const GuestSpawn>().each())
            {
                spawns.push_back(e);
                nodes.push_back(spawn.node);
            }
            auto found = nodes.empty() ? std::nullopt : paths.route_nearest(from, nodes);
            if (!found)
                return std::nullopt;
            return Destination { .target = spawns[found->target], .walk = std::move(found->walk) };
        }

        /// Each of `party` pays the entrance fee, the party making up what one is short of, but for those with a
        /// coupon for free entry, who give it up. False, with nothing paid, when together they cannot pay for all of
        /// them: they are turned away, and no longer counted in.
        bool pay_entry(entt::registry& r, std::span<const entt::entity> party)
        {
            const units::Money fee = r.ctx().contains<Draw>() ? r.ctx().get<Draw>().entrance_fee : units::Money { };
            if (fee.value <= 0)
                return true;
            const auto free = [&](entt::entity m) {
                const auto* coupon = r.try_get<Coupon>(m);
                return coupon != nullptr && !coupon->ride;
            };
            const auto paying = std::ranges::count_if(party, [&](entt::entity m) { return !free(m); });
            if (std::ranges::fold_left(party, i64 { 0 }, [&](i64 sum, entt::entity m) { return sum + r.get<Wallet>(m).cash.value; }) >= fee.value * static_cast<i64>(paying))
            {
                for (const entt::entity m : party)
                    if (free(m))
                    {
                        r.remove<Coupon>(m);
                        ++r.ctx().emplace<CouponsUsed>().entries;
                    }
                    else
                        pay(r, m, fee, &Wallet::spent_entry, park::LedgerLine::ParkEntranceTickets);
                return true;
            }
            for (const entt::entity m : party)
                --r.ctx().get<Turnstile>().in[std::to_underlying(r.get<Visitor>(m).age)];
            ++r.ctx().emplace<Turnstile>().turned_away;
            return false;
        }

        void share(std::optional<Workers&> workers, usize count, const std::function<void(usize, usize)>& body)
        {
            if (workers)
                workers->for_ranges(count, body);
            else
                body(0, count);
        }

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
        };

        /// Whether the guest, or anyone in their party, carries a park map.
        bool party_map(const entt::registry& r, entt::entity guest)
        {
            if (r.all_of<ParkMap>(guest))
                return true;
            const auto* member = r.try_get<Member>(guest);
            return member != nullptr && r.valid(member->party) && std::ranges::any_of(r.get<Party>(member->party).members, [&](entt::entity m) { return r.all_of<ParkMap>(m); });
        }

        /// Whom a pool's crowd counts besides those already in it.
        enum class Counting : u8
        {
            InIt,
            AndOnTheWay,
        };

        /// Whether `pool` has as many guests as it takes: those changing, swimming or on its rides, by the room they
        /// came in at or swim on from, and with `Counting::AndOnTheWay` those walking to one of its rooms.
        bool pool_full(const entt::registry& r, entt::entity pool, Counting counting)
        {
            const auto* water = r.valid(pool) ? r.try_get<SwimPool>(pool) : nullptr;
            if (water == nullptr)
                return false;
            usize n = 0;
            for (const auto [e, errand] : r.view<const Errand>().each())
            {
                const auto* swimmer = r.try_get<Swimmer>(e);
                const entt::entity room = errand.kind == ErrandKind::Swimming || (counting == Counting::AndOnTheWay && errand.kind == ErrandKind::Heading) ? errand.target : swimmer != nullptr ? swimmer->room : entt::null;
                n += r.valid(room) && r.all_of<PoolDoor>(room) && r.get<PoolDoor>(room).pool == pool;
            }
            return static_cast<f32>(n) >= kTuning.pools.crowd * static_cast<f32>(water->water.size());
        }

        std::vector<Offer> offers(const entt::registry& r)
        {
            std::vector<Offer> out;
            for (const entt::entity e : sorted(r.view<const Attraction>()))
            {
                const Attraction& a = r.get<Attraction>(e);
                if (!a.open || !a.entrance)
                    continue;
                if (const auto* shop = r.try_get<Shop>(e))
                {
                    out.push_back({ .entity = e, .kind = AttractionKind::Shop, .product = shop->product, .entrance = *a.entrance, .price = a.price, .intensity = 0, .cover = 1, .serve = shop->serve, .splash = false });
                    if (const auto map = std::ranges::find(shop->menu, Product::Map, &Ware::product); map != shop->menu.end() && shop->product != Product::Map)
                        out.push_back({ .entity = e, .kind = AttractionKind::Shop, .product = Product::Map, .entrance = *a.entrance, .price = map->price, .intensity = 0, .cover = 1, .serve = Serve::Any, .splash = false });
                }
                else if (const auto* ride = r.try_get<CycleRide>(e))
                {
                    // A ride with more than one station is on offer at each, guests going to the nearest.
                    out.push_back({ .entity = e, .kind = AttractionKind::Ride, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, a), .intensity = ride->intensity.value, .cover = ride->cover.value, .serve = Serve::Any, .splash = ride->splash, .excitement = ride->excitement.value, .nausea = ride->nausea.value, .worth = ride_worth(*ride), .untested = ride->untested, .queued = ride->queue.size(), .tracked = r.all_of<Trains>(e), .no_children = ride->no_children });
                    for (const Stop& stop : ride->stops)
                        if (stop.entrance)
                            out.push_back({ .entity = e, .kind = AttractionKind::Ride, .product = Product::Drink, .entrance = *stop.entrance, .price = ride_price(r, a), .intensity = ride->intensity.value, .cover = ride->cover.value, .serve = Serve::Any, .splash = ride->splash, .excitement = ride->excitement.value, .nausea = ride->nausea.value, .worth = ride_worth(*ride), .untested = ride->untested, .queued = stop.queue.size(), .tracked = r.all_of<Trains>(e), .no_children = ride->no_children });
                }
                else if (const auto* door = r.try_get<PoolDoor>(e))
                {
                    // A full pool is not on offer till some leave.
                    if (pool_full(r, door->pool, Counting::AndOnTheWay))
                        continue;
                    out.push_back({ .entity = e, .kind = AttractionKind::Pool, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, a), .intensity = 0, .cover = 0, .serve = Serve::Any, .splash = false });
                }
                else if (const auto* gallery = r.try_get<Gallery>(e))
                {
                    // Nor a gallery with every window taken; those in it are its queue.
                    const usize in = watching(r, e);
                    if (in >= gallery->windows)
                        continue;
                    out.push_back({ .entity = e, .kind = AttractionKind::Gallery, .product = Product::Drink, .entrance = *a.entrance, .price = ride_price(r, a), .intensity = 0, .cover = 1, .serve = Serve::Any, .splash = false, .excitement = gallery->excitement.value, .nausea = 0, .worth = gallery_worth(*gallery), .untested = false, .queued = in });
                }
            }
            return out;
        }

        /// The nearest offer the guest can pay for that `wanted` picks, with the walk there.
        template<typename Pick> std::optional<Destination> nearest_offer(const PathNetwork& paths, NodeId at, const std::vector<Offer>& offers, const Wallet& wallet, const Pick& pick)
        {
            std::vector<entt::entity> wanted;
            std::vector<NodeId> entrances;
            units::Money dearest { };
            for (const Offer& o : offers)
            {
                if (o.price > wallet.cash || !pick(o))
                    continue;
                wanted.push_back(o.entity);
                entrances.push_back(o.entrance);
                dearest = std::max(dearest, o.price);
            }
            if (wanted.empty())
                return std::nullopt;
            // A ride there on the way only with what they would still have left for it.
            auto found = paths.route_nearest(at, entrances, Walker::Guest, (wallet.cash - dearest).value);
            if (!found)
                return std::nullopt;
            return Destination { .target = wanted[found->target], .walk = std::move(found->walk) };
        }

        /// How many guests a ride's queue `line` holds; no limit for a ride guests walk straight into.
        usize queue_room(const std::vector<NodeId>& line)
        {
            if (line.empty())
                return std::numeric_limits<usize>::max();
            // Up to the middle of the line's far tile.
            return static_cast<usize>(static_cast<f32>(line.size() - 1) / kTuning.queues.spacing.value) + 1;
        }

        /// Where the guest goes next: a shop or facility for the most pressing need there is one for, else now
        /// and then a ride. In the rain with no umbrella, a guest getting wet wants one first, and rides only
        /// under cover. On a hot day food and drink is best cold, on a cold day hot; a guest too hot wants
        /// something cold to eat or drink, or a ride that splashes them. A party with a map goes for rides more
        /// often; one without now and then goes to buy one, and one with cash to spare a souvenir (souvenirs.hpp). A child never picks a ride not for children, and a party
        /// with `children` among them seldom does.
        /// What else about a guest (or their party) sways where they go next.
        struct Chooser
        {
            bool rained_on = false; ///< Getting wet, with no umbrella
            f32 daring = 0;         ///< Added to the wildest ride they would go on
            units::Degrees temperature { };
            bool with_map = false; ///< They or their party carry a park map
            entt::entity last_ridden { entt::null };
            entt::entity favourite { entt::null };
            bool child = false;
            bool children = false; ///< A child among their party
            f32 souvenir_keen = 0;
        };

        std::optional<Destination> choose(const PathNetwork& paths, NodeId at, const std::vector<Offer>& offers, const Needs& needs, const Mood& mood, const Wallet& wallet, Dice& dice, const Taste& taste, const NameCheats& cheats, const Chooser& guest)
        {
            struct Want
            {
                f32 need;
                Product product;
                bool cold = false; ///< Only something cold will do
            };
            const f32 hot = mood.heat.value;
            std::array<Want, 8> wants { {
                { guest.rained_on && mood.wet.value > 0 ? 1.0f : 0.0f, Product::Umbrella },
                { needs.thirst.value, Product::Drink },
                { needs.hunger.value, Product::Food },
                { hot, Product::Drink, true },
                { hot, Product::Food, true },
                { needs.bladder.value, Product::Toilet },
                { mood.nausea.value, Product::FirstAid },
                { (wallet.cash.value < kTuning.facilities.low_cash.value || wallet.needs_cash) && wallet.bank.value > 0 ? 1.0f : 0.0f, Product::CashMachine },
            } };
            std::ranges::stable_sort(wants, std::greater { }, &Want::need);
            const Serve suits = hot >= kTuning.needs.want.value || guest.temperature.value >= kTuning.weather.hot.value ? Serve::Cold : guest.temperature.value < kTuning.weather.cold.value ? Serve::Hot : Serve::Any;
            const Serve wrong = suits == Serve::Cold ? Serve::Hot : suits == Serve::Hot ? Serve::Cold : Serve::Any;
            // What suits the weather, else anything but what does not.
            enum class Fit : u8
            {
                Suits,
                NotWrong,
            };
            const auto shop = [&](Product product, Fit fit) { return nearest_offer(paths, at, offers, wallet, [&](const Offer& o) { return o.kind == AttractionKind::Shop && o.product == product && (fit == Fit::Suits ? o.serve == suits : o.serve != wrong || wrong == Serve::Any); }); };
            for (const Want& want : wants)
            {
                if (want.need < kTuning.needs.want.value)
                    break;
                if (want.cold)
                {
                    if (auto found = nearest_offer(paths, at, offers, wallet, [&](const Offer& o) { return o.kind == AttractionKind::Shop && o.product == want.product && o.serve == Serve::Cold; }))
                        return found;
                    continue;
                }
                if (suits != Serve::Any)
                    if (auto found = shop(want.product, Fit::Suits))
                        return found;
                if (auto found = shop(want.product, Fit::NotWrong))
                    return found;
                // Only dearer ones than they can pay for: off for more cash first.
                if (wallet.bank.value > 0 && std::ranges::any_of(offers, [&](const Offer& o) { return o.kind == AttractionKind::Shop && o.product == want.product && o.price > wallet.cash; }))
                    if (auto found = shop(Product::CashMachine, Fit::NotWrong))
                        return found;
            }
            // A swim, when they wish for one enough for the weather.
            if (needs.swim.value >= swim_wish_needed(guest.temperature.value))
                if (auto found = nearest_offer(paths, at, offers, wallet, [](const Offer& o) { return o.kind == AttractionKind::Pool; }))
                    return found;
            const bool maps_sold = std::ranges::any_of(offers, [](const Offer& o) { return o.product == Product::Map && o.kind == AttractionKind::Shop; });
            if (!guest.with_map && maps_sold && random::chance(dice.state, kTuning.surroundings.map_wish.value))
                if (auto found = shop(Product::Map, Fit::NotWrong))
                    return found;
            const bool souvenirs_sold = std::ranges::any_of(offers, [](const Offer& o) { return o.product == Product::Souvenir && o.kind == AttractionKind::Shop; });
            if (souvenirs_sold && wallet.cash.value >= kTuning.facilities.low_cash.value && random::chance(dice.state, kSetOutForSouvenir.value * guest.souvenir_keen))
                if (auto found = shop(Product::Souvenir, Fit::NotWrong))
                    return found;
            const f64 ride_chance = std::min(1.0, kTuning.needs.ride_chance.value * (guest.with_map ? kTuning.surroundings.map_rides : 1));
            if (mood.nausea.value >= kTuning.needs.max_nausea.value || !random::chance(dice.state, ride_chance))
                return std::nullopt;
            const f32 wildest = std::min(mood.tolerance.value + kTuning.sickness.wildest.value, taste.most.value) + guest.daring;
            const f32 least_cover = guest.rained_on ? kTuning.weather.covered.value : 0;
            const glm::vec3 here = paths.centre(at);
            const f32 reach = (guest.with_map ? kTuning.choosing.map_reach : kTuning.choosing.reach) * paths.tile_size;
            // Any ride in reach that suits them and that they want enough, the likelier the more they want it, the
            // nearer it is and the shorter its queue.
            enum class Rides : u8
            {
                Splashing,
                Any,
            };
            const auto ride = [&](Rides rides) -> std::optional<Destination> {
                std::vector<std::pair<const Offer*, f32>> weighed;
                f32 total = 0;
                for (const Offer& o : offers)
                {
                    // An untested ride's intensity is not known yet, so it puts no one off; nor does a ride a cheat has
                    // them try whatever it is like.
                    const bool tried = o.tracked ? cheats.ride_all_tracked : cheats.ride_all_flat;
                    // A gallery is taken as a ride of no intensity, that suits those wanting a calm one.
                    const bool gallery = o.kind == AttractionKind::Gallery;
                    if ((o.kind != AttractionKind::Ride && !gallery) || o.price > wallet.cash || (!o.untested && !tried && !gallery && (o.intensity > wildest || o.intensity < taste.least.value)) || (o.cover < least_cover && !tried) || (rides == Rides::Splashing && !o.splash))
                        continue;
                    if (o.no_children && (guest.child || (guest.children && !random::chance(dice.state, kTuning.choosing.with_children.value))))
                        continue;
                    const RideInMind in_mind { .excitement = { o.excitement }, .intensity = { o.intensity }, .nausea = { o.nausea }, .price = o.price, .worth = o.worth, .favourite = o.entity == guest.favourite, .just_been = o.entity == guest.last_ridden, .untested = o.untested };
                    const f32 wants = tried ? std::max(ride_appeal(in_mind, taste, mood), kTuning.choosing.bar) : ride_appeal(in_mind, taste, mood);
                    const f32 near = 1 - glm::distance(here, paths.centre(o.entrance)) / reach;
                    if (wants < kTuning.choosing.bar || near <= 0)
                        continue;
                    weighed.emplace_back(&o, ride_pull(wants, near, o.queued));
                    total += weighed.back().second;
                }
                f32 roll = static_cast<f32>(random::unit(dice.state)) * total;
                for (const auto& [o, weight] : weighed)
                {
                    roll -= weight;
                    if (roll > 0 && o != weighed.back().first)
                        continue;
                    // On the way only with what they would still have left for it.
                    auto found = paths.route_nearest(at, std::span(&o->entrance, 1), Walker::Guest, (wallet.cash - o->price).value);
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

        glm::vec3 lane_point(const PathNetwork& paths, NodeId node, glm::vec2 lane)
        {
            return paths.centre(node) + glm::vec3(lane.x, 0.0f, lane.y);
        }

        /// The lane next after `was` on the way to `want`, at most a lane's drift across, so walkers never cut
        /// sharply over the path.
        glm::vec2 lane_towards(glm::vec2 was, glm::vec2 want)
        {
            const f32 most = kTuning.walking.lane_drift.value;
            return glm::clamp(was + glm::clamp(want - was, -most, most), -kLaneReach, kLaneReach);
        }

        /// The lane of the `place`th of `of` standing together in a ring on a tile, the ring turned by `turn`: the
        /// more of them, the wider the ring, so neighbours keep apart.
        glm::vec2 ring_lane(usize place, usize of, units::Radians turn = { })
        {
            const f32 n = static_cast<f32>(std::max<usize>(of, 1));
            const f32 radius = std::clamp(kTuning.walking.ring_gap.value * n / (2 * glm::pi<f32>()), kTuning.walking.huddle_radius.value, kLaneReach);
            const f32 angle = 2 * glm::pi<f32>() * static_cast<f32>(place) / n + turn.value;
            return radius * glm::vec2(math::sin(angle), math::cos(angle));
        }

        /// The guest's place among their party's members, and how many there are.
        struct PartyPlace
        {
            usize place = 0;
            usize of = 1;
        };
        PartyPlace place_in_party(const entt::registry& r, entt::entity guest)
        {
            const auto* member = r.try_get<Member>(guest);
            if (member == nullptr)
                return { };
            const auto& members = r.get<Party>(member->party).members;
            return { .place = static_cast<usize>(std::ranges::find(members, guest) - members.begin()), .of = members.size() };
        }

        /// Where a guest walks off their party's middle: their place in a ring, so no two members walk in one
        /// another. Nowhere off it for a guest on their own.
        glm::vec2 party_slot(const entt::registry& r, entt::entity guest)
        {
            const auto [place, of] = place_in_party(r, guest);
            return of > 1 ? ring_lane(place, of) : glm::vec2 { 0.0f };
        }

        /// Where on its entrance tile `guest` stands at a stall's counter, or a gallery's window, `counter` that way
        /// (Shop::counter, Gallery::window): at the tile's edge towards it, at one of a few places along it, by who
        /// they are.
        glm::vec2 counter_lane(glm::vec2 counter, entt::entity guest)
        {
            constexpr f32 kReach = 1.2f;                                       ///< Chosen by eye: just short of kLaneReach
            constexpr std::array<f32, 4> kPlaces { -0.9f, -0.3f, 0.3f, 0.9f }; ///< Chosen by eye: along the counter
            const glm::vec2 across { -counter.y, counter.x };
            return counter * kReach + across * kPlaces[entt::to_integral(guest) % kPlaces.size()];
        }

        /// A wandering guest (with their party, all walking with them) that may go home now: one done with
        /// the park, by night a family, in a storm anyone. Where they go, and the way there: out of the gate and
        /// on to the nearest spawn point, or the gate itself when no spawn point can be reached from it. A party
        /// goes by how done its members are on average. `cash_machine` is whether the park has one open.
        std::optional<Destination> going_home(const entt::registry& r, const PathNetwork& paths, entt::entity guest, NodeId at, Dice& dice, bool night, bool storm, bool cash_machine, u64 tick)
        {
            // A guest of honour stays for their whole visit, then heads straight out.
            const auto* vip = r.try_get<Vip>(guest);
            if (vip != nullptr && !vip->leaving)
                return std::nullopt;
            const auto done = [&](entt::entity g) {
                f64 chance = 0;
                if (const auto* mood = r.try_get<Mood>(g))
                    chance = mood->happiness.value < kTuning.leaving.fed_up.value ? kTuning.leaving.fed_up_leave.value : mood->energy.value < kTuning.leaving.worn_out.value && mood->happiness.value < kTuning.leaving.enjoying.value ? kTuning.leaving.worn_out_leave.value : 0;
                // shortcut: guests from a save count their stay from when the park was loaded; read their saved
                // time in the park once its unit is settled.
                const f32 hours = static_cast<f32>(tick - r.get<Visitor>(g).arrived) * kTickSeconds / kSecondsPerHour;
                chance += hours > 2 * kTuning.leaving.long_stay_hours ? 2 * kTuning.leaving.long_stay.value : hours > kTuning.leaving.long_stay_hours ? kTuning.leaving.long_stay.value : 0;
                if (const auto* wallet = r.try_get<Wallet>(g); wallet != nullptr && wallet->cash.value < kTuning.facilities.low_cash.value && (!cash_machine || wallet->bank.value <= 0))
                    chance += kTuning.leaving.broke.value;
                return chance;
            };
            f64 fed_up = done(guest);
            if (const auto* member = r.try_get<Member>(guest))
            {
                const auto& members = r.get<Party>(member->party).members;
                fed_up = 0;
                for (const entt::entity m : members)
                    fed_up += done(m);
                fed_up /= static_cast<f64>(std::max<usize>(members.size(), 1));
            }
            const f64 chance = fed_up + (night && age_of(r, guest) != AgeGroup::Teen ? kTuning.leaving.night.value : 0) + (storm ? kTuning.leaving.storm.value : 0);
            if (vip == nullptr && (chance == 0 || !random::chance(dice.state, chance * kTuning.needs.idle.value)))
                return std::nullopt;
            if (const auto* member = r.try_get<Member>(guest); member != nullptr && (!r.get<Party>(member->party).away.empty() || std::ranges::any_of(r.get<Party>(member->party).members, [&](entt::entity m) { return m != guest && r.get<Errand>(m).kind != ErrandKind::Following; })))
                return std::nullopt;
            for (const auto [gate, at_gate] : r.view<const ParkGate>().each())
                if (auto walk = paths.route(at, at_gate.node, Walker::Guest, r.get<Wallet>(guest).cash.value))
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

        /// The guest goes home: they stop needing, feeling and walking, and leave their party.
        void leave(entt::registry& r, entt::entity guest)
        {
            // Those turned away at the gate never came in.
            if (const auto* outside = r.try_get<Outside>(guest); outside == nullptr || outside->way != Outside::Way::TurnedAway)
                ++r.ctx().emplace<Turnstile>().out[static_cast<usize>(age_of(r, guest))];
            r.remove<Needs, Mood, Wallet, Errand, Stride, Dice, Member, Linger, Gesture, Glance, Watching, Carried, RideWalk, Crossing, Swimmer, PoolRoute, Outside>(guest);
            r.emplace<Left>(guest);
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

    units::Money worth_of(const Ware& ware, units::Money flat, f32 temperature)
    {
        const usize band = temperature < kTuning.weather.cold.value ? 1 : temperature >= kTuning.weather.hot.value ? 2 : 0;
        return ware.worth[band].value > 0 ? ware.worth[band] : flat;
    }

    bool pay(entt::registry& r, entt::entity guest, units::Money price, units::Money Wallet::* on, park::LedgerLine line)
    {
        std::vector<entt::entity> payers { guest };
        if (const auto* member = r.try_get<Member>(guest); member != nullptr && r.valid(member->party))
            for (const entt::entity m : r.get<Party>(member->party).members)
                if (m != guest && r.all_of<Wallet>(m))
                    payers.push_back(m);
        std::ranges::stable_sort(payers.begin() + 1, payers.end(), std::greater { }, [&](entt::entity m) { return r.get<Wallet>(m).cash.value; });
        if (std::ranges::fold_left(payers, i64 { 0 }, [&](i64 sum, entt::entity m) { return sum + r.get<Wallet>(m).cash.value; }) < price.value)
            return false;
        i64 owed = price.value;
        for (const entt::entity m : payers)
        {
            Wallet& wallet = r.get<Wallet>(m);
            const i64 part = std::clamp(wallet.cash.value, i64 { 0 }, owed);
            wallet.cash.value -= part;
            wallet.spent.value += part;
            if (on != nullptr)
                (wallet.*on).value += part;
            owed -= part;
        }
        r.ctx().emplace<Receipts>().paid[std::to_underlying(line)].value += price.value;
        return true;
    }

    NodeId wander(const PathNetwork& paths, NodeId at, std::optional<NodeId> came, Dice& dice, Walker who, const staff::Patrol* patrol)
    {
        std::array<NodeId, 4> ways { };
        usize count = 0;
        for (const std::optional<NodeId> n : paths.nodes()[at.value].next)
            if (n && n != came && !paths.nodes()[n->value].queue && paths.may_step(at, *n, who) && (patrol == nullptr || patrol->covers(paths.nodes()[n->value].tile)))
                ways[count++] = *n;
        if (count == 0)
            return came && paths.may_step(at, *came, who) ? *came : at;
        return ways[random::below(dice.state, count)];
    }

    glm::vec2 new_lane(Dice& dice, glm::vec2 was, glm::vec2 slot)
    {
        const glm::vec2 drift { static_cast<f32>(random::between(dice.state, -kTuning.walking.lane_drift.value, kTuning.walking.lane_drift.value)), static_cast<f32>(random::between(dice.state, -kTuning.walking.lane_drift.value, kTuning.walking.lane_drift.value)) };
        const f32 reach = kLaneReach - glm::length(slot);
        return lane_towards(was, glm::clamp(was - slot + drift, -reach, reach) + slot);
    }

    f32 step_length(const PathNetwork& paths, const Stride& s)
    {
        return glm::distance(lane_point(paths, s.from, s.lane_from), lane_point(paths, s.to, s.lane_to));
    }

    void walk_on(const PathNetwork& paths, Stride& s, f32 left)
    {
        if (s.from == s.to || s.progress.value != 0 || left <= 0)
            return;
        const f32 length = step_length(paths, s);
        s.progress.value = length > 0 ? std::min(left / length, 1.0f) : 1;
    }

    void face_moved(Pose& pose, f32 dt)
    {
        const glm::vec2 moved { pose.position.x - pose.was.x, pose.position.z - pose.was.z };
        if (glm::dot(moved, moved) < 0.0001f)
            return;
        const f32 turn = std::remainder(math::atan2(moved.x, moved.y) - pose.was_heading.value, 2 * glm::pi<f32>()) / 2;
        const f32 most = kTuning.walking.turn_rate.value * dt;
        pose.heading.value = pose.was_heading.value + std::clamp(turn, -most, most);
    }

    void place(const PathNetwork& paths, const Stride& s, Pose& pose)
    {
        const glm::vec3 a = lane_point(paths, s.from, s.lane_from);
        const glm::vec3 b = lane_point(paths, s.to, s.lane_to);
        pose.position = glm::mix(a, b, s.progress.value);
        pose.position.y = paths.surface(s.from, s.to, { pose.position.x, pose.position.z });
    }

    bool eating(const entt::registry& r, entt::entity guest)
    {
        const auto* carried = r.try_get<Carried>(guest);
        return carried != nullptr && carried->food && carried->bites > 0;
    }

    bool munching(const entt::registry& r, entt::entity guest)
    {
        const auto* carried = r.try_get<Carried>(guest);
        return carried != nullptr && carried->held && carried->bites > 0;
    }

    void free_hand(entt::registry& r, entt::entity guest, Carried& carried, NodeId at)
    {
        if (carried.pocketed < Carried::kPockets)
            ++carried.pocketed;
        else
            r.emplace<Litter>(r.create(), Litter { at, carried.kind, 0 });
        carried.held = false;
        if (carried.pocketed == 0)
            r.remove<Carried>(guest);
    }

    void bin_empties(entt::registry& r, entt::entity guest, Carried& carried, entt::entity bin)
    {
        auto& b = r.get<Bin>(bin);
        for (bool hand = carried.held && carried.bites == 0; (hand || carried.pocketed > 0) && b.contents + 1 <= b.capacity; hand = false)
        {
            b.contents += 1;
            if (hand)
                carried.held = false;
            else
                --carried.pocketed;
        }
        r.emplace_or_replace<Gesture>(guest, Gesture { .kind = GestureKind::HandOver, .left = kTuning.gestures.shown, .at = bin });
        if (!carried.held && carried.pocketed == 0)
            r.remove<Carried>(guest);
    }

    entt::entity be_sick(entt::registry& r, entt::entity guest, NodeId at)
    {
        const entt::entity mess = r.create();
        r.emplace<Litter>(mess, Litter { .node = at, .vomit = true });
        auto& mood = r.get<Mood>(guest);
        mood.nausea.value = clamp01(mood.nausea.value - kTuning.sickness.relief.value);
        r.emplace_or_replace<Gesture>(guest, GestureKind::Retch, kTuning.gestures.shown.value);
        return mess;
    }

    AgeGroup age_of(const entt::registry& r, entt::entity guest)
    {
        const auto* visitor = r.try_get<Visitor>(guest);
        return visitor != nullptr ? visitor->age : AgeGroup::Adult;
    }

    Taste taste_of(const entt::registry& r, entt::entity guest)
    {
        const auto* taste = r.try_get<Taste>(guest);
        return taste != nullptr ? *taste : Taste { };
    }

    f32 time_of_day(const entt::registry& r)
    {
        const auto* found = r.ctx().find<Daylight>();
        return found != nullptr ? found->time.value : Daylight { }.time.value;
    }

    Weather weather_in(const entt::registry& r)
    {
        const auto* found = r.ctx().find<Weather>();
        return found != nullptr ? *found : Weather { };
    }

    f32 side_after(random::RandomState& dice, f32 ahead)
    {
        const f32 side = kTuning.queues.reach.value * static_cast<f32>(random::between(dice, kTuning.queues.nearest_side.value, 1.0));
        return ahead > 0 || (ahead == 0 && random::chance(dice, 0.5)) ? -side : side;
    }

    void step_guests(SimWorld& world, std::optional<Workers&> workers, const Weather& weather, bool night, std::optional<profiling::Scope>& phase)
    {
        entt::registry& r = world.registry;
        const PathNetwork& paths = world.paths;

        // 1. What the rest needs: the tick's time, the hurry cheat run down, the cash machines, cover and shade.
        // shortcut: what counts in steps (rests, huddles, timers) runs at full speed in slow motion; upgrade if
        // slow motion is ever more than a look.
        const f32 dt = kTickSeconds / current_guest_slowdown(world);
        world.cheats.hurry.value = std::max(world.cheats.hurry.value - kTickSeconds, 0.0f);
        const f32 now = static_cast<f32>(world.tick) * kTickSeconds;

        // shortcut: rides counted as the different ones a guest has been on, not every go; upgrade once guests
        // count each go.
        const auto souvenir_keenness_of = [&](entt::entity g) {
            const auto* ridden = r.try_get<Ridden>(g);
            const auto* held = r.try_get<Souvenirs>(g);
            return souvenir_keenness(age_of(r, g) == AgeGroup::Adult, r.get<Mood>(g).happiness, ridden != nullptr ? ridden->rides.size() : 0, held != nullptr ? held->bought : u8 { 0 });
        };
        const auto shops = r.view<const Shop>();
        const bool cash_machine = std::ranges::any_of(shops, [&](entt::entity e) { return shops.get<const Shop>(e).product == Product::CashMachine; });
        // Under cover (roof), or in the shade (roof or trees): on a ride under cover, or on a path tile.
        enum class Over : u8
        {
            Cover,
            Shade,
        };
        const auto under = [&](entt::entity guest, Over over) {
            const auto* errand = r.try_get<Errand>(guest);
            if (errand != nullptr && errand->kind == ErrandKind::Riding)
            {
                const auto* ride = r.valid(errand->target) ? r.try_get<CycleRide>(errand->target) : nullptr;
                return ride != nullptr && ride->cover.value >= kTuning.weather.covered.value;
            }
            const auto* stride = r.try_get<Stride>(guest);
            if (stride == nullptr || stride->from.value >= paths.nodes().size())
                return false;
            const PathNode& node = paths.nodes()[stride->from.value];
            return over == Over::Shade ? node.shaded : node.covered;
        };
        // Out of the rain: under an umbrella, or under cover.
        const auto sheltered = [&](entt::entity guest) { return r.all_of<Umbrella>(guest) || under(guest, Over::Cover); };
        const bool sun = weather.sunny && weather.temperature.value >= kTuning.weather.hot.value;

        phase.emplace("Needs");
        // 2. Needs and moods.
        {
            const f32 thirst = 1 + kTuning.weather.heat_per_degree.value * std::max(weather.temperature.value - kTuning.weather.hot.value, 0.0f);
            const f32 hunger = 1 + kTuning.weather.heat_per_degree.value * std::max(kTuning.weather.cold.value - weather.temperature.value, 0.0f);
            const auto view = r.view<Needs, Mood>();
            const auto guests = sorted(view);
            share(workers, guests.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    auto [needs, mood] = view.get<Needs, Mood>(guests[i]);
                    mood.nausea.value = clamp01(mood.nausea.value - kTuning.sickness.settle.value * dt / (eating(r, guests[i]) ? kTuning.sickness.full_stomach.value : 1));
                    needs.thirst.value = clamp01(needs.thirst.value + kTuning.needs.thirst.value * thirst * dt);
                    needs.hunger.value = clamp01(needs.hunger.value + kTuning.needs.hunger.value * hunger * dt);
                    // A bite now and then of what they bought, until it is gone.
                    if (auto* carried = r.try_get<Carried>(guests[i]); carried != nullptr && carried->bites > 0 && (carried->since.value += dt) >= kTuning.eating.bite.value)
                    {
                        f32& need = carried->food ? needs.hunger.value : needs.thirst.value;
                        need = clamp01(need - carried->fill.value);
                        carried->since.value = 0;
                        --carried->bites;
                    }
                    if (weather.rain && !sheltered(guests[i]))
                        mood.wet.value = clamp01(mood.wet.value + kTuning.weather.wetting.value * (weather.storm ? 2 : 1) * dt);
                    else
                        mood.wet.value = clamp01(mood.wet.value - kTuning.weather.drying.value * dt);
                    // Wet is only a misery when it is not hot.
                    if (mood.wet.value >= kTuning.needs.want.value && weather.temperature.value < kTuning.weather.hot.value)
                        mood.happiness.value = clamp01(mood.happiness.value - kTuning.weather.wet_gloom.value * (weather.temperature.value < kTuning.weather.cold.value ? 2 : 1) * dt);
                    // The sun heats those out in it; shade, a cooler day and getting wet cool them.
                    const f32 sweat = sun && !under(guests[i], Over::Shade) ? kTuning.weather.sweat.value * (1 + kTuning.weather.heat_per_degree.value * (weather.temperature.value - kTuning.weather.hot.value)) : -kTuning.weather.cooling.value;
                    mood.heat.value = clamp01(mood.heat.value + (sweat - (mood.wet.value > 0 ? kTuning.weather.cooling.value : 0)) * dt);
                    if (mood.heat.value >= kTuning.needs.want.value)
                        mood.happiness.value = clamp01(mood.happiness.value - kTuning.weather.heat_gloom.value * dt);
                    needs.bladder.value = clamp01(needs.bladder.value + kTuning.needs.bladder.value * dt);
                    // Swimming eases the wish to swim over a stay; out of the pool it grows as they like pools.
                    if (const auto* errand = r.try_get<Errand>(guests[i]); errand != nullptr && errand->kind == ErrandKind::Swimming)
                        needs.swim.value = clamp01(needs.swim.value - dt / kTuning.pools.stay.value);
                    else if (const auto* taste = r.try_get<Taste>(guests[i]))
                        needs.swim.value = clamp01(needs.swim.value + kTuning.pools.longing.value * taste->pools.value * dt);
                    mood.energy.value = clamp01(mood.energy.value - kTuning.needs.tiring.value * dt);
                    if (std::max({ needs.thirst.value, needs.hunger.value, needs.bladder.value }) >= kTuning.needs.pressing.value)
                        mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.gloom.value * dt);
                }
            });
        }

        // 3. Gestures shown long enough end.
        for (auto [g, gesture] : r.view<Gesture>().each())
            if ((gesture.left.value -= dt) <= 0)
                r.remove<Gesture>(g);

        // 4. Set on edge by a cheat, guests on foot now and then stop to look round behind them, sure they are
        // watched; or, in the other, to take a photo.
        // shortcut: anyone takes photos, as guests carry no cameras yet; only those with one once they do.
        world.cheats.nervous.value = std::max(world.cheats.nervous.value - kTickSeconds, 0.0f);
        world.cheats.photos.value = std::max(world.cheats.photos.value - kTickSeconds, 0.0f);
        if (world.cheats.nervous.value > 0 || world.cheats.photos.value > 0)
        {
            const auto on_foot = r.view<const Visitor, const Stride, Dice>(entt::exclude<Left, Gesture, Linger, Watching, Held>) | std::ranges::to<std::vector<entt::entity>>();
            for (const entt::entity g : on_foot)
            {
                if (!random::chance(r.get<Dice>(g).state, dt / kSpellGap.value))
                    continue;
                const bool nervous = world.cheats.nervous.value > 0 && (world.cheats.photos.value <= 0 || random::chance(r.get<Dice>(g).state, 0.5));
                r.emplace<Gesture>(g, nervous ? GestureKind::LookRound : GestureKind::Photo, kTuning.gestures.shown.value);
                if (nervous)
                    think(r, g, ThoughtKind::Watched, entt::null, now);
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

        phase.emplace("Walking");
        // 6. Now and then, each open, working ride with more than one station becomes a set of links between them,
        // as long as the wait at the station boarded at, the ride on to the other and getting through both,
        // walked at an adult's pace. Its ticket is the toll.
        if (world.tick % ticks(kTuning.transport.refresh.value) == 0)
        {
            world.paths.clear_links();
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
                        const std::optional<NodeId> in = entrance_of(r, e, from);
                        const std::optional<NodeId> out = exit_of(r, e, to);
                        if (in && out)
                            world.paths.link({ .from = *in, .to = *out, .length = seconds * pace, .toll = ride_price(r, attraction), .owner = entt::to_integral(e) });
                    }
                }
            }
        }

        // 7. Walking and deciding. Arrivals are noted per guest and dealt with after.
        const auto movers_view = r.view<Errand, Stride, Pose, Dice, const Needs, const Mood, const Wallet>();
        const auto movers = sorted(movers_view);
        std::vector<entt::entity> arrived(movers.size(), entt::null);
        // Of those come to a station to ride on across the park: the rest of their way, from its exit.
        std::vector<std::vector<NodeId>> crossing(movers.size());
        {
            const std::vector<Offer> on_offer = offers(r);
            // Footpath tiles under cover and in the shade, where guests go out of the rain or the sun.
            std::vector<NodeId> covers;
            std::vector<NodeId> shades;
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
            std::vector<NodeId>& free_benches = world.buffers.free_benches;
            std::vector<entt::entity>& sat_on = world.buffers.sat_on;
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
            std::vector<entt::entity>& map_readers = world.buffers.map_readers;
            map_readers.assign(movers.size(), entt::null);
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
                            const f32 length = step_length(paths, stride);
                            stride.progress.value += length > 0 ? gait_pace(stride.speed, mood.energy, stride.gait).value * dt / length : 1;
                            left = (stride.progress.value - 1) * length;
                        }
                        if (stride.progress.value < 1)
                        {
                            place(paths, stride, pose);
                            continue;
                        }

                        // 3. At the tile `to`: a new step starts there.
                        const NodeId came = stride.from;
                        const NodeId at = stride.to;
                        stride.from = at;
                        stride.progress.value = 0;
                        stride.fresh = true;
                        if (const auto* visitor = r.try_get<Visitor>(movers[i]))
                            stride.gait = pick_gait(visitor->age, mood, needs, dice.state);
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
                                const auto [place, of] = place_in_party(r, movers[i]);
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
                                const bool child = age_of(r, movers[i]) == AgeGroup::Child;
                                bool children = child;
                                if (const auto* member = r.try_get<Member>(movers[i]))
                                {
                                    for (const entt::entity m : r.get<Party>(member->party).members)
                                    {
                                        children = children || age_of(r, m) == AgeGroup::Child;
                                        const Needs& n = r.get<Needs>(m);
                                        want = { std::max(want.hunger.value, n.hunger.value), std::max(want.thirst.value, n.thirst.value), std::max(want.bladder.value, n.bladder.value), std::max(want.swim.value, n.swim.value) };
                                        feel.nausea.value = std::max(feel.nausea.value, r.get<Mood>(m).nausea.value);
                                        feel.tolerance.value = std::min(feel.tolerance.value, r.get<Mood>(m).tolerance.value);
                                        feel.wet.value = std::max(feel.wet.value, r.get<Mood>(m).wet.value);
                                        feel.heat.value = std::max(feel.heat.value, r.get<Mood>(m).heat.value);
                                        feel.energy.value = std::min(feel.energy.value, r.get<Mood>(m).energy.value);
                                    }
                                }
                                // Not more to eat or drink while still at what they have.
                                if (munching(r, movers[i]))
                                    want.hunger.value = want.thirst.value = 0;
                                auto goal = going_home(r, paths, movers[i], at, dice, night, weather.storm, cash_machine, world.tick);
                                const bool with_map = party_map(r, movers[i]);
                                if (!goal)
                                    goal = choose(
                                        paths, at, on_offer, want, feel, wallet, dice, taste_of(r, movers[i]), world.cheats,
                                        {
                                            .rained_on = weather.rain && !r.all_of<Umbrella>(movers[i]),
                                            .daring = night && age_of(r, movers[i]) == AgeGroup::Teen ? kTuning.night.daring.value : 0,
                                            .temperature = weather.temperature,
                                            .with_map = with_map,
                                            .last_ridden = r.all_of<Ridden>(movers[i]) ? r.get<Ridden>(movers[i]).last : entt::null,
                                            .favourite = r.all_of<Favourite>(movers[i]) ? r.get<Favourite>(movers[i]).ride : entt::null,
                                            .child = child,
                                            .children = children,
                                            .souvenir_keen = souvenir_keenness_of(movers[i]),
                                        });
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
                            else if (errand.kind == ErrandKind::Wandering && party != nullptr && errand.rest == ticks(kTuning.needs.idle.value) && (world.parties_huddle_often || random::chance(dice.state, kTuning.walking.huddle_chance.value)))
                            {
                                party->huddle = ticks(static_cast<f32>(random::between(dice.state, f64 { kTuning.walking.shortest_huddle.value }, f64 { kTuning.walking.longest_huddle.value })));
                                stride.to = at;
                                stride.progress.value = 1;
                            }
                            else if (errand.kind == ErrandKind::Wandering)
                                stride.to = wander(paths, at, came, dice, Walker::Guest);
                        }

                        // 5. The lane for the next step, then the rest of the tick's walk along it.
                        if (stride.to == at)
                            stride.lane_to = stride.lane_from;
                        else if (!ringed)
                        {
                            stride.lane_to = new_lane(dice, stride.lane_from, party_slot(r, movers[i]));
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
                        walk_on(paths, stride, left);
                        place(paths, stride, pose);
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
            }
        }

        phase.emplace("Followers");
        // 8. Followers take their leader's step, each in their own place round the party's middle.
        {
            const auto view = r.view<Errand, Stride, Pose, const Member>();
            const auto followers = sorted(view);
            share(workers, followers.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    auto [errand, stride, pose, member] = view.get(followers[i]);
                    // 1. Those not following, or busy, stay; in a huddle they step to their place in its ring.
                    if (errand.kind != ErrandKind::Following)
                        continue;
                    stride.fresh = false;
                    if (r.any_of<Gesture, Watching, Linger>(followers[i]))
                        continue; // Showing how they feel, watching or sitting; they catch up after
                    const Party& party = r.get<Party>(member.party);
                    const Stride& lead = r.get<Stride>(party.leader);
                    if (party.huddle > 0 && lead.from == lead.to && stride.to == lead.to && stride.progress.value >= 1)
                    {
                        // In a ring round a point just ahead of the leader, facing in, the leader standing on it.
                        const Pose& leader = r.get<Pose>(party.leader);
                        const glm::vec3 middle = paths.centre(lead.to);
                        glm::vec3 centre = leader.position + kTuning.walking.huddle_radius.value * glm::vec3(math::sin(leader.heading.value), 0.0f, math::cos(leader.heading.value));
                        centre.x = std::clamp(centre.x, middle.x - kLaneReach, middle.x + kLaneReach);
                        centre.z = std::clamp(centre.z, middle.z - kLaneReach, middle.z + kLaneReach);
                        const auto place_in_ring = static_cast<f32>(std::ranges::find(party.members, followers[i]) - party.members.begin());
                        const auto leader_place = static_cast<f32>(std::ranges::find(party.members, party.leader) - party.members.begin());
                        const f32 angle = math::atan2(leader.position.x - centre.x, leader.position.z - centre.z) + 2 * glm::pi<f32>() * (place_in_ring - leader_place) / static_cast<f32>(party.members.size());
                        // Stepping across to their place in the ring rather than jumping there.
                        const glm::vec3 spot = centre + kTuning.walking.huddle_radius.value * glm::vec3(math::sin(angle), 0.0f, math::cos(angle));
                        const glm::vec3 off = spot - pose.position;
                        const f32 reach = kTuning.walking.catch_up.value * stride.speed.value * dt;
                        pose.position = glm::length(off) <= reach ? spot : pose.position + off * (reach / glm::length(off));
                        pose.heading.value = angle + glm::pi<f32>();
                        stride.gait = Gait::Walk;
                        stride.from = lead.to;
                        stride.to = lead.to;
                        stride.lane_from = stride.lane_to = glm::vec2(pose.position.x - middle.x, pose.position.z - middle.z);
                        continue;
                    }
                    // 2. A tick's walk, hurrying to make up ground: on through tiles until it is spent or they are level
                    // with the leader, never passing them. A tile or more behind they run; else they keep the
                    // leader's step, running when the leader does.
                    const bool behind = stride.to != lead.to && stride.to != lead.from;
                    const units::Share energy = r.get<Mood>(followers[i]).energy;
                    stride.gait = behind || lead.gait == Gait::Run ? Gait::Run : Gait::Walk;
                    f32 left = (behind ? gait_pace(stride.speed, energy, Gait::Run).value : kTuning.walking.catch_up.value * stride.speed.value) * dt;
                    for (i32 tiles = 0; tiles < 3 && left > 0; ++tiles)
                    {
                        const bool in_step = stride.from == lead.from && stride.to == lead.to;
                        if (in_step || (stride.from != stride.to && stride.progress.value < 1))
                        {
                            // In step, closing in on the leader; else finishing their own step first.
                            const f32 until = in_step ? lead.progress.value : 1.0f;
                            if (stride.progress.value >= until)
                                break;
                            const f32 length = step_length(paths, stride);
                            const f32 gain = length > 0 ? std::min(left / length, until - stride.progress.value) : until - stride.progress.value;
                            stride.progress.value += gain;
                            left -= gain * length;
                            if (in_step)
                                break;
                            continue;
                        }
                        // At a tile, behind: the leader's step when it starts here, else the next tile towards them.
                        const NodeId at = stride.to;
                        stride.lane_from = stride.lane_to;
                        stride.from = at;
                        stride.progress.value = 0;
                        stride.fresh = true;
                        if (at == lead.from)
                            stride.to = lead.to;
                        else if (const auto way = paths.route(at, lead.from); way && !way->empty())
                            stride.to = way->front();
                        else
                        {
                            // No walk to them: put beside the leader, as before.
                            stride.from = lead.from;
                            stride.to = lead.to;
                            stride.progress.value = lead.progress.value;
                        }
                        // Towards their place round the party's middle, which the leader's lane gives.
                        if (stride.to != stride.from)
                            stride.lane_to = lane_towards(stride.lane_from, lead.lane_to - party_slot(r, party.leader) + party_slot(r, followers[i]));
                        if (stride.from == stride.to)
                            break;
                    }
                    place(paths, stride, pose);
                }
            });
        }

        phase.emplace("Spacing");
        // 9. People walking the paths near one another step apart, a little at a time, and keep to the right so two
        // meeting head on go round each other. Only those in the same or a neighbouring cell of a grid as fine as
        // the space each keeps are compared. Those sitting, watching, showing how they feel or standing with their
        // party stand still. The grid is a checkerboard: each tick only those in cells of one colour step, twice as
        // far, so half the searching is done for the same push (one crossing into the other colour may step twice running or
        // miss two, which evens out). Each reads the others where they stood before
        // anyone stepped and moves only themselves, so any split of the people can step at once.
        if (!paths.nodes().empty())
        {
            const f32 space = kTuning.walking.personal_space.value;
            auto& bodies = world.buffers.bodies;
            auto& steps = world.buffers.steps;
            // Cells of one column in a row of keys, so a cell and those above and below it are one run.
            const auto cell_key = [](i32 col, i32 row) { return i64 { col } * (i64 { 1 } << 32) + row; };
            bodies.clear();
            for (const auto [e, errand, stride, pose] : r.view<const Errand, const Stride, const Pose>().each())
            {
                const bool walking = errand.kind == ErrandKind::Wandering || errand.kind == ErrandKind::Heading || errand.kind == ErrandKind::Following || errand.kind == ErrandKind::Waiting;
                if (!walking || stride.from.value >= paths.nodes().size() || stride.to.value >= paths.nodes().size())
                    continue;
                const glm::ivec2 cell { glm::floor(glm::vec2(pose.position.x, pose.position.z) / space) };
                bodies.push_back({ .cell = cell_key(cell.x, cell.y), .at = pose.position, .who = e });
            }
            std::ranges::sort(bodies, [](const auto& a, const auto& b) { return std::tie(a.cell, a.who) < std::tie(b.cell, b.who); });
            steps.assign(bodies.size(), glm::vec2 { 0.0f });
            const f32 most = 2 * kTuning.walking.step_aside.value * dt; // Every second tick
            const i32 colour = static_cast<i32>(world.tick % 2);
            share(workers, bodies.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    const auto& me = bodies[i];
                    const glm::ivec2 cell { glm::floor(glm::vec2(me.at.x, me.at.z) / space) };
                    if (((cell.x + cell.y) & 1) != colour)
                        continue;
                    glm::vec2 away { 0.0f };
                    for (i32 dc = -1; dc <= 1; ++dc)
                    {
                        const i64 last = cell_key(cell.x + dc, cell.y + 1);
                        for (auto it = std::ranges::lower_bound(bodies, cell_key(cell.x + dc, cell.y - 1), { }, &StepBuffers::Body::cell); it != bodies.end() && it->cell <= last; ++it)
                        {
                            if (it->who == me.who || std::abs(it->at.y - me.at.y) > 1)
                                continue; // Themselves, or on a path above or below
                            const glm::vec2 off { me.at.x - it->at.x, me.at.z - it->at.z };
                            if (glm::dot(off, off) >= space * space)
                                continue;
                            const f32 apart = glm::length(off);
                            // Standing in one spot: apart by who they are, each one way.
                            const glm::vec2 way = apart > 0.001f ? off / apart : glm::vec2 { me.who < it->who ? 1.0f : -1.0f, 0.0f };
                            away += (space - apart) / space * (way + static_cast<f32>(kTuning.walking.keep_right.value) * glm::vec2 { -way.y, way.x });
                        }
                    }
                    const f32 length = glm::length(away) * most;
                    if (length <= 0)
                        continue;
                    const auto* member = r.try_get<Member>(me.who);
                    const bool ringed = r.get<Errand>(me.who).kind == ErrandKind::Waiting && r.get<Stride>(me.who).route.empty();
                    if ((member != nullptr && r.get<Party>(member->party).huddle > 0) || ringed || r.any_of<Linger, Gesture, Watching>(me.who))
                        continue; // Standing still, in the others' way
                    // Only aside, never back against where they face nor turning them: as much as their walk allows.
                    const Stride& stride = r.get<Stride>(me.who);
                    if (stride.from == stride.to)
                        continue;
                    const f32 facing = r.get<Pose>(me.who).heading.value;
                    const glm::vec2 side { math::cos(facing), -math::sin(facing) };
                    const f32 room = std::min(most, kTuning.walking.swerve * (r.all_of<Mood>(me.who) ? gait_pace(stride.speed, r.get<Mood>(me.who).energy, stride.gait) : stride.speed).value * dt);
                    steps[i] = side * std::clamp(glm::dot(away / glm::length(away), side) * std::min(length, most), -room, room);
                }
            });
            share(workers, bodies.size(), [&](usize begin, usize end) {
                for (usize i = begin; i < end; ++i)
                {
                    if (steps[i] == glm::vec2 { 0.0f })
                        continue;
                    // The lanes move with them, so the step lasts, but never off the path.
                    auto& stride = r.get<Stride>(bodies[i].who);
                    stride.lane_from = glm::clamp(stride.lane_from + steps[i], -kLaneReach, kLaneReach);
                    stride.lane_to = glm::clamp(stride.lane_to + steps[i], -kLaneReach, kLaneReach);
                    place(paths, stride, r.get<Pose>(bodies[i].who));
                }
            });
        }

        // 10. Those walking, and staff, face the way they moved.
        for (const auto [e, stride, pose] : r.view<const Stride, Pose>().each())
        {
            const auto* errand = r.try_get<Errand>(e);
            if (errand != nullptr ? errand->kind == ErrandKind::Wandering || errand->kind == ErrandKind::Heading || errand->kind == ErrandKind::Following || errand->kind == ErrandKind::Waiting || errand->kind == ErrandKind::Queueing : r.all_of<Staff>(e))
                face_moved(pose, dt);
        }

        phase.emplace("Arrivals");
        // 11. Arrivals, in entity order. A leader's followers arrive with them.
        // Whether `guest` bought something at stall `at`, from their own cash: a party pays together only for rides.
        enum class Came : u8
        {
            ByChoice,
            WithParty,
        };
        const auto buy = [&](entt::entity guest, entt::entity at, const Shop& shop, Came came) {
            const bool chose = came == Came::ByChoice;
            auto& attraction = r.get<Attraction>(at);
            auto& wallet = r.get<Wallet>(guest);
            auto& mood = r.get<Mood>(guest);
            auto& needs = r.get<Needs>(guest);
            f32* need = shop.product == Product::Drink ? &needs.thirst.value : shop.product == Product::Food ? &needs.hunger.value : shop.product == Product::Toilet ? &needs.bladder.value : shop.product == Product::FirstAid ? &mood.nausea.value : nullptr;
            const bool umbrella = shop.product == Product::Umbrella;
            const bool meal = shop.product == Product::Food || shop.product == Product::Drink;
            const bool souvenir = shop.product == Product::Souvenir;
            // Where maps are sold, a party with none buys one, whatever else it came for.
            if (const auto map = std::ranges::find(shop.menu, Product::Map, &Ware::product); map != shop.menu.end() && attraction.open && !party_map(r, guest) && wallet.cash.value >= map->price.value && pay(r, guest, map->price, &Wallet::spent_souvenirs, park::LedgerLine::ShopSales))
            {
                r.emplace<ParkMap>(guest);
                attraction.income.value += map->price.value;
                ++attraction.customers;
                if (auto* opinion = r.try_get<Opinion>(at))
                    took(*opinion);
                if (auto* sales = r.ctx().find<Sales>())
                    sales->sold.push_back({ at, static_cast<usize>(map - shop.menu.begin()) });
                r.ctx().emplace<Supplies>().paid[std::to_underlying(park::LedgerLine::ShopStock)].value += map->cost.value;
                if (!umbrella || !weather.rain || r.all_of<Umbrella>(guest))
                    return true;
            }
            // One who came for a souvenir buys one; the rest of the party weigh what is on offer against buying
            // nothing.
            if (souvenir && !chose && !random::chance(r.get<Dice>(guest).state, souvenir_chance(souvenir_keenness_of(guest), std::max<usize>(static_cast<usize>(std::ranges::count(shop.menu, Product::Souvenir, &Ware::product)), 1), std::max<usize>(shop.menu.size(), 1)).value))
                return false;
            if (meal && munching(r, guest))
            {
                think(r, guest, ThoughtKind::HaventFinished, at, now);
                return false;
            }
            const bool cools = shop.serve == Serve::Cold && mood.heat.value >= kTuning.needs.want.value;
            if (!chose && !cools && !souvenir && (umbrella ? !weather.rain || r.all_of<Umbrella>(guest) : need != nullptr ? *need < kTuning.needs.want.value : wallet.cash.value >= kTuning.facilities.low_cash.value && !wallet.needs_cash))
            {
                // Came along without wanting anything.
                if (meal)
                    think(r, guest, shop.product == Product::Food ? ThoughtKind::NotHungry : ThoughtKind::NotThirsty, at, now);
                else if (umbrella && r.all_of<Umbrella>(guest))
                    think(r, guest, ThoughtKind::AlreadyGot, at, now);
                return false;
            }
            // Food or drink they pick off the menu: one of its kind they can afford at no more than it is worth to
            // them, any of those; a stall with no menu sells one thing at its price. What a thing is worth is its
            // item's for the weather, more in the cold for a hot drink and in the heat for an ice cream; where that
            // is not known, the same for every food or drink.
            const units::Money flat_worth = souvenir ? kSouvenirWorth : shop.product == Product::Food ? kTuning.eating.food_worth : kTuning.eating.drink_worth;
            const auto worth = [&](const Ware& w) { return worth_of(w, flat_worth, weather.temperature.value); };
            usize ware = shop.menu.size();
            units::Money price = attraction.price;
            if ((meal || souvenir) && !shop.menu.empty())
            {
                usize fair = 0, affordable = 0;
                for (const Ware& w : shop.menu)
                    if (w.product == shop.product && w.price.value <= wallet.cash.value)
                        ++affordable, fair += w.price.value <= worth(w).value ? 1 : 0;
                if (fair > 0)
                    for (usize pick = random::below(r.get<Dice>(guest).state, static_cast<u32>(fair)), k = 0; k < shop.menu.size(); ++k)
                    {
                        const Ware& w = shop.menu[k];
                        if (w.product == shop.product && w.price.value <= wallet.cash.value && w.price.value <= worth(w).value && pick-- == 0)
                        {
                            ware = k;
                            price = w.price;
                            break;
                        }
                    }
                else if (affordable > 0 && attraction.open)
                {
                    mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                    think(r, guest, ThoughtKind::NotPaying, at, now);
                    return false;
                }
                else
                    price = std::ranges::min(shop.menu, { }, [](const Ware& w) { return w.price.value; }).price;
            }
            else if ((meal || souvenir) && price.value > flat_worth.value && price.value <= wallet.cash.value && attraction.open)
            {
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                think(r, guest, ThoughtKind::NotPaying, at, now);
                return false;
            }
            else if (shop.product == Product::Toilet && static_cast<f32>(price.value) > static_cast<f32>(kTuning.facilities.toilet_worth.value) * needs.bladder.value && attraction.open)
            {
                // Worth more the more they need it.
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                think(r, guest, ThoughtKind::NotPayingToilet, at, now);
                return false;
            }
            units::Money Wallet::* const on = shop.product == Product::Drink ? &Wallet::spent_drink : shop.product == Product::Food ? &Wallet::spent_food : umbrella || souvenir ? &Wallet::spent_souvenirs : nullptr;
            if (!attraction.open || wallet.cash.value < price.value || !pay(r, guest, price, on, meal ? park::LedgerLine::FoodDrinkSales : park::LedgerLine::ShopSales))
            {
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                if (attraction.open)
                {
                    think(r, guest, ThoughtKind::CantAfford, at, now);
                    wallet.needs_cash = true;
                }
                return false;
            }
            if (meal && price.value <= kTuning.eating.good_value.value * static_cast<f32>((ware < shop.menu.size() ? worth(shop.menu[ware]) : flat_worth).value))
                think(r, guest, ThoughtKind::GoodValue, at, now);
            attraction.income.value += price.value;
            ++attraction.customers;
            if (auto* opinion = r.try_get<Opinion>(at))
            {
                took(*opinion);
                if (shop.product == Product::Toilet || shop.product == Product::FirstAid || shop.product == Product::CashMachine)
                    used(*opinion);
            }
            if (auto* sales = r.ctx().find<Sales>())
                sales->sold.push_back({ at, ware });
            // The park pays for the stock each one sold took, its extras with it.
            if (ware < shop.menu.size())
                r.ctx().emplace<Supplies>().paid[std::to_underlying(meal ? park::LedgerLine::FoodDrinkStock : park::LedgerLine::ShopStock)].value += shop.menu[ware].cost.value;
            if (meal)
            {
                // Eaten or drunk a bite at a time from now on, in the hand: an empty still in it goes in a pocket,
                // or on the path when both are full.
                u8 pocketed = 0;
                if (auto* old = r.try_get<Carried>(guest))
                {
                    if (old->held)
                        free_hand(r, guest, *old, r.get<Stride>(guest).to);
                    pocketed = r.all_of<Carried>(guest) ? old->pocketed : 0;
                }
                r.emplace_or_replace<Carried>(guest, Carried { .stall = at, .ware = static_cast<u8>(ware), .kind = u8 { shop.product == Product::Drink }, .food = shop.product == Product::Food, .bites = kTuning.eating.bites, .fill = { *need / kTuning.eating.bites }, .pocketed = pocketed });
                if (ware < shop.menu.size())
                {
                    // Its extras feed, quench or upset them the more (or, as salt does, leave them thirstier), and
                    // now and then they remark on getting none of them or all.
                    const Ware& w = shop.menu[ware];
                    needs.hunger.value = clamp01(needs.hunger.value - w.topping[0]);
                    needs.thirst.value = clamp01(needs.thirst.value - w.topping[1]);
                    mood.nausea.value = clamp01(mood.nausea.value + w.topping[2]);
                    if (w.extras >= kTuning.eating.toppings_noticed && (w.topped == 0 || w.topped == w.extras) && random::chance(r.get<Dice>(guest).state, kTuning.eating.topping_thought.value))
                    {
                        const bool none = w.topped == 0;
                        mood.happiness.value = clamp01(mood.happiness.value + (none ? -kTuning.needs.treat.value : kTuning.needs.treat.value));
                        think(r, guest, none ? ThoughtKind::StingyToppings : ThoughtKind::MassesOfToppings, at, now);
                    }
                }
            }
            else if (need != nullptr)
                *need = 0;
            else if (umbrella)
                r.emplace_or_replace<Umbrella>(guest);
            else if (souvenir)
                ++r.get_or_emplace<Souvenirs>(guest).bought;
            else
            {
                // As much as they draw, or what their bank has left.
                const i64 drawn = std::clamp(wallet.bank.value, i64 { 0 }, kTuning.facilities.withdraw.value);
                wallet.cash.value += drawn;
                wallet.bank.value -= drawn;
                wallet.withdrawn.value += drawn;
                wallet.needs_cash = false;
            }
            mood.happiness.value = clamp01(mood.happiness.value + kTuning.needs.treat.value);
            // Something cold on a hot day or hot on a cold one pleases the more, and something cold cools.
            if ((shop.serve == Serve::Cold && (weather.temperature.value >= kTuning.weather.hot.value || mood.heat.value >= kTuning.needs.want.value)) || (shop.serve == Serve::Hot && weather.temperature.value < kTuning.weather.cold.value))
                mood.happiness.value = clamp01(mood.happiness.value + kTuning.needs.treat.value);
            if (shop.serve == Serve::Cold)
                mood.heat.value = 0;
            return true;
        };
        for (usize i = 0; i < movers.size(); ++i)
        {
            // 1. Who arrived, and the followers who arrive with them.
            if (arrived[i] == entt::null || !r.valid(arrived[i]))
                continue;
            const entt::entity guest = movers[i];
            std::vector<entt::entity> followers;
            if (const auto* member = r.try_get<Member>(guest))
            {
                for (const entt::entity m : r.get<Party>(member->party).members)
                    if (m != guest && r.get<Errand>(m).kind == ErrandKind::Following)
                        followers.push_back(m);
            }
            auto& errand = r.get<Errand>(guest);
            // 2. Come from a spawn point to the gate: in, paying, or, at a closed gate or short of the fee, back the way
            // they came. With no way back they go home there, as those leaving do.
            if (const auto* outside = r.try_get<Outside>(guest); outside != nullptr && outside->way == Outside::Way::In && r.all_of<ParkGate>(arrived[i]))
            {
                std::vector<entt::entity> party { guest };
                party.append_range(followers);
                const bool shut = r.get<ParkGate>(arrived[i]).closed;
                if (!shut && pay_entry(r, party))
                {
                    for (const entt::entity m : party)
                        r.remove<Outside>(m);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                for (const entt::entity m : party)
                {
                    r.get<Outside>(m).way = Outside::Way::TurnedAway;
                    if (shut) // Not counted in, as those who cannot pay are not
                        --r.ctx().get<Turnstile>().in[std::to_underlying(r.get<Visitor>(m).age)];
                }
                if (auto off = way_off(r, paths, r.get<ParkGate>(arrived[i]).node))
                {
                    errand = { ErrandKind::Heading, off->target, 0 };
                    r.get<Stride>(guest).route = std::move(off->walk);
                    continue;
                }
            }
            // 3. What they came to: a stall, the way out, a pool, a gallery or a ride.
            if (auto* shop = r.try_get<Shop>(arrived[i]))
            {
                errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                // Those who bought stand at the counter a moment, facing the stall, and pay; at a toilet or first
                // aid the longer the more they needed it. The rest of a party waits nearby (step_parties).
                const auto need = [&](entt::entity m) { return r.all_of<Staff>(m) ? 0.0f : shop->product == Product::Toilet ? r.get<Needs>(m).bladder.value : shop->product == Product::FirstAid ? r.get<Mood>(m).nausea.value : 0.0f; };
                const auto served = [&](entt::entity m, f32 needed) {
                    const units::Seconds turn { std::max(kTuning.facilities.served.value, needed * kTuning.facilities.relief.value) };
                    r.get<Errand>(m) = { .kind = ErrandKind::Buying, .target = arrived[i], .rest = ticks(turn.value), .turn = turn };
                    auto& stride = r.get<Stride>(m);
                    const NodeId at = *r.get<Attraction>(arrived[i]).entrance;
                    stride.route.clear();
                    stride.from = at;
                    stride.to = at;
                    stride.progress.value = 1;
                    stride.lane_from = stride.lane_to = counter_lane(shop->counter, m);
                    auto& pose = r.get<Pose>(m);
                    if (glm::length(shop->counter) > 0)
                        pose.heading.value = math::atan2(shop->counter.x, shop->counter.y);
                    place(paths, stride, pose);
                };
                // An inspector only stands at the counter a while; they judged its prices on the way.
                // Each who goes away with nothing makes the stall less popular.
                auto* opinion = r.try_get<Opinion>(arrived[i]);
                if (const f32 needed = need(guest); r.all_of<Staff>(guest) || buy(guest, arrived[i], *shop, r.all_of<Member>(guest) ? Came::WithParty : Came::ByChoice))
                    served(guest, needed);
                else if (opinion != nullptr)
                    turned_away(*opinion);
                for (const entt::entity m : followers)
                    if (const f32 needed = need(m); buy(m, arrived[i], *shop, Came::WithParty))
                        served(m, needed);
                    else if (opinion != nullptr)
                        turned_away(*opinion);
            }
            else if (r.any_of<ParkGate, GuestSpawn>(arrived[i]))
            {
                if (const auto* member = r.try_get<Member>(guest))
                {
                    // Members not walking out with them (busy, or just back from a fall) stay on alone.
                    for (const entt::entity m : r.get<Party>(member->party).members)
                        if (m != guest && !std::ranges::contains(followers, m))
                            r.remove<Member>(m);
                    r.destroy(member->party);
                }
                for (const entt::entity m : followers)
                    leave(r, m);
                leave(r, guest);
            }
            else if (r.all_of<PoolDoor>(arrived[i]))
            {
                // Each pays at the door and goes in to change, at no more than the complex is worth to them, its
                // slides too; those of the party who would rather not wait (step_parties).
                const entt::entity pool = r.get<PoolDoor>(arrived[i]).pool;
                const auto slides = static_cast<usize>(std::ranges::count_if(r.view<const Trains>(), [&](entt::entity e) { return pool_ride_pool(world, e) == pool; }));
                // And lazy rivers with a station joined to it.
                const auto rivers = static_cast<usize>(std::ranges::count_if(r.view<const River>(), [&](entt::entity e) { return std::ranges::any_of(r.get<River>(e).stations, [&](const River::Station& s) { return s.pool == pool; }); }));
                const auto* swim_pool = r.valid(pool) ? r.try_get<SwimPool>(pool) : nullptr;
                const i64 worth = swim_pool != nullptr ? rct3::park::pools::pool_worth(swim_pool->tally, slides, rivers, swim_pool->dirt.value) : 0;
                const auto swim = [&](entt::entity g) {
                    auto& attraction = r.get<Attraction>(arrived[i]);
                    const bool inspector = r.all_of<Staff>(g);
                    // Those who set out for it together may find it full.
                    if (pool_full(r, pool, Counting::InIt))
                    {
                        r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        return;
                    }
                    const units::Money price = ride_price(r, attraction);
                    if (attraction.open && !inspector && price.value > worth && price.value <= r.get<Wallet>(g).cash.value)
                    {
                        auto& happiness = r.get<Mood>(g).happiness.value;
                        happiness = clamp01(happiness - kTuning.needs.treat.value);
                        think(r, g, ThoughtKind::NotPaying, arrived[i], now);
                        r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        return;
                    }
                    if (!attraction.open || (!inspector && !pay(r, g, price, &Wallet::spent_rides, park::LedgerLine::PoolTickets)))
                    {
                        if (attraction.open)
                        {
                            think(r, g, ThoughtKind::CantAfford, arrived[i], now);
                            r.get<Wallet>(g).needs_cash = true;
                        }
                        r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        return;
                    }
                    if (!inspector)
                    {
                        attraction.income.value += price.value;
                        ++attraction.customers;
                    }
                    r.get<Errand>(g) = { .kind = ErrandKind::Swimming, .target = arrived[i] };
                    r.emplace_or_replace<Swimmer>(g, Swimmer { .changing = kTuning.pools.changing, .left = kTuning.pools.stay });
                };
                swim(guest);
                for (const entt::entity m : followers)
                    if (r.get<Needs>(m).swim.value >= kTuning.needs.want.value / 2 && random::chance(r.get<Dice>(m).state, kTuning.walking.join_chance.value))
                        swim(m);
            }
            else if (const auto* gallery = r.try_get<Gallery>(arrived[i]))
            {
                // Each pays at the window, at no more than the animals are worth to them, and watches a while there,
                // facing the enclosure; those finding every window taken go on (step_parties).
                // shortcut: watchers stand at the window from the path, not inside on the gallery's walkway; upgrade
                // when the galleries' walkways are read.
                const auto watch = [&](entt::entity g) {
                    auto& attraction = r.get<Attraction>(arrived[i]);
                    const bool inspector = r.all_of<Staff>(g);
                    r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    if (!attraction.open || watching(r, arrived[i]) >= gallery->windows)
                        return;
                    const units::Money price = ride_price(r, attraction);
                    if (!inspector && price.value > gallery_worth(*gallery).value && price.value <= r.get<Wallet>(g).cash.value)
                    {
                        auto& happiness = r.get<Mood>(g).happiness.value;
                        happiness = clamp01(happiness - kTuning.needs.treat.value);
                        think(r, g, ThoughtKind::NotPaying, arrived[i], now);
                        return;
                    }
                    if (!inspector && !pay(r, g, price, &Wallet::spent_rides, park::LedgerLine::ViewingGalleryTickets))
                    {
                        think(r, g, ThoughtKind::CantAfford, arrived[i], now);
                        r.get<Wallet>(g).needs_cash = true;
                        return;
                    }
                    if (!inspector)
                    {
                        attraction.income.value += price.value;
                        ++attraction.customers;
                        watch_animals(r, g, arrived[i], now);
                    }
                    const units::Seconds turn = kGalleryRates.watch;
                    r.get<Errand>(g) = { .kind = ErrandKind::Buying, .target = arrived[i], .rest = ticks(turn.value), .turn = turn };
                    auto& stride = r.get<Stride>(g);
                    stride.route.clear();
                    stride.from = stride.to = *attraction.entrance;
                    stride.progress.value = 1;
                    stride.lane_from = stride.lane_to = counter_lane(gallery->window, g);
                    auto& pose = r.get<Pose>(g);
                    pose.heading.value = math::atan2(gallery->window.x, gallery->window.y);
                    place(paths, stride, pose);
                };
                watch(guest);
                for (const entt::entity m : followers)
                    watch(m);
            }
            else if (auto* ride = r.try_get<CycleRide>(arrived[i]))
            {
                // At whichever of its stations they came to; with more than one, off at one of the others, alike
                // (a party all at the same).
                const NodeId at = r.get<Stride>(guest).to;
                usize station = 0;
                while (station < ride->stops.size() && ride->stops[station].entrance != at)
                    ++station;
                station = station < ride->stops.size() ? station + 1 : 0;
                auto& queue = station == 0 ? ride->queue : ride->stops[station - 1].queue;
                const auto& line = station == 0 ? ride->line : ride->stops[station - 1].line;
                std::vector<usize> offs;
                for (usize k = 0; k <= ride->stops.size(); ++k)
                    if (k != station && (k == 0 ? exit_of(r, arrived[i], 0).has_value() : ride->stops[k - 1].exit.has_value()))
                        offs.push_back(k);
                auto off = static_cast<u8>(offs.empty() ? station : offs.size() == 1 ? offs[0] : offs[random::below(r.get<Dice>(guest).state, offs.size())]);
                // Riding across the park: off where their way goes on.
                if (!crossing[i].empty())
                {
                    for (usize k = 0; k <= ride->stops.size(); ++k)
                        if (k != station && exit_of(r, arrived[i], k) == crossing[i].front())
                            off = static_cast<u8>(k);
                    crossing[i].erase(crossing[i].begin());
                    r.emplace_or_replace<Crossing>(guest, Crossing { .ride = arrived[i], .errand = errand, .route = std::move(crossing[i]) });
                }
                else
                    r.remove<Crossing>(guest);
                // A child at a ride not for children (come to it on their way across the park) goes elsewhere, and
                // the party with them.
                if (ride->no_children && age_of(r, guest) == AgeGroup::Child)
                {
                    think(r, guest, ThoughtKind::Barred, arrived[i], now);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                // A full line puts them off: they think so and go elsewhere, and the party with them.
                if (queue.size() >= queue_room(line))
                {
                    think(r, guest, ThoughtKind::QueueTooLong, arrived[i], now);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                // In at the far end of the line, with those of the party who want to come; the rest wait (step_parties).
                // Each stands to the other side of the line's middle from the guest ahead.
                const auto join = [&](entt::entity g) {
                    const f32 ahead = queue.empty() || !r.valid(queue.back()) ? 0 : r.get<Stride>(queue.back()).side.value;
                    const f32 side = side_after(r.get<Dice>(g).state, ahead);
                    queue.push_back(g);
                    r.get<Errand>(g) = { .kind = ErrandKind::Queueing, .target = arrived[i], .station = static_cast<u8>(station), .off = off };
                    auto& stride = r.get<Stride>(g);
                    stride.along.value = line.empty() ? 0 : static_cast<f32>(line.size() - 1);
                    stride.side.value = side;
                };
                join(guest);
                for (const entt::entity m : followers)
                {
                    // The children of a party at a ride not for children are turned away, and wait with the rest.
                    if (ride->no_children && age_of(r, m) == AgeGroup::Child)
                        think(r, m, ThoughtKind::Barred, arrived[i], now);
                    else if (r.get<Mood>(m).nausea.value < kTuning.needs.max_nausea.value && random::chance(r.get<Dice>(m).state, kTuning.walking.join_chance.value))
                        join(m);
                }
            }
        }
    }

    void step_gates(SimWorld& world, const Weather& weather)
    {
        entt::registry& r = world.registry;
        const PathNetwork& paths = world.paths;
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
            std::optional<Destination> goal;
            if (r.get<Outside>(g).way != Outside::Way::In)
                goal = way_off(r, paths, stride.to);
            else
                for (const auto [gate, at_gate] : r.view<const ParkGate>().each())
                    if (auto walk = paths.route(stride.to, at_gate.node))
                    {
                        goal = Destination { .target = gate, .walk = std::move(*walk) };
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
            const u32 ideal = ideal_guests(world);
            // A bigger park draws more till it is full: enough to fill its room in a day's opening, never fewer
            // than a small one's. Once full only the few of a small park still come.
            const f64 fill = guests < ideal ? std::max(1.0, ideal / (kTuning.arrivals.fill.value * kTuning.arrivals.rate.value)) : 1.0;
            arrivals *= fill * drawn(*draw, guests, ideal, fair_entrance_fee(world)) * (1 + draw->advertised);
        }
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
                r.emplace<Dice>(gates.front(), dice_for(world, gates.front()));
            auto& dice = r.get<Dice>(gates.front()).state;
            if (!random::chance(dice, arrivals * dt) || open.empty())
                return;
            const auto spawns = sorted(r.view<const GuestSpawn>());
            std::optional<PathNetwork::NearestRoute> walk;
            NodeId from { };
            for (usize k = 0, first = spawns.empty() ? 0 : random::below(dice, spawns.size()); k < spawns.size() && !walk; ++k)
            {
                from = r.get<GuestSpawn>(spawns[(first + k) % spawns.size()]).node;
                walk = paths.route_nearest(from, entries);
            }
            const entt::entity gate = open[walk ? walk->target : random::below(dice, open.size())];
            const NodeId entry = r.get<ParkGate>(gate).node;
            const std::vector<entt::entity> party = admit_party(world, dice, walk ? from : entry);
            // A party a campaign drew may come with its coupons, one each.
            // shortcut: those with a ride's coupon choose rides as anyone does, so some never use it; send them to
            // it first if players notice coupons going unused.
            if (const auto* draw = r.ctx().find<Draw>(); draw != nullptr && draw->advertised > 0)
            {
                const f64 drawn_by = random::unit(dice) * (1 + draw->advertised) - 1; // Below nought: the park's own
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
            if (pay_entry(r, party))
                return;
            if (const auto* member = r.try_get<Member>(party.front()))
                r.destroy(member->party);
            for (const entt::entity m : party)
                r.destroy(m);
        }
    }

    Gait pick_gait(AgeGroup age, const Mood& mood, const Needs& needs, random::RandomState& dice)
    {
        const auto& gaits = kTuning.gaits;
        if (mood.nausea.value >= kTuning.sickness.sick.value)
            return Gait::Queasy;
        if (needs.bladder.value >= gaits.bursting.value)
            return Gait::Bursting;
        if (mood.energy.value < gaits.weary.value)
            return Gait::Weary;
        return random::chance(dice, gaits.run[std::to_underlying(age)].value * mood.energy.value) ? Gait::Run : Gait::Walk;
    }

    units::Pace gait_pace(units::Pace walk, units::Share energy, Gait gait)
    {
        const auto& gaits = kTuning.gaits;
        const f64 by_gait = gait == Gait::Run ? gaits.run_pace.value : gait == Gait::Weary ? gaits.weary_pace.value : gait == Gait::Queasy ? gaits.queasy_pace.value : gait == Gait::Bursting ? gaits.bursting_pace.value : 1.0;
        const f64 by_energy = gaits.drained.value + (gaits.fresh.value - gaits.drained.value) * std::clamp(energy.value, 0.0f, 1.0f);
        return { static_cast<f32>(walk.value * by_energy * by_gait) };
    }

    f64 arrivals_per_second(const Weather& weather)
    {
        f64 rate = kTuning.arrivals.rate.value * (weather.storm ? kTuning.arrivals.storm.value : weather.rain ? kTuning.arrivals.rain.value : 1);
        if (weather.temperature.value < kTuning.weather.cold.value)
            rate *= kTuning.arrivals.cold.value;
        else if (weather.sunny && !weather.rain)
            rate *= kTuning.arrivals.sunny.value;
        return rate;
    }

    u32 ideal_guests(const SimWorld& world)
    {
        const entt::registry& r = world.registry;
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

    units::Money fair_entrance_fee(const SimWorld& world)
    {
        const entt::registry& r = world.registry;
        i64 over = 0;
        for (const auto [e, ride, at] : r.view<const CycleRide, const Attraction>().each())
        {
            if (!at.open)
                continue;
            over += std::max<i64>(0, ride_worth(ride).value - ride_price(r, at).value);
        }
        return { std::llround(static_cast<f64>(over) * kTuning.arrivals.fair_fee.value) };
    }

    f64 drawn(const Draw& draw, u32 guests, u32 ideal, units::Money fair_fee)
    {
        // Against the plain rate: an unknown park's share, rising in step with the rating to all of it at the plain
        // rating and on past it, up to the famous rating.
        const tuning::Arrivals& a = kTuning.arrivals;
        const f32 known = std::clamp(draw.rating.value_or(a.plain_rating.value), a.unknown_rating.value, a.famous_rating.value) - a.unknown_rating.value;
        f64 rate = a.unknown_draw.value + (1 - a.unknown_draw.value) * known / (a.plain_rating.value - a.unknown_rating.value);
        if (guests >= ideal)
            rate *= kTuning.arrivals.crowded.value;
        if (draw.entrance_fee > fair_fee)
            rate *= kTuning.arrivals.overpriced.value;
        if (draw.entrance_fee > fair_fee + fair_fee)
            rate *= kTuning.arrivals.overpriced.value;
        return rate;
    }

    void start_walking(SimWorld& world, entt::entity guest, NodeId at)
    {
        auto& r = world.registry;
        // A guest who already stands somewhere keeps to where they stand on the tile.
        glm::vec2 lane { 0.0f };
        if (const auto* pose = r.try_get<Pose>(guest))
        {
            const glm::vec3 off = pose->position - world.paths.centre(at);
            lane = glm::clamp(glm::vec2(off.x, off.z), -kLaneReach, kLaneReach);
        }
        r.emplace_or_replace<Errand>(guest);
        const auto* visitor = r.try_get<Visitor>(guest);
        const f32 speed = visitor != nullptr ? kTuning.walking.speed[std::to_underlying(visitor->age)].value : Stride { }.speed.value;
        r.emplace_or_replace<Stride>(guest, Stride { .from = at, .to = at, .progress = { 1 }, .speed = { speed }, .lane_from = lane, .lane_to = lane });
        r.emplace_or_replace<Dice>(guest, dice_for(world, guest));
        auto& pose = r.get_or_emplace<Pose>(guest);
        place(world.paths, r.get<Stride>(guest), pose);
        pose.was = pose.position;
        pose.was_heading.value = pose.heading.value;
    }

    std::vector<entt::entity> admit_party(SimWorld& world, random::RandomState& dice, NodeId at)
    {
        entt::registry& r = world.registry;
        const auto weights = party_weights(world, is_night(time_of_day(r)));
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
        return admit_guests(world, dice, at, who, band);
    }

    std::vector<entt::entity> admit_guests(SimWorld& world, random::RandomState& dice, NodeId at, std::span<const Newcomer> who, const tuning::TasteBand& band)
    {
        entt::registry& r = world.registry;
        const PathNetwork& paths = world.paths;
        std::vector<entt::entity> members;
        for (const auto [age, is_female] : who)
        {
            const entt::entity guest = members.emplace_back(r.create());
            r.emplace<Visitor>(guest, age, is_female, std::string { }, world.tick);
            r.emplace<Pose>(guest, paths.centre(at), 0.0f);
            // Some come wishing for a swim already, however much they like pools, and some needing the toilet.
            const auto liking = std::clamp(static_cast<f32>(random::unit(dice)), kTuning.pools.least_liking.value, kTuning.pools.most_liking.value);
            const auto swim = static_cast<f32>(random::unit(dice)) * kTuning.pools.arrival_wish.value;
            r.emplace<Needs>(guest, Needs { .bladder = { static_cast<f32>(random::unit(dice)) * kTuning.arrivals.bladder.value }, .swim = { swim } });
            f64 stomach = random::unit(dice);
            usize level = 0;
            for (; level + 1 < kTuning.arrivals.stomachs.size() && stomach >= kTuning.arrivals.stomachs[level].value; ++level)
                stomach -= kTuning.arrivals.stomachs[level].value;
            r.emplace<Mood>(guest, Mood { .happiness = kTuning.arrivals.mood, .energy = { 1 }, .tolerance = { kTuning.sickness.tolerance_per_saved_level.value * static_cast<f32>(level + 1) } });
            const auto spread = [&] { return static_cast<f32>(random::between(dice, -1.0, 1.0)) * kTuning.parties.taste_spread.value; };
            const f32 least = std::clamp(band.least.value + spread(), 0.0f, 1.0f);
            r.emplace<Taste>(guest, least, std::clamp(band.most.value + spread(), least, 1.0f), liking);
            // Around the park's averages, each on its own.
            const auto* draw = r.ctx().find<Draw>();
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
