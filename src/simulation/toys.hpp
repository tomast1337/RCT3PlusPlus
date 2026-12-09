// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Toys the player buys for the animals of an enclosure, dropped where the player clicked.
//
// Every few seconds a toy nobody plays with calls the nearest animal standing about in its enclosure that it suits
// and that wants for nothing; the animal walks over, hits it now and then, and stops after a hit as often as not. A
// hit does it a little good and sends the toy sliding off, so the animal goes after it. A toy for meat-eaters that
// stronger animals attack keeps them at it till it breaks. An ice block for one diet is food instead: an animal of
// that diet bites at it, which takes some of its hunger. Each hit or bite wears the toy by its share, and it is gone
// once worn through. An animal that cannot get to its toy for a while gives up.

#include "core/types.hpp"
#include "ovl/animal/items.hpp"
#include "simulation/animals.hpp"
#include "simulation/entt.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <glm/glm.hpp>
#include <optional>
#include <string>

namespace rct3::simulation
{

    /// A toy lying in an enclosure, beside its Pose.
    struct Toy
    {
        std::string symbol { };  ///< Of its item in the build lists
        std::string overlay { }; ///< The overlay its item is in
        ovl::animal::ToyFit fit { };
        units::Share wear { };            ///< Of its condition each hit or bite takes
        units::Share condition { 1 };     ///< Gone at nothing
        std::optional<i32> enclosure { }; ///< The one it lies in
        glm::vec2 sliding { 0.0f };       ///< Its speed across the ground, in metres a second, after a hit
        entt::entity player = entt::null; ///< The animal playing with it
        units::Seconds call { };          ///< Till it next calls an animal over
        units::Seconds hit { };           ///< While played with: till the next hit or bite
    };

    /// Values for toys. The call interval and how hard a hit sends a toy off follow the original game's; the rest are
    /// chosen by eye.
    struct ToyRates
    {
        units::Seconds calls { 5 };     ///< Between a free toy's calls
        units::Distance reach { 30 };   ///< Farthest an animal it calls stands
        units::Distance touch { 1.2f }; ///< An animal this near its toy plays with it
        units::Seconds hits { 2 };      ///< Between hits or bites
        units::Share cheer { 0.02f };   ///< Health a hit gives the animal
        units::Share stop { 0.7f };     ///< That an animal stops after a hit, unless it attacks the toy
        units::Pace knock { 2 };        ///< A hit sends the toy off at
        units::Pace drag { 1.5f };      ///< A sliding toy slows by this each second
        units::Share bite { 0.2f };     ///< Hunger a bite at an ice block takes
        units::Seconds give_up { 20 };  ///< An animal that has not reached its toy by then gives up
        u8 strong = 2;                  ///< Danger (Danger::by_age) from which an animal counts as strong
    };

    inline constexpr ToyRates kToyRates { };

    /// Whether `toy` is food rather than a plaything: an ice block, for one diet alone.
    [[nodiscard]] bool edible(const Toy* toy);

    /// Whether the animal `animal` of `r` plays with `toy`, or bites at it: a toy for meat-eaters only those that hunt,
    /// one for plant-eaters only those that do not, one for strong animals only those dangerous enough.
    // shortcut: strength is read from how dangerous the animal is; take it from the species' data once a field for it
    // is found.
    [[nodiscard]] bool suits(const entt::registry* r, entt::entity animal, const Toy* toy);

    /// `toy` lying at `at`. Returns it.
    entt::entity add_toy(SimWorld* world, const Toy* toy, glm::vec3 at);

    /// Takes `toy` away, sending the animal playing with it back to standing about.
    void remove_toy(SimWorld* world, entt::entity toy);

    /// Moves the toys on by `dt` over `ground`: sliding toys slow and stop at their enclosure's edge, free ones call
    /// animals, and those played with are hit or bitten, wear, and are gone once worn through.
    void step_toys(SimWorld* world, const AnimalGround* ground, units::Seconds dt);

} // namespace rct3::simulation
