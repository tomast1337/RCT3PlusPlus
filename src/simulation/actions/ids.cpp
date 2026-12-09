// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/ids.hpp"

#include <algorithm>

namespace rct3::simulation::actions
{

    std::optional<save::model::Ride&> ride_of(save::model::RideModel* rides, save::model::ObjectId id)
    {
        const auto found = std::ranges::find_if(rides->rides, [&](const save::model::Ride& r) { return r.base.id == id && !r.base.demolished; });
        return found != rides->rides.end() ? std::optional<save::model::Ride&>(*found) : std::nullopt;
    }

    std::optional<save::model::Stall&> stall_of(save::model::RideModel* rides, save::model::ObjectId id)
    {
        const auto found = std::ranges::find_if(rides->stalls, [&](const save::model::Stall& s) { return s.base.id == id && !s.base.demolished; });
        return found != rides->stalls.end() ? std::optional<save::model::Stall&>(*found) : std::nullopt;
    }

    std::optional<save::model::Staff&> staff_of(save::model::PeopleModel* people, save::model::PeopleObjectId id)
    {
        const auto found = std::ranges::find(people->staff, id, [](const save::model::Staff& s) { return s.person.id; });
        return found != people->staff.end() ? std::optional<save::model::Staff&>(*found) : std::nullopt;
    }

    std::optional<save::model::Guest&> guest_of(save::model::PeopleModel* people, save::model::PeopleObjectId id)
    {
        const auto found = std::ranges::find(people->guests, id, [](const save::model::Guest& g) { return g.person.id; });
        return found != people->guests.end() ? std::optional<save::model::Guest&>(*found) : std::nullopt;
    }

    u64 last_object_id(std::span<const save::model::PlacedObject> objects, const save::model::RideModel* rides)
    {
        u64 last = 0;
        for (const save::model::PlacedObject& o : objects)
            if (o.id < save::model::kFirstLookId)
                last = std::max(last, o.id);
        for (const save::model::Ride& r : rides->rides)
            last = std::max(last, r.base.id);
        for (const save::model::Stall& s : rides->stalls)
            last = std::max(last, s.base.id);
        return last;
    }

    u64 new_object_id(const World* world)
    {
        u64 last = last_object_id(world->objects, &world->rides);
        for (const save::model::PathTile& p : world->paths)
            last = std::max(last, p.id);
        return last + 1;
    }

    save::model::PeopleObjectId new_person_id(const save::model::PeopleModel* people)
    {
        save::model::PeopleObjectId next = save::model::PeopleObjectId { 1 } << 32;
        for (const save::model::Guest& g : people->guests)
            next = std::max(next, g.person.id + 1);
        for (const save::model::Staff& s : people->staff)
            next = std::max(next, s.person.id + 1);
        for (const save::model::PartGroup& g : people->part_groups)
            next = std::max(next, g.id + 1);
        return next;
    }

} // namespace rct3::simulation::actions
