// SPDX-License-Identifier: GPL-3.0-or-later
//
// Parties: guests who go round the park together, the kinds of party that come in at the gate and the park's
// mix of them, and the step that keeps each party together. The components here, and that step.
#pragma once

#include "core/types.hpp"
#include "park/person/group_file.hpp"
#include "profiling/profiler.hpp"
#include "simulation/entt.hpp"
#include "simulation/path_network.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace rct3::simulation
{

    struct SimWorld;

    /// The kinds of party that come in at the gate. Children only ever come with an adult. The groups the player
    /// made (DesignedParties) come besides these.
    enum class PartyKind : u8
    {
        LoneTeen,
        LoneAdult,
        TeenCouple,  ///< A boy and a girl
        AdultCouple, ///< A man and a woman
        TeenGang,    ///< Teens, two or more
        AdultParty,  ///< Adults, two or more
        Family,      ///< One or two parents with their children
        DayTrip,     ///< One adult taking children out
    };
    inline constexpr usize kPartyKinds = 8;

    /// The park's own mix of parties, in the registry's context, as a scenario sets it: how often each
    /// PartyKind comes against the others, and the share of families with one parent. The tuning's mix when
    /// none is there.
    struct PartyMix
    {
        std::array<f32, kPartyKinds> weights { };
        units::Chance single_parent { };
    };

    /// Parties at the rides so far, in the registry's context: those cut through by a load's last seat, split
    /// over two loads.
    struct PartyBoarding
    {
        u32 split = 0;
    };

    /// Guests going round the park together, such as a family. The leader chooses where to go for all of
    /// them, by the most pressing needs among them; the others walk beside. At a ride some may stay out and
    /// wait by its exit for the rest. Now and then they stop and stand in a ring for a while.
    struct Party
    {
        entt::entity leader = entt::null;
        std::vector<entt::entity> members { }; ///< The leader among them
        u32 huddle = 0;                        ///< Ticks left standing together in a ring, chatting (once all are back, too)
        std::optional<NodeId> gather { };      ///< The tile it waits on for those still busy, none of another party's
        std::vector<entt::entity> away { };    ///< Members out of it for now (held up, falling, thrown, sliding), back on landing
    };

    /// The groups the player made in the peep designer, in the registry's context. While any is away, the party that
    /// comes at the gate is the first of them away, in their order, with its members' names and looks, led by its
    /// leader; while any of it is in the park it does not come again.
    struct DesignedParties
    {
        std::vector<rct3::park::person::GuestGroupFile> groups { };
    };

    /// A guest of one of the DesignedParties: which group, and which of its members.
    struct Designed
    {
        u16 group = 0;
        u16 member = 0;
    };

    struct Member
    {
        entt::entity party = entt::null;
    };

    /// A party member with no way over to the others: they stand looking about for `left` ticks, then are put
    /// with them.
    struct Lost
    {
        u32 left = 0;
    };

    /// How often each PartyKind comes in at the gate against the others: the park's mix (PartyMix, else the
    /// tuning's), tilted toward teens by wild rides and toward families by gentle ones, and after dark mostly
    /// teens.
    [[nodiscard]] std::array<f64, kPartyKinds> party_weights(const SimWorld* world, bool night);

    /// Whether a guest is on the way out of the park, alone or with their party, or their party has stopped on the
    /// way out for one of theirs. Not one still on the way in to the gate.
    [[nodiscard]] bool going_home(const entt::registry* r, entt::entity guest);

    /// One tick of the parties: while some members are busy the others wait near them, and once all are back
    /// they stand together a moment and go on behind the leader. Times the phase on `phase`.
    void step_parties(SimWorld* world, std::optional<profiling::Scope>* phase);

} // namespace rct3::simulation
