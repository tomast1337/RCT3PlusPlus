// SPDX-License-Identifier: GPL-3.0-or-later
//
// The simulated park: every entity and its components, and the clock and seed the run goes by. Two worlds
// with the same contents, seed and tick go on identically.
//
// Includes EnTT, which is large: include this only where the registry is needed.
#pragma once

#include "core/types.hpp"
#include "random/generator.hpp"
#include "simulation/balloons.hpp"
#include "simulation/bird_rates.hpp"
#include "simulation/crash.hpp"
#include "simulation/entt.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/name_cheats.hpp"
#include "simulation/path_network.hpp"
#include "simulation/ratings.hpp"
#include "strings/ascii.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace rct3::simulation
{

    /// What a step works out afresh each tick, kept between ticks so the lists' memory is reused instead of
    /// allocated again. Nothing in it outlasts the tick that fills it.
    struct StepBuffers
    {
        std::unordered_map<NodeId, std::vector<entt::entity>> litter_at { }; ///< Litter on each tile, in entity order
        std::unordered_map<NodeId, std::vector<entt::entity>> items_at { };  ///< Path items on each tile, in entity order
        std::vector<bool> guarded { };                                       ///< By tile: guards keep vandals off it
        std::vector<NodeId> ring { }, next { };
        std::vector<entt::entity> balloon_holders { }, loose_balloons { };
        std::vector<entt::entity> speakers { };                                        ///< The park's loudspeakers, in entity order
        std::vector<NodeId> free_benches { };                                          ///< Tiles with a whole bench that has a seat free, in entity order
        std::vector<entt::entity> sat_on { };                                          ///< The bench each sitter sits on, sorted
        std::vector<NodeId> covers { }, shades { };                                    ///< Footpath tiles under cover, and in the shade
        std::vector<entt::entity> movers { }, followers { }, needy { }, litterers { }; ///< Guests walking, following, with needs, and tidying, in entity order
        std::vector<entt::entity> arrived { };                                         ///< By guest walking this tick: where they came to (guests::Walked)
        std::vector<std::vector<NodeId>> crossing { };                                 ///< By guest walking this tick: the rest of their way across the park (guests::Walked)
        std::vector<std::optional<usize>> standing { };                                ///< The train standing at each station of the ride being stepped
        /// A person walking the paths, in the grid cell they stand in, for keeping people apart.
        struct Body
        {
            i64 cell = 0;
            glm::vec3 at { 0.0f };
            entt::entity who = entt::null;
        };
        std::vector<Body> bodies { };              ///< By cell, then entity
        std::vector<glm::vec2> steps { };          ///< Each body's step aside this tick
        std::vector<entt::entity> map_readers { }; ///< By guest walking this tick: themselves when their party looks at its map
        std::vector<entt::entity> wishers { };     ///< By guest walking this tick: themselves when they found no ride to their liking
        /// Where the guests stand, by square of the staff's show reach on the ground (staff/work.cpp); a square
        /// once used keeps its list, emptied each tick.
        std::unordered_map<u64, std::vector<glm::vec3>> guests_by_square { };
    };

    struct SimWorld
    {
        entt::registry registry;
        PathNetwork paths;
        u64 tick = 0;      ///< Simulation steps run so far
        random::Seed seed; ///< Randomness of the whole run derives from it
        /// What the park rolls outside the entities' own dice (weather, research, awards, the player's hires); set with
        /// `seed`, as its Gameplay stream.
        random::RandomState gameplay = random::stream({ }, random::RandomStream::Gameplay);
        RatingModel ratings = builtin_rating_model(); ///< How rides untested in the park get rated
        /// What each kind of flat ride is worth as its item says, by its symbol ("Name:anr"): they are rated by it.
        std::map<std::string, FlatRideRatings, strings::LessIgnoringCase> flat_worths { };
        BirdRates bird_rates = builtin_bird_rates();       ///< How the park's wild birds come and go
        CrashTuning crashes = builtin_crash_tuning();      ///< How crashed trains fly and hurt people
        BalloonTuning balloons = builtin_balloon_tuning(); ///< How guests' balloons are let go, float and pop
        MoodTuning moods = builtin_mood_tuning();          ///< How guests' happiness moves, and when they go home
        StepBuffers buffers { };
        f32 guest_slowdown = 1;            ///< Developer switch: guests live this many times slower than the park
        bool parties_huddle_often = false; ///< Developer switch: a wandering party stands together at every rest
        bool tumbling = true;              ///< Option: a crashed train's cars tumble as bodies; off, they fly simple arcs
        NameCheats cheats { };             ///< Set off by renaming guests
    };

    /// How many times slower than the park guests live now: the developer's slow motion, quickened while guests
    /// are in a hurry.
    [[nodiscard]] inline f32 current_guest_slowdown(const SimWorld* world)
    {
        return world->guest_slowdown / (world->cheats.hurry.value > 0 ? kHurryPace : 1.0f);
    }

} // namespace rct3::simulation
