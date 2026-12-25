// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/simulation.hpp"

#include "core/types.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rct3::particles
{

    namespace
    {

        using units::kGravity;
        constexpr f32 kTau = 2 * std::numbers::pi_v<f32>;

        f32 fraction(random::RandomState* r)
        {
            return static_cast<f32>(random::unit(r));
        }

        /// A point evenly spread in the ball of radius 1.
        glm::vec3 in_ball(random::RandomState* r)
        {
            const f32 z = 2 * fraction(r) - 1;
            const f32 a = kTau * fraction(r);
            const f32 across = std::sqrt(std::max(0.0f, 1 - z * z));
            return glm::vec3(across * std::cos(a), across * std::sin(a), z) * std::cbrt(fraction(r));
        }

        /// A point evenly spread in the disc of radius 1 across `up`.
        glm::vec3 in_disc(random::RandomState* r, glm::vec3 up)
        {
            const glm::vec3 side = glm::normalize(glm::cross(up, std::abs(up.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
            const glm::vec3 other = glm::cross(up, side);
            const f32 a = kTau * fraction(r);
            return (side * std::cos(a) + other * std::sin(a)) * std::sqrt(fraction(r));
        }

        /// The share of `emitter`'s particles due by `t` of its owner's life.
        f32 due(const Emitter* emitter, f32 t)
        {
            if (emitter->end <= emitter->start)
                return t >= emitter->start ? 1.0f : 0.0f;
            return std::clamp((t - emitter->start) / (emitter->end - emitter->start), 0.0f, 1.0f);
        }

    } // namespace

    Look look(const Effect* effect, const ParticleArrays* particles, usize i)
    {
        const Particle& kind = effect->particles[particles->kind[i]];
        const f32 t = std::clamp(particles->age[i] / particles->life[i], 0.0f, 1.0f);
        glm::vec4 colour { kind.colour[0].at(t), kind.colour[1].at(t), kind.colour[2].at(t), kind.colour[3].at(t) };
        if (kind.tinted)
            colour *= effect->tint;
        return { colour, std::lerp(kind.start_size, kind.end_size, t) * particles->scale[i], kind.stretch > 0 ? particles->velocity[i] * kind.stretch : glm::vec3(0.0f) };
    }

    Glow glow(const Effect* effect, const ParticleArrays* particles, std::span<const Sprite* const> sprites)
    {
        // A busy burst has thousands of sparks: an even spread of some of them stands for the rest.
        const usize stride = std::max<usize>(1, (particles->count() + kGlowSamples - 1) / kGlowSamples);
        glm::vec3 sum { 0.0f };
        glm::vec3 weighted { 0.0f };
        f32 weights = 0;
        for (usize i = 0; i < particles->count(); i += stride)
        {
            const usize kind = particles->kind[i];
            if (particles->age[i] < 0 || kind >= sprites.size() || sprites[kind] == nullptr || sprites[kind]->blended)
                continue;
            const glm::vec3 c = glm::max(glm::vec3(look(effect, particles, i).colour), glm::vec3(0.0f));
            const f32 w = c.r + c.g + c.b;
            sum += c;
            weighted += particles->position[i] * w;
            weights += w;
        }
        if (weights <= 0)
            return { };
        return { .position = weighted / weights, .colour = sum * static_cast<f32>(stride) };
    }

    EffectRun::EffectRun(const Effect* effect, random::RandomState random, bool loops, usize capacity, f32 strength, f32 scale)
        : effect_(effect)
        , random_(random)
        , loops_(loops)
        , capacity_(capacity)
        , strength_(strength)
        , scale_(scale)
        , root_emitted_(effect->roots.size(), 0.0f)
    {
        for (const Particle& p : effect->particles)
            widest_ = std::max(widest_, p.emitters.size());
        life_ = effect->lifetime * (1 - fraction(&random_) * effect->lifetime_random);
    }

    void EffectRun::place(glm::vec3 position, glm::mat3 axes, glm::vec3 velocity)
    {
        // shortcut: carried particles follow the run's move but not its turn, upgrade if turning rides show it
        const glm::vec3 moved = position - position_;
        for (usize i = 0; i < live_.count(); ++i)
            if (live_.relative[i] != 0)
                live_.position[i] += moved;
        position_ = position;
        axes_ = axes;
        velocity_ = velocity;
    }

    void EffectRun::advance(f32 seconds)
    {
        constexpr f32 dt = 1 / kParticleSteps;
        pending_ += seconds;
        // A long pause (a dragged window, a slow frame) does not replay everything it missed.
        pending_ = std::min(pending_, 0.25f);
        for (; pending_ >= dt; pending_ -= dt)
            step(dt);
    }

    f32 EffectRun::emit(const Emitter* emitter, f32 emitted, f32 age, f32 life, glm::vec3 position, glm::vec3 velocity)
    {
        if (!emitter->particle || life <= 0)
            return emitted;
        const f32 count = static_cast<f32>(emitter->count) * (emitter->count_scaled ? effect_->strength * strength_ : 1.0f);
        const f32 target = std::floor(count * due(emitter, age / life));
        const Particle& kind = effect_->particles[*emitter->particle];
        for (; emitted < target; ++emitted)
        {
            // shortcut: a full pool drops new particles, upgrade to recycling the oldest if effects thin out
            if (live_.count() >= capacity_)
                return target;
            // The emitter turns over its owner's life; its up is where its particles head.
            const glm::vec3 angles = emitter->spin_offset + emitter->spin_rate * age;
            const glm::quat turn = glm::angleAxis(angles.z, glm::vec3(0, 0, 1)) * glm::angleAxis(angles.y, glm::vec3(0, 1, 0)) * glm::angleAxis(angles.x, glm::vec3(1, 0, 0));
            const glm::vec3 up = glm::normalize(axes_ * (turn * glm::vec3(0, 1, 0)));
            // One draw a statement: within one expression C++ leaves their order open, and a seed must replay.
            const glm::vec3 place_ball = in_ball(&random_);
            const glm::vec3 place_disc = in_disc(&random_, up);
            const glm::vec3 speed_ball = in_ball(&random_);
            const glm::vec3 speed_disc = in_disc(&random_, up);
            live_.position.push_back(position + (place_ball * emitter->position_random + place_disc * emitter->position_circle) * scale_);
            live_.velocity.push_back((up * emitter->speed + speed_ball * emitter->speed_random + speed_disc * emitter->speed_circle) * scale_ + velocity * emitter->parent_speed);
            live_.age.push_back(-fraction(&random_) * emitter->time_random * life);
            live_.life.push_back(std::max(kind.lifetime * (1 - fraction(&random_) * kind.lifetime_random), 1 / kParticleSteps));
            live_.scale.push_back(1 - fraction(&random_) * kind.size_random);
            live_.roll.push_back(kTau * fraction(&random_));
            live_.kind.push_back(static_cast<u32>(*emitter->particle));
            live_.relative.push_back(emitter->relative ? 1 : 0);
            emitted_.resize(live_.count() * widest_, 0.0f);
            std::fill(emitted_.end() - static_cast<std::ptrdiff_t>(widest_), emitted_.end(), 0.0f);
        }
        return emitted;
    }

    void EffectRun::step(f32 dt)
    {
        // The run's own emitters, and its own sound as it starts.
        if (age_ == 0 && !effect_->sound.empty())
            heard_.push_back({ .position = position_ });
        if (age_ < life_)
        {
            const f32 after = std::min(age_ + dt, life_);
            for (usize i = 0; i < effect_->roots.size(); ++i)
                root_emitted_[i] = emit(&effect_->emitters[effect_->roots[i]], root_emitted_[i], after, life_, position_, velocity_);
            age_ += dt;
            if (age_ >= life_ && loops_)
            {
                age_ = 0;
                life_ = effect_->lifetime * (1 - fraction(&random_) * effect_->lifetime_random);
                std::ranges::fill(root_emitted_, 0.0f);
            }
        }

        // Particles: age, move, emit, die. Ones born this step are moved from the next.
        const usize count = live_.count();
        const glm::vec3 down(0, -kGravity.value, 0);
        const usize sounds_before = heard_.size();
        for (usize i = 0; i < count; ++i)
        {
            const bool unborn = live_.age[i] <= 0;
            live_.age[i] += dt;
            if (live_.age[i] <= 0)
                continue;
            const Particle& kind = effect_->particles[live_.kind[i]];
            if (unborn && !kind.sound.empty() && std::none_of(heard_.begin() + static_cast<std::ptrdiff_t>(sounds_before), heard_.end(), [&](const Heard& h) { return h.particle == live_.kind[i]; }))
                heard_.push_back({ .position = live_.position[i], .particle = live_.kind[i] });
            live_.velocity[i] += down * kind.gravity * scale_ * dt;
            live_.velocity[i] *= std::max(0.0f, 1 - kind.drag * dt);
            live_.position[i] += live_.velocity[i] * dt;
            live_.roll[i] += kind.roll * dt;
            for (usize e = 0; e < kind.emitters.size(); ++e)
                emitted_[i * widest_ + e] = emit(&effect_->emitters[kind.emitters[e]], emitted_[i * widest_ + e], std::min(live_.age[i], live_.life[i]), live_.life[i], live_.position[i], live_.velocity[i]);
        }
        // Dead ones are replaced by the last, in every array, counters too.
        const auto replace = [&](auto& field, usize i) {
            field[i] = field.back();
            field.pop_back();
        };
        for (usize i = 0; i < live_.count();)
        {
            if (live_.age[i] < live_.life[i])
            {
                ++i;
                continue;
            }
            std::copy_n(emitted_.end() - static_cast<std::ptrdiff_t>(widest_), widest_, emitted_.begin() + static_cast<std::ptrdiff_t>(i * widest_));
            emitted_.resize((live_.count() - 1) * widest_);
            replace(live_.position, i);
            replace(live_.velocity, i);
            replace(live_.age, i);
            replace(live_.life, i);
            replace(live_.scale, i);
            replace(live_.roll, i);
            replace(live_.kind, i);
            replace(live_.relative, i);
        }
    }

} // namespace rct3::particles
