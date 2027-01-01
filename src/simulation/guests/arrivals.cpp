// SPDX-License-Identifier: GPL-3.0-or-later
//
// Step 11 of a tick of the guests: arriving where they headed.
#include "core/types.hpp"
#include "math/portable.hpp"
#include "simulation/balloons.hpp"
#include "simulation/components.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/guests/steps.hpp"
#include "simulation/opinion.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/souvenirs.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace rct3::simulation::guests
{
    namespace
    {
        /// How many guests a ride's queue `line` holds; no limit for a ride guests walk straight into.
        usize queue_room(const std::vector<NodeId>* line)
        {
            if (line->empty())
                return std::numeric_limits<usize>::max();
            // Up to the middle of the line's far tile.
            return static_cast<usize>(static_cast<f32>(line->size() - 1) / kTuning.queues.spacing.value) + 1;
        }

        /// The guest goes home: they stop needing, feeling and walking, and leave their party.
        void leave(entt::registry* r, entt::entity guest)
        {
            // Those turned away at the gate never came in.
            if (const auto* outside = r->try_get<Outside>(guest); outside == nullptr || outside->way != Outside::Way::TurnedAway)
                ++r->ctx().emplace<Turnstile>().out[static_cast<usize>(age_of(r, guest))];
            r->remove<Needs, Mood, Wallet, Errand, Stride, Dice, Member, Linger, Gesture, Glance, Watching, Carried, RideWalk, Crossing, Swimmer, PoolRoute, Outside>(guest);
            r->emplace<Left>(guest);
        }

        /// How a guest came to a stall: for something there, or along with their party.
        enum class Came : u8
        {
            ByChoice,
            WithParty,
        };

        /// Whether `guest` bought something at stall `at`, from their own cash: a party pays together only for rides.
        bool buy(entt::registry* registry, entt::entity guest, entt::entity at, const Shop* shop, Came came, Weather weather, f32 now)
        {
            entt::registry& r = *registry;
            const bool chose = came == Came::ByChoice;
            auto& attraction = r.get<Attraction>(at);
            auto& wallet = r.get<Wallet>(guest);
            auto& mood = r.get<Mood>(guest);
            auto& needs = r.get<Needs>(guest);
            f32* need = shop->product == Product::Drink ? &needs.thirst.value : shop->product == Product::Food ? &needs.hunger.value : shop->product == Product::Toilet ? &needs.bladder.value : shop->product == Product::FirstAid ? &mood.nausea.value : nullptr;
            const bool umbrella = shop->product == Product::Umbrella;
            const bool meal = shop->product == Product::Food || shop->product == Product::Drink;
            const bool souvenir = shop->product == Product::Souvenir;
            const bool cream = shop->product == Product::SunCream;
            // Where maps are sold, a party with none buys one, whatever else it came for.
            if (const auto map = std::ranges::find(shop->menu, Product::Map, &Ware::product); map != shop->menu.end() && attraction.open && !party_map(&r, guest) && wallet.cash.value >= map->price.value && pay(&r, guest, map->price, &Wallet::spent_souvenirs, park::LedgerLine::ShopSales))
            {
                r.emplace<ParkMap>(guest);
                attraction.income.value += map->price.value;
                ++attraction.customers;
                if (auto* opinion = r.try_get<Opinion>(at))
                    took(&*opinion);
                if (auto* sales = r.ctx().find<Sales>())
                    sales->sold.push_back({ at, static_cast<usize>(map - shop->menu.begin()) });
                r.ctx().emplace<Supplies>().paid[std::to_underlying(park::LedgerLine::ShopStock)].value += map->cost.value;
                if (!umbrella || !weather.rain || r.all_of<Umbrella>(guest))
                    return true;
            }
            // One who came for a souvenir buys one; the rest of the party weigh what is on offer against buying
            // nothing.
            if (souvenir && !chose && !random::chance(&r.get<Dice>(guest).state, souvenir_chance(souvenir_keenness_of(&r, guest), std::max<usize>(static_cast<usize>(std::ranges::count(shop->menu, Product::Souvenir, &Ware::product)), 1), std::max<usize>(shop->menu.size(), 1)).value))
                return false;
            if (meal && munching(&r, guest))
            {
                think(&r, guest, ThoughtKind::HaventFinished, at, now);
                return false;
            }
            const bool cools = shop->serve == Serve::Cold && mood.heat.value >= kTuning.needs.want.value;
            if (!chose && !cools && !souvenir && (umbrella ? !weather.rain || r.all_of<Umbrella>(guest) : cream ? mood.sunburn.value < kTuning.needs.want.value || r.all_of<SunCream>(guest) : need != nullptr ? *need < kTuning.needs.want.value : wallet.cash.value >= kTuning.facilities.low_cash.value && !wallet.needs_cash))
            {
                // Came along without wanting anything.
                if (meal)
                    think(&r, guest, shop->product == Product::Food ? ThoughtKind::NotHungry : ThoughtKind::NotThirsty, at, now);
                else if ((umbrella && r.all_of<Umbrella>(guest)) || (cream && r.all_of<SunCream>(guest)))
                    think(&r, guest, ThoughtKind::AlreadyGot, at, now);
                return false;
            }
            // Food or drink they pick off the menu: one of its kind they can afford at no more than it is worth to
            // them, any of those; a stall with no menu sells one thing at its price. What a thing is worth is its
            // item's for the weather, more in the cold for a hot drink and in the heat for an ice cream; where that
            // is not known, the same for every food or drink.
            const units::Money flat_worth = souvenir || cream ? kSouvenirWorth : shop->product == Product::Food ? kTuning.eating.food_worth : kTuning.eating.drink_worth;
            const auto worth = [&](const Ware& w) { return worth_of(&w, flat_worth, weather.temperature.value); };
            usize ware = shop->menu.size();
            units::Money price = attraction.price;
            if ((meal || souvenir || cream) && !shop->menu.empty())
            {
                usize fair = 0, affordable = 0;
                for (const Ware& w : shop->menu)
                    if (w.product == shop->product && w.price.value <= wallet.cash.value)
                        ++affordable, fair += w.price.value <= worth(w).value ? 1 : 0;
                if (fair > 0)
                    for (usize pick = random::below(&r.get<Dice>(guest).state, static_cast<u32>(fair)), k = 0; k < shop->menu.size(); ++k)
                    {
                        const Ware& w = shop->menu[k];
                        if (w.product == shop->product && w.price.value <= wallet.cash.value && w.price.value <= worth(w).value && pick-- == 0)
                        {
                            ware = k;
                            price = w.price;
                            break;
                        }
                    }
                else if (affordable > 0 && attraction.open)
                {
                    mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                    think(&r, guest, ThoughtKind::NotPaying, at, now);
                    return false;
                }
                else
                    price = std::ranges::min(shop->menu, { }, [](const Ware& w) { return w.price.value; }).price;
            }
            else if ((meal || souvenir || cream) && price.value > flat_worth.value && price.value <= wallet.cash.value && attraction.open)
            {
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                think(&r, guest, ThoughtKind::NotPaying, at, now);
                return false;
            }
            else if (shop->product == Product::Toilet && static_cast<f32>(price.value) > static_cast<f32>(kTuning.facilities.toilet_worth.value) * needs.bladder.value && attraction.open)
            {
                // Worth more the more they need it.
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                think(&r, guest, ThoughtKind::NotPayingToilet, at, now);
                return false;
            }
            units::Money Wallet::* const on = shop->product == Product::Drink ? &Wallet::spent_drink : shop->product == Product::Food ? &Wallet::spent_food : umbrella || souvenir || cream ? &Wallet::spent_souvenirs : nullptr;
            if (!attraction.open || wallet.cash.value < price.value || !pay(&r, guest, price, on, meal ? park::LedgerLine::FoodDrinkSales : park::LedgerLine::ShopSales))
            {
                mood.happiness.value = clamp01(mood.happiness.value - kTuning.needs.treat.value);
                if (attraction.open)
                {
                    think(&r, guest, ThoughtKind::CantAfford, at, now);
                    wallet.needs_cash = true;
                }
                return false;
            }
            if (meal && price.value <= kTuning.eating.good_value.value * static_cast<f32>((ware < shop->menu.size() ? worth(shop->menu[ware]) : flat_worth).value))
                think(&r, guest, ThoughtKind::GoodValue, at, now);
            attraction.income.value += price.value;
            ++attraction.customers;
            if (auto* opinion = r.try_get<Opinion>(at))
            {
                took(&*opinion);
                if (shop->product == Product::Toilet || shop->product == Product::FirstAid || shop->product == Product::CashMachine)
                    used(&*opinion);
            }
            if (auto* sales = r.ctx().find<Sales>())
                sales->sold.push_back({ at, ware });
            // The park pays for the stock each one sold took, its extras with it.
            if (ware < shop->menu.size())
                r.ctx().emplace<Supplies>().paid[std::to_underlying(meal ? park::LedgerLine::FoodDrinkStock : park::LedgerLine::ShopStock)].value += shop->menu[ware].cost.value;
            if (meal)
            {
                // Eaten or drunk a bite at a time from now on, in the hand: an empty still in it goes in a pocket,
                // or on the path when both are full.
                u8 pocketed = 0;
                if (auto* old = r.try_get<Carried>(guest))
                {
                    if (old->held)
                        free_hand(&r, guest, old, r.get<Stride>(guest).to);
                    pocketed = r.all_of<Carried>(guest) ? old->pocketed : 0;
                }
                // As much off their hunger or thirst as the item's figure says, however much they want it; all of it
                // where that is not known.
                const bool food = shop->product == Product::Food;
                std::optional<std::array<f32, 2>> effects;
                if (ware < shop->menu.size())
                    effects = shop->menu[ware].effects;
                const usize wanted = food ? 0 : 1; // Of the item's effects, the one they buy it for
                f32 amount = *need;
                if (effects)
                    amount = (*effects)[wanted];
                r.emplace_or_replace<Carried>(guest, Carried { .stall = at, .ware = static_cast<u8>(ware), .kind = u8 { shop->product == Product::Drink }, .food = food, .bites = kTuning.eating.bites, .fill = { amount / kTuning.eating.bites }, .pocketed = pocketed });
                // What it does to the other need: a burger makes them thirsty.
                // shortcut: all at once, as its extras do; upgrade when a bite can change both needs.
                if (effects)
                {
                    f32& other = food ? needs.thirst.value : needs.hunger.value;
                    other = clamp01(other - (*effects)[1 - wanted]);
                }
                if (ware < shop->menu.size())
                {
                    // Its extras feed, quench or upset them the more (or, as salt does, leave them thirstier), and
                    // now and then they remark on getting none of them or all.
                    const Ware& w = shop->menu[ware];
                    needs.hunger.value = clamp01(needs.hunger.value - w.topping[0]);
                    needs.thirst.value = clamp01(needs.thirst.value - w.topping[1]);
                    mood.nausea.value = clamp01(mood.nausea.value + w.topping[2]);
                    if (w.extras >= kTuning.eating.toppings_noticed && (w.topped == 0 || w.topped == w.extras) && random::chance(&r.get<Dice>(guest).state, kTuning.eating.topping_thought.value))
                    {
                        const bool none = w.topped == 0;
                        mood.happiness.value = clamp01(mood.happiness.value + (none ? -kTuning.needs.treat.value : kTuning.needs.treat.value));
                        think(&r, guest, none ? ThoughtKind::StingyToppings : ThoughtKind::MassesOfToppings, at, now);
                    }
                }
            }
            else if (need != nullptr)
                *need = 0;
            else if (umbrella)
                r.emplace_or_replace<Umbrella>(guest);
            else if (souvenir)
            {
                ++r.get_or_emplace<Souvenirs>(guest).bought;
                // A balloon they hold on its string, in place of any they had.
                if (ware < shop->menu.size() && shop->menu[ware].balloon)
                    r.emplace_or_replace<Balloon>(guest, Balloon { .symbol = shop->menu[ware].symbol, .colour = shop->menu[ware].colour });
            }
            else if (cream)
                r.emplace_or_replace<SunCream>(guest, SunCream { ware < shop->menu.size() ? shop->menu[ware].spf : 1 });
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
            if ((shop->serve == Serve::Cold && (weather.temperature.value >= kTuning.weather.hot.value || mood.heat.value >= kTuning.needs.want.value)) || (shop->serve == Serve::Hot && weather.temperature.value < kTuning.weather.cold.value))
                mood.happiness.value = clamp01(mood.happiness.value + kTuning.needs.treat.value);
            if (shop->serve == Serve::Cold)
                mood.heat.value = 0;
            return true;
        }
    } // namespace

    void arrive(SimWorld* world, Walked* walked, Weather weather, f32 now)
    {
        entt::registry& r = world->registry;
        const PathNetwork& paths = world->paths;
        const std::vector<entt::entity>& movers = walked->movers;
        const std::vector<entt::entity>& arrived = walked->arrived;
        std::vector<std::vector<NodeId>>& crossing = walked->crossing;
        std::vector<entt::entity> followers; // Of each arrival in turn, its memory kept from one to the next
        for (usize i = 0; i < movers.size(); ++i)
        {
            // 1. Who arrived, and the followers who arrive with them.
            if (arrived[i] == entt::null || !r.valid(arrived[i]))
                continue;
            const entt::entity guest = movers[i];
            followers.clear();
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
                if (!shut && pay_entry(&r, party))
                {
                    for (const entt::entity m : party)
                        r.remove<Outside>(m);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                for (const entt::entity m : party)
                {
                    // A follower already inside (as a park file may hold) stays so.
                    if (auto* out = r.try_get<Outside>(m))
                        out->way = Outside::Way::TurnedAway;
                    if (shut) // Not counted in, as those who cannot pay are not
                        --r.ctx().emplace<Turnstile>().in[std::to_underlying(r.get<Visitor>(m).age)];
                }
                if (auto off = way_off(&r, &paths, r.get<ParkGate>(arrived[i]).node))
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
                // Its places taken by those being served; who finds none free goes without, whatever they need.
                const auto errands = r.view<const Errand>();
                auto taken = std::ranges::count_if(errands, [&](entt::entity g) {
                    const auto& theirs = errands.get<const Errand>(g);
                    return theirs.kind == ErrandKind::Buying && theirs.target == arrived[i];
                });
                const auto place_free = [&](entt::entity m) {
                    if (taken < kTuning.facilities.places)
                        return true;
                    think(&r, m, ThoughtKind::TooBusy, arrived[i], now);
                    return false;
                };
                const auto served = [&](entt::entity m, f32 needed) {
                    ++taken;
                    if (!r.all_of<Staff>(m))
                        r.emplace_or_replace<LastVisit>(m, LastVisit { arrived[i] });
                    const units::Seconds least = shop->product == Product::CashMachine ? kTuning.facilities.withdrawing : kTuning.facilities.served;
                    const units::Seconds turn { std::max(least.value, needed * kTuning.facilities.relief.value) };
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
                    place(&paths, &stride, &pose);
                };
                // An inspector only stands at the counter a while; they judged its prices on the way.
                // Each who could have been served and goes away with nothing makes the stall less popular; those who find
                // it full do not, as measured from saves.
                auto* opinion = r.try_get<Opinion>(arrived[i]);
                const auto serve = [&](entt::entity m, Came came) {
                    const f32 needed = need(m);
                    if (!r.all_of<Staff>(m))
                    {
                        if (!place_free(m))
                            return;
                        if (!buy(&r, m, arrived[i], shop, came, weather, now))
                        {
                            if (opinion != nullptr)
                                turned_away(&*opinion);
                            return;
                        }
                    }
                    served(m, needed);
                };
                serve(guest, r.all_of<Member>(guest) ? Came::WithParty : Came::ByChoice);
                for (const entt::entity m : followers)
                    serve(m, Came::WithParty);
            }
            else if (r.any_of<ParkGate, GuestSpawn>(arrived[i]))
            {
                if (const auto* member = r.try_get<Member>(guest))
                {
                    // Members not walking out with them (busy, or just back from a fall) stay on alone, no longer
                    // waiting for anyone.
                    for (const entt::entity m : r.get<Party>(member->party).members)
                        if (m != guest && !std::ranges::contains(followers, m))
                        {
                            r.remove<Member, Lost>(m);
                            if (auto& theirs = r.get<Errand>(m); theirs.kind == ErrandKind::Waiting)
                                theirs = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        }
                    r.destroy(member->party);
                }
                for (const entt::entity m : followers)
                    leave(&r, m);
                leave(&r, guest);
            }
            else if (r.all_of<PoolDoor>(arrived[i]))
            {
                // Each pays at the door and goes in to change, at no more than the complex is worth to them, its
                // slides too; those of the party who would rather not wait (step_parties).
                const entt::entity pool = r.get<PoolDoor>(arrived[i]).pool;
                const auto slides = static_cast<usize>(std::ranges::count_if(r.view<const Trains>(), [&](entt::entity e) { return pool_ride_pool(&*world, e) == pool; }));
                // And lazy rivers with a station joined to it.
                const auto rivers = static_cast<usize>(std::ranges::count_if(r.view<const River>(), [&](entt::entity e) { return std::ranges::any_of(r.get<River>(e).stations, [&](const River::Station& s) { return s.pool == pool; }); }));
                const auto* swim_pool = r.valid(pool) ? r.try_get<SwimPool>(pool) : nullptr;
                const i64 worth = swim_pool != nullptr ? rct3::park::pools::pool_worth(&swim_pool->tally, slides, rivers, swim_pool->dirt.value) : 0;
                const auto swim = [&](entt::entity g) {
                    auto& attraction = r.get<Attraction>(arrived[i]);
                    const bool inspector = r.all_of<Staff>(g);
                    // Those who set out for it together may find it full.
                    if (pool_full(&r, pool, Counting::InIt))
                    {
                        r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        return;
                    }
                    const units::Money price = ride_price(&r, &attraction);
                    if (attraction.open && !inspector && price.value > worth && price.value <= r.get<Wallet>(g).cash.value)
                    {
                        auto& happiness = r.get<Mood>(g).happiness.value;
                        happiness = clamp01(happiness - kTuning.needs.treat.value);
                        think(&r, g, ThoughtKind::NotPaying, arrived[i], now);
                        r.get<Errand>(g) = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                        return;
                    }
                    if (!attraction.open || (!inspector && !pay(&r, g, price, &Wallet::spent_rides, park::LedgerLine::PoolTickets)))
                    {
                        if (attraction.open)
                        {
                            think(&r, g, ThoughtKind::CantAfford, arrived[i], now);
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
                    if (r.get<Needs>(m).swim.value >= kTuning.needs.want.value / 2 && random::chance(&r.get<Dice>(m).state, kTuning.walking.join_chance.value))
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
                    if (!attraction.open || watching(&r, arrived[i]) >= gallery->windows)
                        return;
                    const units::Money price = ride_price(&r, &attraction);
                    if (!inspector && price.value > gallery_worth(&*gallery).value && price.value <= r.get<Wallet>(g).cash.value)
                    {
                        auto& happiness = r.get<Mood>(g).happiness.value;
                        happiness = clamp01(happiness - kTuning.needs.treat.value);
                        think(&r, g, ThoughtKind::NotPaying, arrived[i], now);
                        return;
                    }
                    if (!inspector && !pay(&r, g, price, &Wallet::spent_rides, park::LedgerLine::ViewingGalleryTickets))
                    {
                        think(&r, g, ThoughtKind::CantAfford, arrived[i], now);
                        r.get<Wallet>(g).needs_cash = true;
                        return;
                    }
                    if (!inspector)
                    {
                        attraction.income.value += price.value;
                        ++attraction.customers;
                        watch_animals(&r, g, arrived[i], now);
                    }
                    else
                        inspect_enclosure(&r, g, arrived[i], now);
                    const units::Seconds turn = kGalleryRates.watch;
                    r.get<Errand>(g) = { .kind = ErrandKind::Buying, .target = arrived[i], .rest = ticks(turn.value), .turn = turn };
                    auto& stride = r.get<Stride>(g);
                    stride.route.clear();
                    stride.from = stride.to = *attraction.entrance;
                    stride.progress.value = 1;
                    stride.lane_from = stride.lane_to = counter_lane(gallery->window, g);
                    auto& pose = r.get<Pose>(g);
                    pose.heading.value = math::atan2(gallery->window.x, gallery->window.y);
                    place(&paths, &stride, &pose);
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
                    if (k != station && (k == 0 ? exit_of(&r, arrived[i], 0).has_value() : ride->stops[k - 1].exit.has_value()))
                        offs.push_back(k);
                auto off = static_cast<u8>(offs.empty() ? station : offs.size() == 1 ? offs[0] : offs[random::below(&r.get<Dice>(guest).state, offs.size())]);
                // Riding across the park: off where their way goes on.
                if (!crossing[i].empty())
                {
                    for (usize k = 0; k <= ride->stops.size(); ++k)
                        if (k != station && exit_of(&r, arrived[i], k) == crossing[i].front())
                            off = static_cast<u8>(k);
                    crossing[i].erase(crossing[i].begin());
                    r.emplace_or_replace<Crossing>(guest, Crossing { .ride = arrived[i], .errand = errand, .route = std::move(crossing[i]) });
                }
                else
                    r.remove<Crossing>(guest);
                // A child at a ride not for children (come to it on their way across the park) goes elsewhere, and
                // the party with them.
                if (ride->no_children && age_of(&r, guest) == AgeGroup::Child)
                {
                    think(&r, guest, ThoughtKind::Barred, arrived[i], now);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                // A full line puts them off: they think so and go elsewhere, and the party with them.
                if (queue.size() >= queue_room(&line))
                {
                    think(&r, guest, ThoughtKind::QueueTooLong, arrived[i], now);
                    errand = { ErrandKind::Wandering, entt::null, ticks(kTuning.needs.idle.value) };
                    continue;
                }
                // In at the far end of the line, with those of the party who want to come; the rest wait (step_parties).
                // Each stands to the other side of the line's middle from the guest ahead.
                const auto join = [&](entt::entity g) {
                    const f32 ahead = queue.empty() || !r.valid(queue.back()) ? 0 : r.get<Stride>(queue.back()).side.value;
                    const f32 side = side_after(&r.get<Dice>(g).state, ahead);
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
                    if (ride->no_children && age_of(&r, m) == AgeGroup::Child)
                        think(&r, m, ThoughtKind::Barred, arrived[i], now);
                    else if (r.get<Mood>(m).nausea.value < kTuning.needs.max_nausea.value && random::chance(&r.get<Dice>(m).state, kTuning.walking.join_chance.value))
                        join(m);
                }
            }
        }
    }

} // namespace rct3::simulation::guests
