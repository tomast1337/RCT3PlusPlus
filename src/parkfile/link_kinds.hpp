// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an entity that has a component of the park must have besides, for the park reads them together without asking;
// and what the entity a link in the park's values names must have, for the links the park follows without asking: it
// reads those components of whatever entity the link names, so a park file whose link names an entity without them
// is refused (park_file.cpp). A link not named here may name any entity in the park: the park asks what it is first,
// or only compares it.
// Internal to src/parkfile.
#pragma once

#include "simulation/animals.hpp"
#include "simulation/components.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/toys.hpp"
#include "simulation/wild_birds.hpp"

#include <tuple>

namespace rct3::parkfile::detail
{

    /// Every entity member `M` names (one, or a list of them) must be none or have each of `Needs`.
    template<auto M, typename... Needs> struct LinkTo
    {
        static constexpr auto member = M;
        static bool has(const entt::registry* registry, entt::entity e, entt::entity /*owner*/)
        {
            return e == entt::null || registry->all_of<Needs...>(e);
        }
    };

    /// Every entity that has component `T` must have each of `Needs` too.
    template<typename... Needs> struct AlsoHas
    {
        static bool on(const entt::registry* registry, entt::entity e)
        {
            return registry->all_of<Needs...>(e);
        }
    };
    template<typename T> inline constexpr AlsoHas<> kComesWith { };

    template<> inline constexpr AlsoHas<simulation::Attraction> kComesWith<simulation::CycleRide> { };
    template<> inline constexpr AlsoHas<simulation::Attraction> kComesWith<simulation::Shop> { };
    template<> inline constexpr AlsoHas<simulation::Attraction> kComesWith<simulation::Gallery> { };
    template<> inline constexpr AlsoHas<simulation::Attraction> kComesWith<simulation::PoolDoor> { };
    // A guest, and an inspector who swims, whom the park takes for a guest while they do.
    template<> inline constexpr AlsoHas<simulation::Pose, simulation::Needs, simulation::Mood, simulation::Wallet> kComesWith<simulation::Visitor> { };
    template<> inline constexpr AlsoHas<simulation::Pose, simulation::Mood, simulation::Wallet> kComesWith<simulation::Needs> { };
    // Whoever walks: errand and step go together, with the dice their choices are rolled on.
    template<> inline constexpr AlsoHas<simulation::Stride, simulation::Dice, simulation::Pose> kComesWith<simulation::Errand> { };
    template<> inline constexpr AlsoHas<simulation::Errand, simulation::Dice, simulation::Pose> kComesWith<simulation::Stride> { };

    /// Every entity member `M` names must have the component whose member `Back` names, in turn, the entity whose
    /// value holds `M`, so none is not one: a party's leader and members are each a member of that party.
    template<auto M, auto Back> struct LinkBack
    {
        static constexpr auto member = M;
        template<typename C, typename E> static C owner_of(E C::*);
        static bool has(const entt::registry* registry, entt::entity e, entt::entity owner)
        {
            using Holder = decltype(owner_of(Back));
            const auto* back = registry->try_get<Holder>(e);
            return back != nullptr && back->*Back == owner;
        }
    };

    /// The links of `T` the park follows without asking, as LinkTo or LinkBack values.
    template<typename T> inline constexpr auto kLinkKinds = std::tuple { };

    // A party's guests, and the guests a ride queues and carries.
    template<> inline constexpr auto kLinkKinds<simulation::Member> = std::tuple { LinkTo<&simulation::Member::party, simulation::Party> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Party> = std::tuple { LinkTo<&simulation::Party::leader, simulation::Errand, simulation::Stride, simulation::Pose> { }, LinkBack<&simulation::Party::leader, &simulation::Member::party> { }, LinkTo<&simulation::Party::members, simulation::Errand, simulation::Stride, simulation::Visitor> { }, LinkBack<&simulation::Party::members, &simulation::Member::party> { } };
    template<> inline constexpr auto kLinkKinds<simulation::CycleRide> = std::tuple { LinkTo<&simulation::CycleRide::queue, simulation::Errand, simulation::Mood, simulation::Dice, simulation::Stride> { }, LinkTo<&simulation::CycleRide::riders, simulation::Errand, simulation::Mood, simulation::Dice> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Stop> = std::tuple { LinkTo<&simulation::Stop::queue, simulation::Errand, simulation::Mood, simulation::Dice, simulation::Stride> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Trains> = std::tuple { LinkTo<&simulation::Trains::riders, simulation::Errand, simulation::Mood, simulation::Dice, simulation::Stride, simulation::Pose> { } };

    // Rides and pools.
    template<> inline constexpr auto kLinkKinds<simulation::Swimmer> = std::tuple { LinkTo<&simulation::Swimmer::slide, simulation::Attraction, simulation::CycleRide> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Floating> = std::tuple { LinkTo<&simulation::Floating::river, simulation::CycleRide> { } };
    template<> inline constexpr auto kLinkKinds<simulation::PoolDoor> = std::tuple { LinkTo<&simulation::PoolDoor::pool, simulation::SwimPool> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Staff> = std::tuple { LinkTo<&simulation::Staff::ride, simulation::Upkeep, simulation::Attraction> { } };

    // Animals and birds, which go after one another.
    template<> inline constexpr auto kLinkKinds<simulation::Hunter> = std::tuple { LinkTo<&simulation::Hunter::quarry, simulation::Pose> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Animal> = std::tuple { LinkTo<&simulation::Animal::partner, simulation::Animal, simulation::Pose> { } };
    template<> inline constexpr auto kLinkKinds<simulation::Toy> = std::tuple { LinkTo<&simulation::Toy::player, simulation::Animal, simulation::Pose> { } };
    template<> inline constexpr auto kLinkKinds<simulation::WildBird> = std::tuple { LinkTo<&simulation::WildBird::leader, simulation::WildBird, simulation::Pose> { } };

} // namespace rct3::parkfile::detail
