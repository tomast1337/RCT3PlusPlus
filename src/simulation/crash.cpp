// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/crash.hpp"

#include "assets/embedded_files.hpp"
#include "config/json_text.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "math/portable.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <type_traits>

namespace rct3::simulation
{

    namespace
    {
        using units::kGravity;
        constexpr std::string_view kTuningPath = "simulation/coaster_crashes.json";
    } // namespace

    std::array<std::tuple<std::string_view, std::string_view, std::variant<f32*, i32*>>, 36> crash_tuning_fields(CrashTuning* t)
    {
        return { {
            { "wreck", "burns", &t->burns.value },
            { "wreck", "tumble", &t->tumble.value },
            { "wreck", "flight_most", &t->flight_most.value },
            { "wreck", "step", &t->step.value },
            { "wreck", "bounce_kept", &t->bounce_kept },
            { "wreck", "bounce_skid", &t->bounce_skid },
            { "wreck", "landings", &t->landings },
            { "body", "thud", &t->thud.value },
            { "body", "settles", &t->settles.value },
            { "body", "tumbles_most", &t->tumbles_most.value },
            { "body", "body_share", &t->body_share },
            { "body", "car_width", &t->car_width.value },
            { "body", "car_height", &t->car_height.value },
            { "body", "car_weight", &t->car_weight.value },
            { "body", "car_grip", &t->car_grip },
            { "body", "car_drag", &t->car_drag.value },
            { "body", "water_drag", &t->water_drag.value },
            { "body", "jitter", &t->jitter.value },
            { "body", "turn_measured", &t->turn_measured.value },
            { "body", "clear", &t->clear.value },
            { "body", "clear_slowest", &t->clear_slowest.value },
            { "body", "knocks_over", &t->knocks_over.value },
            { "body", "person_middle", &t->person_middle.value },
            { "people", "scatter", &t->scatter.value },
            { "people", "seen", &t->seen.value },
            { "people", "blast", &t->blast.value },
            { "people", "blown", &t->blown.value },
            { "people", "lofted", &t->lofted.value },
            { "people", "blown_least", &t->blown_least },
            { "people", "blast_push", &t->blast_push.value },
            { "people", "blast_below", &t->blast_below.value },
            { "people", "knocked", &t->knocked.value },
            { "people", "falling", &t->falling.value },
            { "people", "forgotten", &t->forgotten.value },
            { "people", "big_blast_reach", &t->big_blast_reach },
            { "people", "big_blast_push", &t->big_blast_push },
        } };
    }

    std::expected<CrashTuning, std::string> parse_crash_tuning(std::string_view json, const CrashTuning* base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        CrashTuning out = *base;
        const auto fields = crash_tuning_fields(&out);
        for (const auto& [group, entries] : root->items())
        {
            if (group == "about")
                continue;
            if (!entries.is_object())
                return std::unexpected(std::format("{} is not an object", group));
            for (const auto& [name, entry] : entries.items())
            {
                const auto field = std::ranges::find_if(fields, [&](const auto& f) { return std::get<0>(f) == group && std::get<1>(f) == name; });
                if (field == fields.end())
                    return std::unexpected(std::format("no {} {}", group, name));
                // Each is a number, or an object holding it as `value` beside a note.
                config::Json value = entry;
                if (entry.is_object())
                    value = entry.value("value", config::Json());
                if (!value.is_number())
                    return std::unexpected(std::format("{} {} is not a number", group, name));
                std::visit([&](auto* into) { *into = value.get<std::remove_pointer_t<decltype(into)>>(); }, std::get<2>(*field));
            }
        }
        return out;
    }

    const CrashTuning& builtin_crash_tuning()
    {
        // Parsed once: the embedded file never changes while the program runs.
        static const CrashTuning tuning = [] {
            const auto file = assets::embedded_file(kTuningPath);
            const CrashTuning none { };
            std::expected<CrashTuning, std::string> parsed = std::unexpected(std::string("not built in"));
            if (file)
                parsed = parse_crash_tuning(assets::as_text(*file), &none);
            if (!parsed)
                logging::logger("simulation").error("coaster crashes: {}", parsed.error());
            return parsed.value_or(none);
        }();
        return tuning;
    }

