// SPDX-License-Identifier: GPL-3.0-or-later
//
// Picking people up and putting them down elsewhere. The pick-up button on a guest's or a member of staff's
// page hands them to the pointer: they hang a few metres over the ground or path under it, and a click lets
// them go there, onto a path or the park's own land, to fall and walk on from the nearest path. Water and land
// the park does not own will not take them; a right click or Escape puts them back where they were picked up.
// The move button on an animal's page lifts it into its crate the same way: the crate hangs over the ground under
// the pointer, and a click sets it down on the park's own land, in any enclosure or outside them all, where the
// animal escapes once out (simulation/animals.hpp).
#pragma once

#include "core/types.hpp"
#include "simulation/entt.hpp"
#include "ui/widget.hpp"

#include <cstddef>
#include <glm/glm.hpp>
#include <optional>

namespace rct3::scene::park
{

    struct ParkScene;

    /// A person, or an animal in its crate, the player holds under the pointer.
    struct HeldPerson
    {
        entt::entity who = entt::null;
        glm::vec3 from { 0.0f };       ///< Where they go if given back: where picked up, or a hire to the entrance
        std::optional<glm::vec3> spot; ///< The ground or path under the pointer
        bool allowed = false;          ///< They may be let go there
    };

    /// Asks to pick up the shown person `shown` (of ParkScene::shown_people); they are held once it applies. False
    /// when they cannot be picked up now: not walking in the park, or on a ride.
    bool pick_up_person(ParkScene* scene, usize shown);

    /// Asks to lift `animal` into its crate (simulation::lift_animal). False when it cannot be lifted now.
    bool pick_up_animal(ParkScene* scene, entt::entity animal);

    /// What to do with the person held this frame.
    enum class Hold
    {
        Carry,    ///< Keep them under the pointer
        PutDown,  ///< Let them go where they hang, if they may be there
        GiveBack, ///< Send them back where they came from
    };

    /// Where `who`, held by the player, hangs under the pointer; none before the pointer has been anywhere, or for
    /// someone not held.
    [[nodiscard]] std::optional<glm::vec3> held_at(const ParkScene* scene, entt::entity who);

    /// Hangs the held person over what is under the pointer at `at` (interface units, on a view `size`
    /// across), then does `hold` with them. Returns whether someone is held, so a click goes to nothing else.
    bool hold_person(ParkScene* scene, ui::Point at, ui::Point size, Hold hold);

} // namespace rct3::scene::park
