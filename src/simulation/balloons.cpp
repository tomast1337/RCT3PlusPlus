// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/balloons.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "logging/log.hpp"
#include "simulation/components.hpp"
#include "simulation/guests.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"

#include <array>
#include <cmath>
#include <format>
#include <numbers>
#include <utility>

namespace rct3::simulation
{

    std::expected<BalloonTuning, std::string> parse_balloon_tuning(std::string_view json, const BalloonTuning* base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        BalloonTuning out = *base;
        // Each value is an object with its number under "value", beside notes on what it does and its unit.
        const auto read = [&](std::string_view name, f32* to) -> bool {
            const auto found = root->find(name);
            if (found == root->end())
                return true;
            if (!found->is_object() || !found->contains("value") || !(*found)["value"].is_number())
                return false;
            *to = (*found)["value"].get<f32>();
            return true;
        };
        f32 every = out.letting_go.value > 0 ? static_cast<f32>(1 / out.letting_go.value) : 0;
        const std::array<std::pair<std::string_view, f32*>, 9> values { {
            { "letting_go_every", &every },
            { "hand", &out.hand.value },
            { "rise", &out.rise.value },
            { "drift", &out.drift.value },
            { "sway", &out.sway.value },
            { "sway_time", &out.sway_time.value },
            { "gone", &out.gone.value },
            { "startled", &out.startled.value },
            { "look", &out.look.value },
        } };
        for (const auto& [name, to] : values)
            if (!read(name, to))
                return std::unexpected(std::format("{} has no number value", name));
        out.letting_go = every > 0 ? units::Frequency::every({ every }) : units::Frequency { };
        return out;
    }

    const BalloonTuning& builtin_balloon_tuning()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const BalloonTuning tuning = [] {
            const BalloonTuning none { };
            const auto file = assets::embedded_file("simulation/balloons.json");
            auto parsed = file ? parse_balloon_tuning(assets::as_text(*file), &none) : std::unexpected(std::string("not built in"));
            if (!parsed)
                logging::logger("simulation").error("balloons: {}", parsed.error());
            return parsed.value_or(none);
        }();
        return tuning;
    }

    std::optional<entt::entity> let_balloon_go(SimWorld* world, entt::entity guest)
    {
        entt::registry& r = world->registry;
        const auto* held = r.try_get<Balloon>(guest);
        const auto* pose = r.try_get<Pose>(guest);
        if (held == nullptr || pose == nullptr)
            return std::nullopt;
        const BalloonTuning& k = world->balloons;
        // Off on a way of its own, at up to the drift.
        auto& dice = r.get_or_emplace<Dice>(guest).state;
        const f32 way = static_cast<f32>(random::between(&dice, 0.0, 2 * std::numbers::pi));
        const f32 pace = k.drift.value * static_cast<f32>(random::between(&dice, 0.5, 1.0));
        const glm::vec3 at = pose->position + glm::vec3(0, k.hand.value, 0);
        const entt::entity e = r.create();
        r.emplace<LooseBalloon>(e, LooseBalloon { .symbol = held->symbol, .colour = held->colour, .drift = glm::vec2(std::cos(way), std::sin(way)) * pace, .from = { at.y } });
        r.emplace<Pose>(e, Pose { .position = at, .was = at });
        r.remove<Balloon>(guest);
        return e;
    }

    bool pop_balloon(SimWorld* world, entt::entity balloon)
    {
        entt::registry& r = world->registry;
        if (!r.valid(balloon) || !r.all_of<LooseBalloon, Pose>(balloon))
            return false;
        const BalloonTuning& k = world->balloons;
        const glm::vec3 at = r.get<Pose>(balloon).position;
        // Guests near it, on their feet and not busy with something else, turn to look up at it.
        for (const entt::entity g : sorted(r.view<const Visitor, const Pose, const Errand>(entt::exclude<Gesture>)))
        {
            const Pose& pose = r.get<Pose>(g);
            if (glm::distance(pose.position, at) > k.startled.value)
                continue;
            const ErrandKind kind = r.get<Errand>(g).kind;
            if (kind != ErrandKind::Wandering && kind != ErrandKind::Heading && kind != ErrandKind::Following && kind != ErrandKind::Waiting)
                continue;
            r.emplace<Gesture>(g, Gesture { .kind = GestureKind::LookRound, .left = k.look });
        }
        r.destroy(balloon);
        return true;
    }

    void step_balloons(SimWorld* world, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;
        const BalloonTuning& k = world->balloons;
        constexpr f32 dt = kTickSeconds;
        phase->emplace("Balloons");

        // 1. Guests walking with a balloon now and then let it go. Only they roll for it, so a park without
        // balloons draws nothing.
        std::vector<entt::entity>& holders = world->buffers.balloon_holders;
        sorted(r.view<const Balloon, const Errand, const Pose, Dice>(), &holders);
        const f64 chance = k.letting_go.value * dt;
        for (const entt::entity g : holders)
        {
            const ErrandKind kind = r.get<Errand>(g).kind;
            if (kind != ErrandKind::Wandering && kind != ErrandKind::Heading && kind != ErrandKind::Following)
                continue;
            if (random::chance(&r.get<Dice>(g).state, chance))
                (void)let_balloon_go(world, g);
        }

        // 2. Loose balloons rise and drift till they are out of sight.
        std::vector<entt::entity>& loose = world->buffers.loose_balloons;
        sorted(r.view<LooseBalloon, Pose>(), &loose);
        for (const entt::entity e : loose)
        {
            auto& balloon = r.get<LooseBalloon>(e);
            auto& pose = r.get<Pose>(e);
            pose.was = pose.position;
            pose.position += glm::vec3(balloon.drift.x * dt, k.rise.value * dt, balloon.drift.y * dt);
            balloon.age.value += dt;
            if (pose.position.y - balloon.from.value >= k.gone.value)
                r.destroy(e);
        }
    }

    glm::vec3 balloon_place(const SimWorld* world, entt::entity balloon, f32 seconds)
    {
        const entt::registry& r = world->registry;
        const auto& loose = r.get<LooseBalloon>(balloon);
        const Pose drawn = between_steps(&r.get<Pose>(balloon), seconds / kTickSeconds);
        const BalloonTuning& k = world->balloons;
        if (k.sway_time.value <= 0 || glm::length(loose.drift) == 0)
            return drawn.position;
        // It swings across its way, as a weight on a string does.
        const f32 swing = k.sway.value * std::sin((loose.age.value + seconds) * 2 * std::numbers::pi_v<f32> / k.sway_time.value);
        const glm::vec2 across = glm::normalize(glm::vec2(-loose.drift.y, loose.drift.x)) * swing;
        return drawn.position + glm::vec3(across.x, 0, across.y);
    }

} // namespace rct3::simulation
