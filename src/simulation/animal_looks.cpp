// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/animal_looks.hpp"

#include "random/generator.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <cctype>
#include <ranges>

namespace rct3::simulation
{

    std::optional<ThoughtKind> animal_thought(const entt::registry* r, entt::entity animal, AnimalSight sight, random::RandomState* dice)
    {
        const auto& k = kAnimalLookRates;
        const Animal& a = r->get<Animal>(animal);
        const AnimalCare* care = r->try_get<AnimalCare>(animal);
        const auto roll = [&](units::Chance c) { return random::chance(dice, c.value); };
        // Each in turn, with its own chance of being noticed; the first noticed is the thought.
        if (roll(k.lonely_look))
        {
            const bool annoyed = care != nullptr && care->annoyed;
            if (a.loneliness.value > k.lonely.value && !annoyed)
                return ThoughtKind::AnimalLonely;
            if (annoyed)
                return ThoughtKind::AnimalAntiSocial;
        }
        if (roll(k.health_look))
        {
            if (a.health.value > k.healthy.value)
                return ThoughtKind::AnimalLooksHealthy;
            if (a.health.value < k.unhealthy.value)
                return ThoughtKind::AnimalLooksUnhealthy;
        }
        if (roll(k.dirt_look))
        {
            if (sight.cleanliness.value < k.dirty.value)
                return ThoughtKind::AnimalDirty;
            if (sight.cleanliness.value > k.clean.value)
                return ThoughtKind::AnimalClean;
        }
        if (roll(k.eating_look) && a.job == AnimalJob::Feeding)
            return ThoughtKind::AnimalEating;
        if (roll(k.hungry_look) && a.hunger.value > k.hungry.value)
            return ThoughtKind::AnimalLooksHungry;
        if (roll(k.fun_look) && (a.job == AnimalJob::Playing || a.job == AnimalJob::PlayingWithToy))
            return ThoughtKind::AnimalHavingFun;
        if (!a.adult && roll(k.young_look))
            return random::chance(dice, 0.5) ? ThoughtKind::AnimalCute : ThoughtKind::AnimalCuddly;
        if (a.due && roll(k.pregnant_look))
        {
            std::string species = a.species;
            std::ranges::transform(species, species.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return species.contains("panda") ? ThoughtKind::PandaPregnant : ThoughtKind::AnimalPregnant;
        }
        if (roll(k.like_look) && sight.party > 1)
            return ThoughtKind::AnimalLooksLike;
        // Otherwise how it looks to them: a grown one of a kind that appeals little may look ugly.
        const f32 appeal = static_cast<f32>(care != nullptr ? care->appeal : 10) / k.appeal_most;
        if (a.adult && random::between(dice, 0.0, 1.0) >= appeal)
        {
            constexpr ThoughtKind kAny[] { ThoughtKind::AnimalFunny, ThoughtKind::AnimalPreference, ThoughtKind::AnimalUgly };
            return kAny[random::below(dice, 3)];
        }
        return random::chance(dice, 0.5) ? ThoughtKind::AnimalFunny : ThoughtKind::AnimalPreference;
    }

    bool look_at_animal(entt::registry* r, entt::entity guest, entt::entity animal, const Look* look, f32 now)
    {
        const auto& k = kAnimalLookRates;
        random::RandomState& dice = r->get<Dice>(guest).state;
        const Animal& a = r->get<Animal>(animal);
        const AnimalCare* care = r->try_get<AnimalCare>(animal);
        if (random::chance(&dice, look->think.value))
        {
            // Its enclosure is clean while the dung in it stays under what its animals put up with.
            AnimalSight sight { };
            if (a.enclosure)
            {
                i32 animals = 0;
                i32 dung = 0;
                for (const auto [e, other] : r->view<const Animal>().each())
                    animals += other.enclosure == a.enclosure;
                for (const auto [e, piece] : r->view<const Dung>().each())
                    dung += piece.enclosure == a.enclosure;
                sight.cleanliness.value = 1 - std::clamp(static_cast<f32>(dung) / static_cast<f32>(std::max(animals, 1) * kAnimalRates.dung_limit), 0.0f, 1.0f);
            }
            const Party* party = nullptr;
            if (const auto* member = r->try_get<Member>(guest); member != nullptr && r->valid(member->party))
                party = r->try_get<Party>(member->party);
            sight.party = party != nullptr ? party->members.size() : 0;
            if (const auto kind = animal_thought(r, animal, sight, &dice))
            {
                const u32 had = r->get_or_emplace<Thoughts>(guest).had;
                think(r, guest, *kind, animal, now);
                const Thoughts& thoughts = r->get<Thoughts>(guest);
                if (thoughts.had != had)
                {
                    auto& kept = r->get_or_emplace<AnimalThoughts>(animal).recent;
                    const auto* visitor = r->try_get<Visitor>(guest);
                    // Who it looks like: another of the party, picked at random (the next one when the roll picks
                    // the guest themself).
                    // shortcut: a member with no stored name leaves the text's mark unfilled; fill it once arriving
                    // guests get names.
                    std::string like { };
                    if (*kind == ThoughtKind::AnimalLooksLike && party != nullptr && party->members.size() > 1)
                    {
                        usize pick = random::below(&dice, party->members.size());
                        if (party->members[pick] == guest)
                            pick = pick == 0 ? 1 : pick - 1;
                        if (const auto* other = r->try_get<Visitor>(party->members[pick]))
                            like = other->name;
                    }
                    kept.insert(kept.begin(), AnimalThought { .kind = *kind, .guest = visitor != nullptr ? visitor->name : std::string { }, .time = { now }, .variant = thoughts.recent.front().variant, .like = std::move(like) });
                    if (kept.size() > k.kept)
                        kept.pop_back();
                }
            }
        }
        if (random::chance(&dice, look->mood.value))
        {
            // A healthy animal cheers, the more the rarer and the younger; a sick one spoils it, if half the time.
            f32 well = 2 * a.health.value - 1;
            if (well < 0 && random::chance(&dice, 0.5))
                well = 0;
            const f32 rarity = care != nullptr ? care->rarity : 0;
            auto& happiness = r->get<Mood>(guest).happiness.value;
            happiness = clamp01(happiness + well * rarity * k.mood_scale * (a.adult ? k.adult_mood : 1));
        }
        if (!look->adopt)
            return false;
        Adoption* adoption = r->try_get<Adoption>(animal);
        const units::Money fee = adoption != nullptr ? adoption->fee : Adoption { }.fee;
        const auto* wallet = r->try_get<Wallet>(guest);
        const bool generous = wallet != nullptr && wallet->generosity > k.generous;
        const f32 appeal = static_cast<f32>(care != nullptr ? care->appeal : 10) / k.appeal_most;
        if (random::between(&dice, 0.0, 1.0) >= appeal)
            return false;
        if (!((generous && random::chance(&dice, k.generous_adopt.value)) || random::chance(&dice, k.adopt.value)))
            return false;
        if (random::between(&dice, 0.0, 1.0) <= static_cast<f64>(fee.value) / static_cast<f64>(k.fee_most.value))
            return false;
        if (adoption == nullptr)
            adoption = &r->emplace<Adoption>(animal, Adoption { .due = kAnimalMonth });
        if (adoption->adopters.size() >= k.adopters)
            return false;
        const auto* visitor = r->try_get<Visitor>(guest);
        adoption->adopters.push_back({ .guest = guest, .name = visitor != nullptr ? visitor->name : std::string { }, .signed_at = fee });
        return true;
    }

    std::optional<entt::entity> animal_in_sight(const entt::registry* r, glm::vec3 at)
    {
        std::optional<entt::entity> seen;
        f32 nearest = kAnimalLookRates.sight.value;
        for (const auto [e, animal, pose] : r->view<const Animal, const Pose>(entt::exclude<Held>).each())
            if (const f32 d = glm::distance(pose.position, at); d < nearest && animal.job != AnimalJob::Crated && animal.job != AnimalJob::AwaitingPickup)
            {
                nearest = d;
                seen = e;
            }
        return seen;
    }

    void step_adoptions(SimWorld* world, units::Seconds dt)
    {
        const auto& k = kAnimalLookRates;
        auto& r = world->registry;
        for (auto [e, adoption, animal] : r.view<Adoption, const Animal>().each())
        {
            adoption.due.value -= dt.value;
            if (adoption.due.value > 0)
                continue;
            adoption.due.value += kAnimalMonth.value;
            units::Money paid { };
            random::RandomState& dice = r.get<Dice>(e).state;
            // An adopter signed up below the fee may quit over it, the likelier the higher it is; the rest pay.
            std::erase_if(adoption.adopters, [&](const Adopter& adopter) {
                if (adoption.fee > adopter.signed_at && random::between(&dice, 0.0, 1.0) < static_cast<f64>(adoption.fee.value) / static_cast<f64>(k.fee_most.value))
                    return true;
                if (Mood* mood = r.valid(adopter.guest) && r.all_of<Visitor>(adopter.guest) ? r.try_get<Mood>(adopter.guest) : nullptr)
                    mood->happiness.value = clamp01(mood->happiness.value + k.adopter_cheer.value);
                paid.value += adoption.fee.value;
                return false;
            });
            if (paid.value > 0)
                r.ctx().emplace<AdoptionIncome>().paid.push_back({ .species = animal.species, .fee = paid });
        }
    }

} // namespace rct3::simulation
