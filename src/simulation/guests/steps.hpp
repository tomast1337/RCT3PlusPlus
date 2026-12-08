// SPDX-License-Identifier: GPL-3.0-or-later
//
// The steps a tick of the guests runs, called in order by step_guests (simulation/guests.hpp), and the helpers
// more than one of them shares. Each step takes only what it reads and changes; what one step finds for a later
// one comes back as its result.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "simulation/components.hpp"
#include "simulation/entt.hpp"
#include "simulation/path_network.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace rct3::simulation
{
    struct SimWorld;
    class Workers;
} // namespace rct3::simulation

namespace rct3::simulation::guests
{

    // Shared helpers.

    /// Where a guest is off to, and the path nodes of the way there.
    struct Destination
    {
        entt::entity target { entt::null };
        std::vector<NodeId> walk { };
    };

    /// The nearest spawn point a guest on path node `from` can walk to, and the way there; none without one.
    std::optional<Destination> way_off(const entt::registry& r, const PathNetwork& paths, NodeId from);

    /// Each of `party` pays the entrance fee, the party making up what one is short of, but for those with a
    /// coupon for free entry, who give it up. False, with nothing paid, when together they cannot pay for all of
    /// them: they are turned away, and no longer counted in.
    bool pay_entry(entt::registry& r, std::span<const entt::entity> party);

    void share(std::optional<Workers&> workers, usize count, const std::function<void(usize, usize)>& body);

    /// Whether the guest, or anyone in their party, carries a park map.
    bool party_map(const entt::registry& r, entt::entity guest);

    /// Whom a pool's crowd counts besides those already in it.
    enum class Counting : u8
    {
        InIt,
        AndOnTheWay,
    };

    /// Whether `pool` has as many guests as it takes: those changing, swimming or on its rides, by the room they
    /// came in at or swim on from, and with `Counting::AndOnTheWay` those walking to one of its rooms.
    bool pool_full(const entt::registry& r, entt::entity pool, Counting counting);

    /// The lane next after `was` on the way to `want`, at most a lane's drift across, so walkers never cut
    /// sharply over the path.
    glm::vec2 lane_towards(glm::vec2 was, glm::vec2 want);

    /// Where a guest walks off their party's middle: their place in a ring, so no two members walk in one
    /// another. Nowhere off it for a guest on their own.
    glm::vec2 party_slot(const entt::registry& r, entt::entity guest);

    /// Where on its entrance tile `guest` stands at a stall's counter, or a gallery's window, `counter` that way
    /// (Shop::counter, Gallery::window): at the tile's edge towards it, at one of a few places along it, by who
    /// they are.
    glm::vec2 counter_lane(glm::vec2 counter, entt::entity guest);

    /// How keen the guest is on a souvenir, by their age, happiness, the rides they have been on and the
    /// souvenirs they already hold.
    [[nodiscard]] f32 souvenir_keenness_of(const entt::registry* r, entt::entity guest);

    // The steps, in the order step_guests runs them.

    /// Needs and moods: thirst, hunger and the rest grow, what they carry is eaten, and rain, sun and shade wet,
    /// heat and cool them.
    void meet_needs(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool sun, f32 dt);

    /// Now and then, the links that rides with more than one station make between them.
    void link_stations(SimWorld* world);

    /// Of the guests who walked this tick, where each arrived, by their place in `movers`.
    struct Walked
    {
        std::vector<entt::entity> movers { };          ///< In entity order
        std::vector<entt::entity> arrived { };         ///< Where each came to; null for those still on their way
        std::vector<std::vector<NodeId>> crossing { }; ///< Of those come to a station to ride across the park: the rest of their way
    };

    /// Walking and deciding: each guest on foot walks a tick, and at a tile chooses where next.
    [[nodiscard]] Walked walk_paths(SimWorld* world, std::optional<Workers&> workers, Weather weather, bool night, bool sun, f32 dt);

    /// Followers take their leader's step, each in their own place round the party's middle.
    void follow_leaders(SimWorld* world, std::optional<Workers&> workers, f32 dt);

    /// People walking the paths near one another step apart.
    void keep_apart(SimWorld* world, std::optional<Workers&> workers, f32 dt);

    /// Arrivals, in entity order: at the gate, a stall, the way out, a pool, a gallery or a ride.
    void arrive(SimWorld* world, Walked* walked, Weather weather, f32 now);

} // namespace rct3::simulation::guests
