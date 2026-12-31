// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/import_people.hpp"

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/guests.hpp"
#include "simulation/park/state.hpp"
#include "simulation/parties.hpp"
#include "simulation/ride_events.hpp"
#include "simulation/rides.hpp"
#include "simulation/souvenirs.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>

namespace rct3::simulation
{

    namespace
    {
        AgeGroup age_group(save::model::PersonType type)
        {
            switch (type)
            {
                case save::model::PersonType::Child:
                    return AgeGroup::Child;
                case save::model::PersonType::Teen:
                    return AgeGroup::Teen;
                default:
                    return AgeGroup::Adult;
            }
        }

        // The original keeps how full a guest is; we keep how much they need.
        f32 need(f32 fullness)
        {
            return std::clamp(1.0f - fullness, 0.0f, 1.0f);
        }
    } // namespace

    std::vector<entt::entity> import_guests(SimWorld* world, const save::model::PeopleModel* people)
    {
        entt::registry& r = world->registry;
        std::vector<entt::entity> out(people->guests.size(), entt::null);
        for (usize i = 0; i < people->guests.size(); ++i)
        {
            const save::model::Guest& g = people->guests[i];
            if (!g.in_park)
                continue;
            const save::model::Person& p = g.person;
            const entt::entity e = r.create();
            out[i] = e;
            // The saved stay goes up by one every 4 s of park time (measured from the original's saves, see #624); it
            // reaches back before the park's first tick.
            constexpr f32 kSavedStaySeconds = 4;
            const auto stayed = static_cast<i64>(static_cast<f32>(std::max(g.counters.minutes_in_park, 0)) * kSavedStaySeconds / kTickSeconds);
            r.emplace<Visitor>(e, Visitor { .age = age_group(p.type), .female = p.sub_type == std::to_underlying(save::model::Sex::Female), .name = p.name, .arrived = static_cast<i64>(world->tick) - stayed, .avatar = g.is_avatar, .leaving = g.wants_leave_park || g.leaving_due_to_closed_park });
            const glm::vec3 at { p.position.x, p.position.y, p.position.z };
            r.emplace<Pose>(e, at, units::Radians { -p.heading.value }, at, units::Radians { -p.heading.value }); // The original turns the other way
            r.emplace<Needs>(e, need(g.needs.food), need(g.needs.drink), std::clamp(g.needs.toilet, 0.0f, 1.0f));
            r.emplace<Mood>(e, g.mood_now.happiness, g.mood_now.energy, g.mood_now.nausea, kTuning.sickness.tolerance_per_saved_level.value * static_cast<f32>(std::to_underlying(g.nausea_tolerance) + 1), g.wetness, units::Share { }, std::clamp(g.mood_now.sunburn.value_or(0), 0.0f, 1.0f));
            const save::model::Cash& c = g.cash;
            if (g.favourite_ride)
                r.emplace<Favourite>(e, Favourite { .ride = entt::null, .saved = g.favourite_ride.id, .score = g.favourite_ride_rating });
            r.emplace<Wallet>(e, Wallet { .cash = { c.current }, .bank = { c.bank }, .withdrawn = { c.withdrawn }, .spent = { c.total_spent }, .spent_entry = { c.spent_park_entry }, .spent_rides = { c.spent_rides }, .spent_food = { c.spent_food }, .spent_drink = { c.spent_drink }, .spent_souvenirs = { c.spent_souvenirs }, .needs_cash = g.needs_cash, .generosity = g.price_modifier.value_or(1) });
            if (g.counters.souvenirs > 0)
                r.emplace<Souvenirs>(e, Souvenirs { .bought = static_cast<u8>(std::min(g.counters.souvenirs, i32 { 255 })) });
            if (g.ride_preference.max > g.ride_preference.min || g.pool_preference)
            {
                Taste taste;
                // Saved on the rides' rating scale, about 0 to 10.
                if (g.ride_preference.max > g.ride_preference.min)
                    taste = { g.ride_preference.min / 10, g.ride_preference.max / 10 };
                taste.pools.value = std::clamp(g.pool_preference.value_or(taste.pools.value), 0.0f, 1.0f);
                r.emplace<Taste>(e, taste);
            }
        }
        return out;
    }

