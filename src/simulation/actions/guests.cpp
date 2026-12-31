// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/guests.hpp"

#include "park/object/mesh.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/staff.hpp"
#include "simulation/balloons.hpp"
#include "simulation/import_park.hpp"
#include "simulation/park/finance.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <string>

namespace rct3::simulation::actions
{

    namespace
    {
        /// What putting the broken path items back new comes to: the price of the object each stands as.
        Replacement broken_items(const World* world)
        {
            return replacement(&world->sim, [&](u64 object) {
                const auto o = std::ranges::find(world->objects, object, &save::model::PlacedObject::id);
                const auto model = o != world->objects.end() ? world->models.find(rct3::park::object::model_ref(&*o)) : world->models.end();
                return units::Money { model != world->models.end() ? model->second.price : 0 };
            });
        }
    } // namespace

    Outcome check(const World* world, const ChangeGuest* action)
    {
        const std::optional<save::model::Guest&> guest = guest_of(&world->people, action->guest);
        if (!guest || (action->setting == GuestSetting::Colour && action->pot >= guest->person.appearance.palettes.size()))
            return std::unexpected(Refusal::Missing);
        if (action->setting == GuestSetting::Name && action->text.empty())
            return std::unexpected(Refusal::NothingToDo);
        return Checked { };
    }

    void apply(World* world, const ChangeGuest* action)
    {
        save::model::Person& person = guest_of(&world->people, action->guest)->person;
        if (action->setting == GuestSetting::Name)
            person.name = action->text;
        else
        {
            person.appearance.palettes[action->pot] = action->value;
            world->changed.dressed_guests.push_back(action->guest);
        }
    }

    Outcome check(const World*, UseNameCheat)
    {
        return Checked { };
    }

    void apply(World* world, UseNameCheat action)
    {
        using enum NameCheat;
        if (action.cheat != Nothing && action.cheat != NotYet)
            world->park.cheats_used = true;
        if (action.cheat == Money)
            park::book(&world->park, &world->model.finance, &world->ledger_month, units::Money { -kCheatMoney.value }, park::LedgerLine::Other, park::Charge::Always);
        if (action.cheat == Money || action.cheat == GuestCamera || action.cheat == Racer)
            return;
        (void)set_off(&world->sim, action.cheat);
        // Every worker is trained up now, the walking one and the saved one alike; those hired later as they come.
        if (action.cheat == TrainedStaff)
            for (usize page = 0; page < world->people.staff.size(); ++page)
            {
                save::model::Staff& saved = world->people.staff[page];
                const entt::entity walker = page < world->staff_walkers.size() && world->sim.registry.valid(world->staff_walkers[page]) ? world->staff_walkers[page] : entt::null;
                Staff loose { .training = saved.training };
                Staff* care = walker != entt::null ? &world->sim.registry.get<Staff>(walker) : &loose;
                train_fully(world, care);
                saved.training = care->training;
            }
        // Those with nothing to see at once say they are on, and those not here yet say so.
        if (const std::string_view said = set_off_message(action.cheat); !said.empty())
            park::post(&world->park.messages, { .text_key = std::string(said) });
    }

    Outcome check(const World* world, const SetPassportRules* action)
    {
        const auto gifts = passport_gifts(&world->carried);
        if (world->sim.registry.ctx().find<PassportRules>() == nullptr || (!action->gift.empty() && std::ranges::none_of(gifts, [&](const rct3::park::CarriedKind* g) { return g->symbol == action->gift; })))
            return std::unexpected(Refusal::Missing);
        if (action->stamps && (*action->stamps < 1 || *action->stamps > kTuning.surroundings.most_stamps))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const SetPassportRules* action)
    {
        PassportRules& rules = world->sim.registry.ctx().get<PassportRules>();
        if (action->stamps)
            rules.stamps_for_gift = *action->stamps;
        if (!action->gift.empty())
            set_passport_gift(&rules, action->gift, &world->carried);
    }

    Outcome check(const World* world, ReplaceBrokenItems)
    {
        const Replacement broken = broken_items(world);
        if (broken.items == 0)
            return std::unexpected(Refusal::NothingToDo);
        return Checked { .cost = broken.cost };
    }

    void apply(World* world, ReplaceBrokenItems)
    {
        // Refused there, with the player told, when the park cannot pay.
        if (park::book(&world->park, &world->model.finance, &world->ledger_month, broken_items(world).cost, park::LedgerLine::Landscaping, park::Charge::IfAffordable))
            replace_broken(&world->sim);
    }

    Outcome check(const World* world, ShowQueueSigns action)
    {
        if (!ride_of(&world->rides, action.ride))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, ShowQueueSigns action)
    {
        world->changed.queue_signs.emplace_back(action.ride, action.shown);
    }

    Outcome check(const World* world, PopBalloon action)
    {
        const entt::registry& r = world->sim.registry;
        if (!r.valid(action.balloon) || !r.all_of<LooseBalloon>(action.balloon))
            return std::unexpected(Refusal::Missing);
        return Checked { };
    }

    void apply(World* world, PopBalloon action)
    {
        (void)pop_balloon(&world->sim, action.balloon);
    }

} // namespace rct3::simulation::actions
