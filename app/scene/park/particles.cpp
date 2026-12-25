// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/particles.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <ranges>
#include <tuple>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {
        /// Effects farther from the eye than this wait and are not drawn.
        constexpr f32 kShowDistance = 250;
        /// At most this many particles alive in one effect; the busiest firework keeps about 4300.
        constexpr usize kRunCapacity = 8192;

        using Corner = ParkParticles::Corner;
        // A batch's quads go to the device as they lie.
        static_assert(sizeof(std::array<Corner, 6>) == 6 * sizeof(Corner));

        constexpr std::array kAttributes {
            render::VertexAttribute { 0, render::VertexFormat::Float3, offsetof(Corner, position) },
            render::VertexAttribute { 1, render::VertexFormat::Float4, offsetof(Corner, colour) },
            render::VertexAttribute { 2, render::VertexFormat::Float2, offsetof(Corner, uv) },
        };
        /// A run of `effect` at `position`, each on numbers of its own; nothing when the install lacks it.
        std::optional<ParkParticles::Shown> start(ParkParticles* particles, std::string_view name, glm::vec3 position, glm::mat3 axes, bool loops, f32 scale = 1)
        {
            const particles::Effect* effect = particles->library->effect(name);
            if (effect == nullptr)
                return std::nullopt;
            const random::RandomState own = random::seeded(random::Seed { random::next(&particles->random) });
            ParkParticles::Shown shown { .run = particles::EffectRun(effect, own, loops, kRunCapacity, 1, scale), .sprites = { }, .position = position, .effect_file = std::string(name), .size = scale };
            shown.run.place(position, axes);
            for (const particles::Particle& kind : effect->particles)
                shown.sprites.push_back(particles->library->sprite(kind.skin));
            return shown;
        }

    } // namespace

    void load_park_particles(render::Device* device, ParkParticles* particles, const std::filesystem::path* root, random::RandomState random)
    {
        particles->random = random;
        auto library = particles::Library::load(root);
        if (!library)
        {
            logging::logger("particles").warning("no particles: {}", library.error());
            return;
        }
        particles->library = std::move(*library);
        for (const auto& [name, image] : particles->library->atlases())
        {
            auto texture = device->create_texture({ .width = image.width, .height = image.height, .pixels = std::as_bytes(std::span(image.pixels)), .label = "particle atlas" });
            if (texture)
                particles->atlases.emplace(name, *texture);
        }
        const render::VertexLayout layout { sizeof(Corner), kAttributes };
        for (auto [pipeline, blend, label] : { std::tuple { &particles->added, render::BlendMode::Add, "particles added" }, std::tuple { &particles->mixed, render::BlendMode::Alpha, "particles mixed" } })
            if (auto made = device->create_pipeline({ .shader = render::Shader::Textured, .layout = layout, .blend = blend, .depth_write = false, .label = label }))
                *pipeline = *made;
    }

    void show_park_particles(ParkParticles* particles, std::span<const rct3::park::object::PlacedEffect> effects)
    {
        particles->shown.clear();
        if (!particles->library)
            return;
        usize missing = 0;
        for (const rct3::park::object::PlacedEffect& placed : effects)
        {
            if (auto shown = start(particles, placed.effect, placed.position, placed.axes, true))
            {
                shown->size = placed.size;
                particles->shown.push_back(std::move(*shown));
            }
            else
                ++missing;
        }
        if (missing > 0)
            logging::logger("particles").warning("{} named particle effects not found", missing);
    }

    bool fire_park_particles(ParkParticles* particles, std::string_view effect, glm::vec3 position, glm::vec3 up, f32 scale)
    {
        if (!particles->library)
            return false;
        const glm::vec3 along = glm::normalize(up);
        const glm::vec3 side = glm::normalize(glm::cross(std::abs(along.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0), along));
        auto shown = start(particles, effect, position, glm::mat3(side, along, glm::cross(side, along)), false, scale);
        if (shown)
            particles->fired.push_back(std::move(*shown));
        return shown.has_value();
    }

    void advance_park_particles(ParkParticles* particles, units::Seconds elapsed, glm::vec3 eye, usize budget)
    {
        particles->heard.clear();
        std::erase_if(particles->fired, [](const ParkParticles::Shown& s) { return s.run.finished(); });
        particles->near.clear();
        for (auto* list : { &particles->shown, &particles->fired })
            for (ParkParticles::Shown& shown : *list)
            {
                shown.awake = false;
                if (const f32 d = glm::distance(shown.position, eye); d < kShowDistance)
                    particles->near.emplace_back(d, &shown);
            }
        std::ranges::sort(particles->near, { }, &std::pair<f32, ParkParticles::Shown*>::first);
        usize alive = 0;
        for (const auto& [distance, shown] : particles->near)
        {
            if (alive >= budget)
                break;
            shown->run.advance(elapsed.value);
            shown->awake = true;
            alive += shown->run.particles().count();
            const particles::Effect& effect = shown->run.effect();
            for (const particles::Heard& h : shown->run.sounds())
            {
                if (h.particle)
                {
                    // A particle's sound without distances of its own carries as far as the effect's.
                    const particles::Particle& kind = effect.particles[*h.particle];
                    const bool own = kind.sound_far > 0;
                    particles->heard.push_back({ .name = kind.sound, .position = h.position, .near = own ? kind.sound_near : effect.sound_near, .far = own ? kind.sound_far : effect.sound_far });
                }
                else
                    particles->heard.push_back({ .name = effect.sound, .position = h.position, .near = effect.sound_near, .far = effect.sound_far });
            }
            shown->run.forget_sounds();
        }
    }

    void draw_park_particles(render::Device* device, ParkParticles* particles, glm::mat4 view_projection, glm::vec3 eye, glm::vec3 target, const render::SceneLight* light)
    {
        if (!particles->library || !particles->added || !particles->mixed)
            return;
        const glm::vec3 forward = glm::normalize(target - eye);
        const glm::vec3 right = glm::normalize(glm::cross(glm::vec3(0, 1, 0), forward));
        const glm::vec3 up = glm::cross(forward, right);
        // shortcut: mixed particles (smoke, spray) take the light from above only, no sun or lamps; upgrade
        // with lit particles if smoke looks flat by day.
        const f32 dim = std::clamp(std::max({ light->sky.r, light->sky.g, light->sky.b }) + std::max(light->sun_direction.y, 0.0f) * std::max({ light->sun.r, light->sun.g, light->sun.b }), 0.05f, 1.0f);

        // One batch per atlas and blending; mixed ones farthest first.
        for (ParkParticles::Batch& batch : particles->batches)
        {
            batch.distances.clear();
            batch.quads.clear();
        }
        const particles::Sprite* last_sprite = nullptr;
        ParkParticles::Batch* into = nullptr;
        for (const auto* list : { &particles->shown, &particles->fired })
            for (const ParkParticles::Shown& shown : *list)
            {
                if (!shown.awake)
                    continue;
                const particles::ParticleArrays& live = shown.run.particles();
                for (usize i = 0; i < live.count(); ++i)
                {
                    const particles::Sprite* sprite = shown.sprites[live.kind[i]];
                    if (live.age[i] < 0 || sprite == nullptr || sprite->frames.empty())
                        continue;
                    if (sprite != last_sprite)
                    {
                        // Kept in the order the batches are drawn in, by atlas then blending.
                        const auto key = [](const ParkParticles::Batch& b) { return std::pair { b.atlas, b.blended }; };
                        const std::pair wanted { std::string_view(sprite->atlas), sprite->blended };
                        auto at = std::ranges::lower_bound(particles->batches, wanted, { }, key);
                        if (at == particles->batches.end() || key(*at) != wanted)
                        {
                            const auto atlas = particles->atlases.find(sprite->atlas);
                            at = particles->batches.insert(at, { .atlas = sprite->atlas, .blended = sprite->blended, .texture = atlas != particles->atlases.end() ? atlas->second : render::TextureHandle { } });
                        }
                        last_sprite = sprite;
                        into = &*at;
                    }
                    // shortcut: no trails or taller drawing yet (BurnLength, UpScale); upgrade when fireworks are
                    // compared with the original.
                    const particles::Look look = particles::look(&shown.run.effect(), &live, i);
                    // Added sprites (fire, sparks) are only their colour; their opacity curve is left at 0.
                    if (look.size <= 0 || (sprite->blended ? look.colour.a <= 0 : glm::vec3(look.colour) == glm::vec3(0.0f)))
                        continue;
                    const auto& f = sprite->frames[sprite->frame(live.age[i], live.roll[i] / 6.2832f)];
                    const f32 half = look.size * shown.size / 2;
                    glm::vec3 across = (right * std::cos(live.roll[i]) + up * std::sin(live.roll[i])) * half;
                    glm::vec3 along = (up * std::cos(live.roll[i]) - right * std::sin(live.roll[i])) * half;
                    // Stretched ones (drops of a fountain's stream) lie along their motion as the eye sees it.
                    if (const glm::vec3 seen = (look.stretch - forward * glm::dot(look.stretch, forward)) * shown.size; glm::dot(seen, seen) > 1e-8f)
                    {
                        const glm::vec3 way = glm::normalize(seen);
                        along = way * (half + glm::length(seen) / 2);
                        across = glm::cross(forward, way) * half;
                    }
                    const glm::vec3 p = live.position[i];
                    const glm::vec4 c = sprite->blended ? glm::vec4(glm::vec3(look.colour) * dim, look.colour.a) : glm::vec4(glm::vec3(look.colour), 1.0f);
                    const Corner a { p - across - along, c, { f[0], f[3] } };
                    const Corner b { p + across - along, c, { f[2], f[3] } };
                    const Corner d { p + across + along, c, { f[2], f[1] } };
                    const Corner e { p - across + along, c, { f[0], f[1] } };
                    into->distances.push_back(glm::distance(p, eye));
                    into->quads.push_back({ a, b, d, a, d, e });
                }
            }
        for (ParkParticles::Batch& batch : particles->batches)
        {
            if (batch.quads.empty() || !batch.texture)
                continue;
            if (batch.blended)
                std::ranges::sort(std::views::zip(batch.distances, batch.quads), std::greater { }, [](const auto& q) { return std::get<0>(q); });
            const auto vertices = device->allocate_transient(std::as_bytes(std::span(batch.quads)));
            if (!vertices)
                continue;
            render::DrawCommand draw;
            draw.pipeline = batch.blended ? particles->mixed : particles->added;
            draw.vertices = *vertices;
            draw.count = static_cast<u32>(batch.quads.size() * 6);
            draw.transform = view_projection;
            draw.texture = batch.texture;
            draw.filter = render::Filter::Linear;
            device->draw(draw);
        }
    }

    void destroy_park_particles(render::Device* device, ParkParticles* particles)
    {
        for (const render::PipelineHandle p : { particles->added, particles->mixed })
            if (p)
                device->destroy_pipeline(p);
        for (const auto& [name, texture] : particles->atlases)
            device->destroy_texture(texture);
        *particles = { };
    }

} // namespace rct3::scene::park
