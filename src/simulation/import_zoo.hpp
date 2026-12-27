// SPDX-License-Identifier: GPL-3.0-or-later
//
// A park's zoo as the park left it, brought into the simulation the same way by the game and by the tools that run
// a park without it: the animal houses by their keepers' huts, the keepers at their enclosures, the animals, their
// dung and each fence's upkeep.
#pragma once

#include "core/types.hpp"
#include "save/model/people.hpp"
#include "save/model/world.hpp"
#include "simulation/entt.hpp"
#include "simulation/sim_world.hpp"

#include <array>
#include <functional>
#include <optional>
#include <span>
#include <string>

namespace rct3::simulation
{

    /// The zoo of a park as its file left it. `squares_of` gives a placed object's footprint in tiles, none when its
    /// model is not known; `name` an animal's saved name in the player's language; `now` the park's calendar time in
    /// its units. `guests` and `staff` are import_guests's and import_staff's answers; with no staff, the keepers
    /// keep no enclosure.
    struct SavedZoo
    {
        const save::model::PeopleModel* people = nullptr;
        std::span<const entt::entity> guests { };
        std::span<const entt::entity> staff { };
        std::span<const save::model::PlacedObject> objects { };
        const save::model::TerrainGrid* grid = nullptr;
        const save::model::EnclosureMap* enclosures = nullptr;
        std::span<const save::model::FenceUpkeepState> fence_upkeep { };
        std::function<std::optional<std::array<i32, 2>>(const save::model::PlacedObject*)> squares_of { };
        /// A placed animal house's door, across the park (AnimalHouse::door); none when its model marks none.
        std::function<std::optional<glm::vec3>(const save::model::PlacedObject*)> door_of { };
        std::function<std::string(const save::model::ZooAnimal*)> name { };
        f32 now = 0;
    };

    void import_saved_zoo(SimWorld* world, const SavedZoo* zoo);

} // namespace rct3::simulation