    WreckEvent fly(Wreck* w, f32 seconds, const WreckSurroundings* around, const CrashTuning* tuning)
    {
        WreckEvent event = WreckEvent::None;
        if (w->body && w->state == WreckState::Flying)
        {
            physics::Body& body = *w->body;
            physics::Surroundings meets = around->bodies;
            if (!meets.ground)
                meets.ground = physics::level_ground(0);
            const bool dry = !body.wet;
            physics::advance(&body, { seconds }, &meets);
            w->flying.value += seconds;
            const physics::Frame now = physics::frame_of(&body);
            w->at = now.at;
            w->velocity = physics::velocity_of(&body);
            w->turned = now.turn * glm::conjugate(w->start.turn);
            if (body.hit >= tuning->thud)
            {
                ++w->landings;
                body.hit = { };
                event = WreckEvent::Bounced;
            }
            if (dry && body.wet && !w->splash && meets.water)
                w->splash = glm::vec3 { w->at.x, meets.water({ w->at.x, w->at.z }).value_or(w->at.y), w->at.z };
            if (body.still >= tuning->settles || w->flying >= tuning->tumbles_most)
            {
                w->state = WreckState::Burning;
                body.before = now; // It lies where it is drawn from now on
                event = WreckEvent::BlewUp;
            }
            return event;
        }
        const f32 most = tuning->step.value;
        const i32 steps = static_cast<i32>(std::ceil(seconds / most));
        for (i32 step = 0; step < steps && w->state != WreckState::Gone; ++step)
        {
            const f32 dt = std::min(seconds - static_cast<f32>(step) * most, most);
            if (w->state == WreckState::Burning)
            {
                w->burnt.value += dt;
                if (w->burnt >= tuning->burns)
                {
                    w->state = WreckState::Gone;
                    event = WreckEvent::Vanished;
                }
                continue;
            }
            w->velocity.y -= kGravity.value * dt;
            w->at += w->velocity * dt;
            if (const f32 turn = glm::length(w->spin); turn > 0)
                w->turned = glm::normalize(math::angle_axis(turn * dt, w->spin / turn) * w->turned);
            w->flying.value += dt;
            const f32 ground = around->ground ? around->ground({ w->at.x, w->at.z }) : 0.0f;
            bool blown = w->flying >= tuning->flight_most || (around->struck && around->struck(w->at));
            if (w->at.y <= ground && w->velocity.y < 0)
            {
                w->at.y = ground;
                blown = blown || ++w->landings >= tuning->landings;
                w->velocity = { w->velocity.x * tuning->bounce_skid, -w->velocity.y * tuning->bounce_kept, w->velocity.z * tuning->bounce_skid };
                w->spin *= tuning->bounce_skid;
                event = WreckEvent::Bounced;
            }
            if (blown)
            {
                w->state = WreckState::Burning;
                w->velocity = { };
                w->spin = { };
                w->at.y = std::max(w->at.y, ground);
                event = WreckEvent::BlewUp;
            }
        }
        return event;
    }

    glm::mat4 wrecked(const Wreck* w, const glm::mat4* place, f32 share)
    {
        if (w->state == WreckState::Gone)
            return glm::mat4(0.0f);
        if (w->body)
            return physics::drawn(&*w->body, share) * glm::mat4_cast(glm::conjugate(w->start.turn)) * glm::translate(glm::mat4(1.0f), -w->start.at) * *place;
        const glm::vec3 left((*place)[3]);
        return glm::translate(glm::mat4(1.0f), left + w->at - w->from) * glm::mat4_cast(w->turned) * glm::translate(glm::mat4(1.0f), -left) * *place;
    }

    glm::vec2 slope(const std::function<f32(glm::vec2)>& ground, glm::vec2 at)
    {
        constexpr f32 kReach = 0.1f; ///< Chosen by eye: how far either side of the point the ground is measured
        if (!ground)
            return { };
        // Of the rise towards each side, the gentler, so a cliff edge beside the point is not taken for a slope.
        const f32 here = ground(at);
        const auto rise = [&](glm::vec2 way) {
            const f32 ahead = ground(at + way * kReach) - here;
            const f32 behind = here - ground(at - way * kReach);
            return (std::abs(ahead) < std::abs(behind) ? ahead : behind) / kReach;
        };
        return { rise({ 1, 0 }), rise({ 0, 1 }) };
    }

} // namespace rct3::simulation
