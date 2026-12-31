// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ride events: scenery a passing train sets off, as a rock slide or a shark. A track piece names the events it sets
// off. As the front of a train comes onto the piece the event plays its motion once and rests until the next, and
// everyone on board remarks on it at that moment.
//
// Measured from saves of Box Office, taken at known moments of its coaster's lap: the event starts within a metre of
// the train's front reaching the piece, all on board think of it then (hundreds of cases, none left out), it rests again
// once its model's motion has played through, and it changes no one's happiness.
#pragma once

#include "core/function_ref.hpp"
#include "core/types.hpp"
#include "profiling/profiler.hpp"
#include "simulation/entt.hpp"
#include "units/units.hpp"

#include <optional>
#include <vector>

namespace rct3::save::model
{
    struct RawParts;
}

namespace rct3::simulation
{

    struct Coaster;
    struct SimWorld;

    /// What an event shows, as saves number it: most are plain, and riders have a specific thought for the others.
    enum class RideEventKind : u8
    {
        Plain,
        Shark, ///< Thought about as ThoughtKind::SharkEvent
        Truck, ///< ThoughtKind::TruckEvent; the falling boulder and the breaking canyon bridge
    };

    /// A ride event standing in the park, an entity of its own so thoughts can be about it.
    struct RideEvent
    {
        u64 object = 0; ///< The placed object it is
        RideEventKind kind = RideEventKind::Plain;
        std::vector<u64> pieces { };            ///< The track pieces that set it off, by the park's ids of them
        units::Seconds length { };              ///< Of its motion
        std::optional<units::Seconds> into { }; ///< How far into its motion while it plays; none at rest
    };

    /// The ride events of an original park and the track that sets them off, as `parts` kept them. `length_of` gives how
    /// long the motion of the placed object of an id is, none for one not in the park. Returns how many were imported.
    /// Call before keep_saved_thoughts, which finds the events that thoughts are about.
    // shortcut: an event saved while playing starts at rest, and one the player places is set off by no track; upgrade
    // with the original's window for wiring events to track.
    usize import_ride_events(SimWorld* world, const save::model::RawParts* parts, std::function_ref<std::optional<units::Seconds>(u64)> length_of);

    /// How far the event that stands as the placed object `object` is into its motion; none at rest.
    [[nodiscard]] std::optional<units::Seconds> event_motion(const entt::registry* r, u64 object);

    /// Whether the front of `train` came onto the point `at` along its track in its last step, going forwards.
    [[nodiscard]] bool front_reached(const Coaster* train, f32 at);

    /// Moves the playing events on by a step, and sets off those the trains came to. One already playing plays on.
    void step_ride_events(SimWorld* world, std::optional<profiling::Scope>* phase);

} // namespace rct3::simulation
