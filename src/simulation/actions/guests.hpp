// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on guests and what the park offers them, from the info windows and the management window: a guest's name
// and colours, the cheats a name sets off, the passport's rules, broken path items replaced, and a ride's queue
// signs. A guest's page goes by the id it is saved under (ids.hpp).
#pragma once

#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "simulation/actions/world.hpp"
#include "simulation/entt.hpp"
#include "simulation/name_cheats.hpp"

#include <optional>
#include <string>

namespace rct3::simulation::actions
{

    enum class GuestSetting : u8
    {
        Name,   ///< To `text`; a blank one keeps the old
        Colour, ///< Their clothes' palette `pot` to colour `value`
    };

    /// Changes a guest as their window does.
    struct ChangeGuest
    {
        save::model::PeopleObjectId guest = 0;
        GuestSetting setting = GuestSetting::Name;
        u8 value = 0;
        usize pot = 0;
        std::string text { };
    };

    /// Sets off the cheat a guest was named after; the view going with a guest is the app's own. Every cheat but
    /// Nothing and NotYet counts as one used in the park.
    struct UseNameCheat
    {
        NameCheat cheat = NameCheat::Nothing;
    };

    /// Sets the park's passport rules, whichever post's window sets them: the stamps a gift takes, and the gift, by
    /// its symbol among simulation::passport_gifts. Each one given; the rest as they are.
    struct SetPassportRules
    {
        std::optional<u32> stamps { };
        std::string gift { }; ///< Empty keeps the gift
    };

    /// Puts every broken path item back new at once, paid for in full (simulation::replace_broken).
    struct ReplaceBrokenItems
    {
    };

    /// Shows a ride's queue signs, or takes them down.
    struct ShowQueueSigns
    {
        save::model::ObjectId ride = 0;
        bool shown = true;
    };

    /// Pops `balloon`, one a guest let go of, floating off (simulation::pop_balloon).
    struct PopBalloon
    {
        entt::entity balloon = entt::null;
    };

    [[nodiscard]] Outcome check(const World* world, const ChangeGuest* action);
    void apply(World* world, const ChangeGuest* action);
    [[nodiscard]] Outcome check(const World* world, UseNameCheat action);
    void apply(World* world, UseNameCheat action);
    [[nodiscard]] Outcome check(const World* world, const SetPassportRules* action);
    void apply(World* world, const SetPassportRules* action);
    [[nodiscard]] Outcome check(const World* world, ReplaceBrokenItems action);
    void apply(World* world, ReplaceBrokenItems action);
    [[nodiscard]] Outcome check(const World* world, ShowQueueSigns action);
    void apply(World* world, ShowQueueSigns action);
    [[nodiscard]] Outcome check(const World* world, PopBalloon action);
    void apply(World* world, PopBalloon action);

} // namespace rct3::simulation::actions
