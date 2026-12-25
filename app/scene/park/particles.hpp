// SPDX-License-Identifier: GPL-3.0-or-later
//
// The particle effects scenery and rides show (smoke, fire, spray), run and drawn. Each effect a placed
// object's model marks runs on its own, looping; those far from the eye wait. Particles are drawn after the
// opaque world as quads facing the eye, cut from the particle atlases: fire and sparks added to what is
// behind them, smoke and spray mixed over it, farthest first. The sounds their effects name are gathered as they
// begin, for the park's sounds to play.
#pragma once

#include "core/types.hpp"
#include "park/object/mesh.hpp"
#include "particles/library.hpp"
#include "particles/simulation.hpp"
#include "random/generator.hpp"
#include "render/device.hpp"
#include "units/units.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::scene::park
{

    struct ParkParticles
    {
        struct Shown
        {
            particles::EffectRun run;
            /// By the effect's particle kinds: the sprite each draws, or none.
            std::vector<const particles::Sprite*> sprites;
            glm::vec3 position { 0.0f };
            std::string effect_file { };
            f32 size = 1;       ///< As rct3::park::object::PlacedEffect::size
            bool awake = false; ///< Ran in the last advance, so it is drawn
        };

        /// A corner of a particle's quad, as the device takes it.
        struct Corner
        {
            glm::vec3 position;
            glm::vec4 colour;
            glm::vec2 uv;
        };

        /// One atlas's particles of one blending, gathered each frame into lists kept from frame to frame.
        struct Batch
        {
            std::string_view atlas { }; ///< Into the library's sprites
            bool blended = false;
            render::TextureHandle texture { };
            std::vector<f32> distances { };               ///< By quad, from the eye
            std::vector<std::array<Corner, 6>> quads { }; ///< Two triangles each
        };

        /// A sound an effect began this frame, to be heard from where it began.
        struct Sound
        {
            std::string_view name { }; ///< Into the effect, which the library keeps
            glm::vec3 position { 0.0f };
            f32 near = 0; ///< Heard fully within this
            f32 far = 0;  ///< And not at all past this
        };

        std::optional<particles::Library> library;
        std::vector<Shown> shown;
        std::vector<Shown> fired; ///< Effects set off once, such as fireworks; dropped when they end
        std::vector<Sound> heard; ///< Since the last advance
        random::RandomState random;
        std::map<std::string, render::TextureHandle> atlases;
        std::vector<Batch> batches;               ///< By atlas then blending, as drawn
        std::vector<std::pair<f32, Shown*>> near; ///< The effects near enough to run, by distance
        render::PipelineHandle added;
        render::PipelineHandle mixed;
    };

    /// Loads the particle sprites of the install at `root`, with numbers from `random`. Logs and leaves the library
    /// out when the install has no particle sprites; nothing is shown then.
    void load_park_particles(render::Device* device, ParkParticles* particles, const std::filesystem::path* root, random::RandomState random);
    /// Starts the effects `effects` name, in place of any running.
    void show_park_particles(ParkParticles* particles, std::span<const rct3::park::object::PlacedEffect> effects);
    /// Sets off the effect `effect` once at `position`, pointing along `up`, `scale` times its size: how far its
    /// particles go and how big they are drawn. False when there is no such effect.
    bool fire_park_particles(ParkParticles* particles, std::string_view effect, glm::vec3 position, glm::vec3 up, f32 scale = 1);
    /// Moves time on for the effects near enough `eye` to be seen, nearest first, until `budget` particles are
    /// alive; the rest wait and are not drawn. Gathers the sounds they began in `heard`, in place of the last.
    void advance_park_particles(ParkParticles* particles, units::Seconds elapsed, glm::vec3 eye, usize budget);
    /// Draws them into the open pass, lit by `light` (smoke dims at night; fire does not).
    void draw_park_particles(render::Device* device, ParkParticles* particles, glm::mat4 view_projection, glm::vec3 eye, glm::vec3 target, const render::SceneLight* light);
    void destroy_park_particles(render::Device* device, ParkParticles* particles);

} // namespace rct3::scene::park