    usize import_parties(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests)
    {
        entt::registry& r = world->registry;
        std::unordered_map<save::model::PeopleObjectId, entt::entity> by_id;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
            if (guests[i] != entt::null)
                by_id.emplace(people->guests[i].person.id, guests[i]);
        usize made = 0;
        for (const save::model::GuestGroup& group : people->groups)
        {
            Party party;
            for (const save::model::PeopleRef ref : group.members)
            {
                const auto found = by_id.find(ref.id);
                if (ref && found != by_id.end() && r.all_of<Errand>(found->second) && !r.all_of<Member>(found->second) && !std::ranges::contains(party.members, found->second))
                    party.members.push_back(found->second);
            }
            if (party.members.size() < 2)
                continue;
            const auto leader = by_id.find(group.leader.id);
            party.leader = leader != by_id.end() && std::ranges::contains(party.members, leader->second) ? leader->second : party.members.front();
            const entt::entity e = r.create();
            for (const entt::entity m : party.members)
            {
                r.emplace<Member>(m, e);
                if (auto& errand = r.get<Errand>(m); m != party.leader && errand.kind == ErrandKind::Wandering)
                    errand = { ErrandKind::Following, entt::null, 0 };
            }
            r.emplace<Party>(e, std::move(party));
            ++made;
        }
        return made;
    }

    usize keep_saved_errands(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests)
    {
        entt::registry& r = world->registry;
        usize waited = 0;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
        {
            auto* errand = guests[i] == entt::null ? nullptr : r.try_get<Errand>(guests[i]);
            if (errand == nullptr)
                continue;
            const save::model::Guest& g = people->guests[i];
            if (errand->kind == ErrandKind::Queueing)
            {
                errand->queued = g.queued;
                waited += g.queued.value > 0 ? 1 : 0;
            }
            const auto* cycle = errand->kind == ErrandKind::Riding || errand->kind == ErrandKind::Queueing ? r.try_get<CycleRide>(errand->target) : nullptr;
            if (cycle == nullptr)
                continue;
            // Where they get off: at the station the park kept for a rider, else at the end of their trip's next leg
            // when it is on this ride, as the park keeps it for a transport ride's riders and those queueing for it.
            std::optional<i32> off = errand->kind == ErrandKind::Riding ? g.get_off_at.transform([](u8 s) { return i32 { s }; }) : std::nullopt;
            if (const auto& legs = g.person.transport_way_points; !off && !legs.empty() && legs.back().target.id == r.get<Attraction>(errand->target).saved)
                off = legs.back().exit_index;
            // The first station is the ride's own; the others its stops, each knowing its saved place.
            if (off == 0)
                errand->off = 0;
            else if (const auto stop = off > 0 ? std::ranges::find(cycle->stops, std::optional(static_cast<usize>(*off)), &Stop::saved) : cycle->stops.end(); stop != cycle->stops.end())
                errand->off = static_cast<u8>(stop - cycle->stops.begin() + 1);
        }
        return waited;
    }

    usize keep_saved_thoughts(SimWorld* world, const save::model::PeopleModel* people, std::span<const entt::entity> guests, f32 clock_now)
    {
        entt::registry& r = world->registry;
        std::unordered_map<u64, entt::entity> subjects;
        for (const auto [e, attraction] : r.view<const Attraction>().each())
            if (attraction.saved != 0)
                subjects.emplace(attraction.saved, e);
        for (const auto [e, event] : r.view<const RideEvent>().each())
            subjects.emplace(event.object, e);
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
        usize kept = 0;
        for (usize i = 0; i < people->guests.size() && i < guests.size(); ++i)
        {
            if (guests[i] == entt::null)
                continue;
            Thoughts thoughts;
            for (const save::model::Thought& t : people->guests[i].person.thoughts)
            {
                if (t.empty() || !t.time)
                    continue;
                const auto about = subjects.find(t.about.id);
                const f32 ago = std::max(0.0f, clock_now - *t.time) / park::kCalendarUnitsPerHour * kSecondsPerHour;
                thoughts.recent.push_back({ .kind = static_cast<ThoughtKind>(t.id), .about = about != subjects.end() ? about->second : entt::null, .time = { now - ago }, .variant = static_cast<u32>(t.variant) });
            }
            // Newest first, as thought; `had` stays at none, so the park's lists do not take them in again as new.
            std::ranges::stable_sort(thoughts.recent, std::ranges::greater { }, [](const Thought& t) { return t.time.value; });
            if (thoughts.recent.size() > kTuning.thoughts.kept)
                thoughts.recent.resize(kTuning.thoughts.kept);
            kept += thoughts.recent.size();
            if (!thoughts.recent.empty())
                r.emplace_or_replace<Thoughts>(guests[i], std::move(thoughts));
        }
        return kept;
    }

} // namespace rct3::simulation
