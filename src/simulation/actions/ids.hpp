// SPDX-License-Identifier: GPL-3.0-or-later
//
// How actions name what they change: by ids that stay the same while the park's lists change, never by a place in
// a list. A ride or stall goes by the id it is saved under (AttractionCommon::id), a placed object by its own
// (PlacedObject::id), and a guest the simulation walks by their entity, whose version tells someone gone from whoever
// is given their slot after; so does the park's gate. A worker, and a guest's page, go by the id they are saved under
// (Person::id), as some have no walker: a park seen without its simulation, or one the save left off the paths. A zoo
// animal goes by its entity as a guest does, and a changing room by its tile, which no other room has.
#pragma once

#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "simulation/actions/world.hpp"

#include <optional>
#include <span>

namespace rct3::simulation::actions
{

    /// The ride saved under `id`, unless the park has none or it is demolished.
    [[nodiscard]] std::optional<save::model::Ride&> ride_of(save::model::RideModel& rides, save::model::ObjectId id);

    /// The stall saved under `id`, unless the park has none or it is demolished.
    [[nodiscard]] std::optional<save::model::Stall&> stall_of(save::model::RideModel& rides, save::model::ObjectId id);

    /// The worker saved under `id`, unless the park has none.
    [[nodiscard]] std::optional<save::model::Staff&> staff_of(save::model::PeopleModel& people, save::model::PeopleObjectId id);

    /// The guest saved under `id`, unless the park has none.
    [[nodiscard]] std::optional<save::model::Guest&> guest_of(save::model::PeopleModel& people, save::model::PeopleObjectId id);

    /// The highest id a placed object, ride or stall of the park is saved under; a new object's goes past it. Objects
    /// built only to be seen (save::model::kFirstLookId) are left out.
    [[nodiscard]] u64 last_object_id(std::span<const save::model::PlacedObject> objects, const save::model::RideModel& rides);

    /// An id for a new placed object, path, ride or stall of `world`'s park, past every one it has: handed out as an
    /// action applies, so the same action gives the same id on every machine.
    [[nodiscard]] u64 new_object_id(const World& world);

    /// An id for a new person that none of `people`'s people or part groups has: past those the game saves (32
    /// bits), as the part groups rct3++ adds are.
    [[nodiscard]] save::model::PeopleObjectId new_person_id(const save::model::PeopleModel& people);

} // namespace rct3::simulation::actions
