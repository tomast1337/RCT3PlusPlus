// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Guests looking at the animals, and adopting them.
//
// Now and then a guest walking about looks at the nearest animal in sight; a guest at a viewing gallery looks at one
// of the animals in its enclosure. What they see may give them a thought about it (how it is, what it is doing, the
// state of its enclosure, or just how it looks to them) and may change their mood: a healthy animal cheers them, the
// more the rarer it is and the younger, a sick one spoils it. Each animal keeps the latest thoughts about it.
//
// A guest at a gallery who takes to an animal may adopt it, the likelier the more its kind appeals and the more
// generous they are, and the less its adoption fee. Every month each adopter pays the fee, whether still in the park
// or not, and one still there is a little happier for it. Raising the fee above what an adopter signed up at may lose
// them; adoption ends with the animal.

#include "core/types.hpp"
#include "simulation/components.hpp"
#include "simulation/entt.hpp"
#include "simulation/sim_world.hpp"
#include "units/units.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    /// A guest's thought about an animal, kept with the animal.
    struct AnimalThought
    {
        ThoughtKind kind = ThoughtKind::SeeAnimal;
        std::string guest { }; ///< Their name, kept after they leave
        units::Seconds time { };
        u32 variant = 0;      ///< As the guest's own Thought's
        std::string like { }; ///< For AnimalLooksLike: the name of the one in their party it looks like
    };

    /// The latest thoughts guests had about an animal, newest first, beside its Animal.
    struct AnimalThoughts
    {
        std::vector<AnimalThought> recent { };
    };

    /// A guest who adopted an animal.
    struct Adopter
    {
        entt::entity guest = entt::null; ///< None once they are gone; they pay all the same
        std::string name { };
        units::Money signed_at { }; ///< The fee when they adopted it, a month
    };

    /// An animal's adoption fee and adopters, beside its Animal.
    struct Adoption
    {
        units::Money fee { 100 };
        std::vector<Adopter> adopters { };
        units::Seconds due { }; ///< Till the adopters next pay
    };

    /// What adopters paid the park since it last counted, by species, kept in the registry's context.
    struct AdoptionIncome
    {
        struct Paid
        {
            std::string species { };
            units::Money fee { };
        };
        std::vector<Paid> paid { };
    };

    /// What a guest's look at an animal may bring.
    struct Look
    {
        units::Chance think { };
        units::Chance mood { };
        bool adopt = false;
    };

    /// Values for guests looking at animals and adopting them. The intervals, chances, cutoffs and the mood's scale
    /// follow the original game's; the sight is chosen by eye.
    struct AnimalLookRates
    {
        units::Seconds every { 40 };   ///< A walking guest looks at an animal this often at the soonest
        units::Seconds spread { 120 }; ///< And at most this much later
        Look walking { .think = { 0.6f }, .mood = { 0.3f } };
        Look gallery { .think = { 1 }, .mood = { 1 }, .adopt = true };
        units::Distance sight { 40 };       ///< Farthest a walking guest sees an animal
        f32 mood_scale = 0.067f;            ///< Happiness from a fully healthy animal of full rarity
        f32 adult_mood = 0.6f;              ///< Of that from a grown animal
        units::Chance lonely_look { 0.1f }; ///< That a guest notices how its company suits it
        units::Share lonely { 0.3f };       ///< Loneliness past which they see it is lonely
        units::Chance health_look { 0.3f }; ///< Its health
        units::Share healthy { 0.8f };
        units::Share unhealthy { 0.3f };
        units::Chance dirt_look { 0.3f };       ///< Its enclosure's state
        units::Share dirty { 0.45f };           ///< Cleanliness below which they see it dirty
        units::Share clean { 0.8f };            ///< And above which clean
        units::Chance eating_look { 0.5f };     ///< That they see it eating
        units::Chance hungry_look { 0.4f };     ///< Its hunger
        units::Share hungry { 0.7f };           ///< Hunger past which they see it hungry
        units::Chance fun_look { 0.4f };        ///< That they see it playing
        units::Chance young_look { 0.5f };      ///< A young one's looks
        units::Chance pregnant_look { 0.5f };   ///< A pregnant one's
        units::Chance like_look { 0.2f };       ///< That it reminds one of a party of someone in it
        f32 appeal_most = 20;                   ///< Appeal (AnimalCare::appeal) at which guests always take to an animal
        units::Chance adopt { 0.01f };          ///< That one who takes to it adopts it
        units::Chance generous_adopt { 0.05f }; ///< Likewise a generous guest
        f32 generous = 1.4f;                    ///< Generosity (Wallet::generosity) past which a guest is generous
        units::Money fee_most { 1000 };         ///< A fee past which nobody adopts, and the chance a raise loses an adopter
        units::Money fee_least { 100 };         ///< The fees the player can set, and their step
        units::Money fee_step { 25 };
        usize adopters = 21;                  ///< Most adopters an animal has
        units::Share adopter_cheer { 0.05f }; ///< Happiness an adopter still in the park gains each month
        usize kept = 6;                       ///< Thoughts each animal keeps
    };

    inline constexpr AnimalLookRates kAnimalLookRates { };

    /// What guests see of an animal for their thought about it.
    struct AnimalSight
    {
        units::Share cleanliness { 1 }; ///< Of its enclosure, by the dung in it against what its animals put up with
        usize party = 1;                ///< Members of the looking guest's party, them among them
    };

    /// The thought a guest has looking at `animal`, by `dice`; none when nothing about it strikes them.
    [[nodiscard]] std::optional<ThoughtKind> animal_thought(const entt::registry& r, entt::entity animal, const AnimalSight& sight, random::RandomState& dice);

    /// Guest `guest` looks at animal `animal`, with the chances `look` gives, at `now` into the run. Returns whether
    /// they adopted it.
    bool look_at_animal(entt::registry& r, entt::entity guest, entt::entity animal, const Look& look, f32 now);

    /// The nearest animal out of its crate a guest at `at` sees, if any is within the sight of kAnimalLookRates.
    [[nodiscard]] std::optional<entt::entity> animal_in_sight(const entt::registry& r, glm::vec3 at);

    /// A month of adoption for each animal as it comes round: adopters pay, or quit over a raised fee.
    void step_adoptions(SimWorld& world, units::Seconds dt);

} // namespace rct3::simulation
