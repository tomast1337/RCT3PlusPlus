// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's everyday happenings that are heard, told from the simulation as it changes from one look to the next:
// a guest crying out as a water cannon turns on them or a swimmer splashes them, a bench a vandal breaks, a ride
// breaking down, a swimmer setting off down a pool slide and splashing down off its end, a stall's till as a guest
// buys there; and, for as long as they go on, the showers swimmers stand under and the spa pools they sit in. What
// each sounds like is the sound code's.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "simulation/entt.hpp"

#include <set>
#include <utility>
#include <vector>

namespace rct3::simulation
{

    struct SimWorld;

    /// Something heard once, as it happens.
    enum class EverydayShot : u8
    {
        Surprise,    ///< A guest sprayed by a water cannon or splashed in a pool
        BenchBreaks, ///< Broken by a vandal
        Breakdown,   ///< A ride breaking down
        SlideDown,   ///< A pool slide's rider setting off down it
        SlideSplash, ///< Coming off a pool slide's end into the water
        Sale,        ///< A stall's till ringing as a guest buys there
    };

    /// Whose voice cries out.
    enum class Crier : u8
    {
        Boy,
        Girl,
        Woman,
        Man,
    };

    struct EverydayHeardShot
    {
        EverydayShot shot = EverydayShot::Surprise;
        glm::vec3 at { 0.0f };
        Crier crier = Crier::Man; ///< For a surprise
    };

    /// Something heard for as long as it goes on.
    enum class PoolLoop : u8
    {
        Shower, ///< Running, while a swimmer stands under it
        Spa,    ///< Bubbling, while swimmers sit in it
    };

    struct PoolLoopAt
    {
        PoolLoop loop = PoolLoop::Shower;
        u64 place = 0; ///< The same for one shower or one spa pool from one look to the next, different between them
        glm::vec3 at { 0.0f };
    };

    /// What was going on at the last look, to tell what has changed since.
    struct EverydayWatch
    {
        bool primed = false; ///< Looked once: what goes on at the first look has not just happened
        std::set<entt::entity> sprayed { };
        std::set<entt::entity> splashed { };
        std::set<entt::entity> broken { };                    ///< Benches and rides
        std::set<std::pair<entt::entity, usize>> sliding { }; ///< By slide and train, or swimmer (and 0) for those climbed on foot
        std::set<entt::entity> splashing_down { };
        std::set<entt::entity> buying { }; ///< Guests being served at a stall
    };

    struct EverydayHeard
    {
        std::vector<EverydayHeardShot> shots { };
        std::vector<PoolLoopAt> loops { }; ///< One a place
    };

    /// Fills `heard` with what has happened in `world` since the last look `watch` keeps, and what goes on now.
    void hear_everyday(const SimWorld* world, EverydayWatch* watch, EverydayHeard* heard);

} // namespace rct3::simulation
