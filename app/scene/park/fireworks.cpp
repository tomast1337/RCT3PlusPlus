// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/fireworks.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/object/mesh.hpp"
#include "park/object/pick.hpp"
#include "save/save_file.hpp"
#include "scene/park/scene.hpp"
#include "simulation/day_clock.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {
        /// Chosen by eye: how long a display runs on after its last shot, while the last bursts fade.
        constexpr units::Seconds kAfterLastShot { 8 };
        /// Chosen by eye: how high over its launchers a display's view takes in, and how far down it looks.
        constexpr units::Distance kShowHeight { 60 };
        constexpr units::Radians kShowPitch { 0.2f };
        constexpr f32 kMinutesPerDay = simulation::kHoursPerDay * 60;
        constexpr units::Distance kJetRadius { 0.06f }; ///< Chosen by eye: a show jet's stream at the nozzle, thinner than a cannon's
        constexpr f32 kJetBreakup = 0.7f;               ///< Chosen by eye: how much it breaks into spray as it falls
        constexpr units::Seconds kJetLinger { 0.5f };   ///< Its drops live this much past coming down to the nozzle's height
        /// How often a drawing laser's beam leaves a spot: one every few points of the shipped drawings (600 to 900 points
        /// traced in 1.2 s), close enough that the spots join into lines.
        constexpr units::Seconds kSpotStep { 0.005f };
        constexpr units::Seconds kSpotLife { 3 }; ///< Chosen by eye: how long a spot glows, so a whole picture shows at once

        /// Where launcher `launcher` of the display stands, by its place in the park's objects; none once it is gone.
        std::optional<usize> launcher_object(const std::vector<save::model::PlacedObject>* objects, const particles::Launcher* launcher)
        {
            if (!launcher->placed)
                return std::nullopt;
            const auto o = std::ranges::find(*objects, *launcher->placed, &save::model::PlacedObject::id);
            if (o == objects->end())
                return std::nullopt;
            return static_cast<usize>(o - objects->begin());
        }

        /// How far a beam from launcher object `launcher` along `ray` reaches, at most `length`: to the first ground or
        /// scenery in its way. A box the tube stands inside is met at once and does not stop it.
        f32 beam_reach(const ParkScene* scene, usize launcher, rct3::park::Ray ray, f32 length)
        {
            f32 reach = rct3::park::object::ground_hit(ray, &scene->grid, length).value_or(length);
            if (const auto hit = rct3::park::object::pick_object(ray, scene->pick_boxes, &scene->grid, [&](usize i) { return i != launcher && i < scene->objects.size() && !scene->objects[i].hidden; }); hit && hit->distance > 0)
                reach = std::min(reach, hit->distance);
            return reach;
        }

        glm::mat4 object_place(const ParkScene* scene, usize i)
        {
            if (i < scene->places.transforms.size())
                return scene->places.transforms[i];
            const auto model = scene->models.find(rct3::park::object::model_ref(&scene->objects[i]));
            return rct3::park::object::placed_transform(&scene->objects[i], model != scene->models.end() ? &model->second : nullptr, &scene->grid, &scene->fitted);
        }

        /// Where launcher object `i` shoots from by tube `tube`, pointing the way the tube does turned by `aim`.
        rct3::park::object::PlacedEffect tube_of(const ParkScene* scene, usize i, usize tube, particles::Aim aim)
        {
            const rct3::park::object::ObjectModel* model = i < scene->places.models.size() ? scene->places.models[i] : nullptr;
            const rct3::park::object::ObjectModel none { };
            const auto mat4_2 = object_place(scene, i);
            rct3::park::object::PlacedEffect from = rct3::park::object::launch_point(&mat4_2, &(model != nullptr ? *model : none), tube);
            from.axes = particles::aimed(from.axes[1], aim);
            return from;
        }

        /// How far display `display` has run; 0 when it does not play.
        f32 run_seconds(const ParkFireworks* fireworks, usize display)
        {
            const auto p = std::ranges::find(fireworks->playing, display, &ParkFireworks::Playing::display);
            return p != fireworks->playing.end() ? p->run.seconds : 0.0f;
        }

        /// The aim now of the launcher shot `shot` of display `display` fires from.
        particles::Aim aim_now(const ParkFireworks* fireworks, usize display, usize shot)
        {
            const particles::Display& d = fireworks->displays[display];
            return particles::aim_at(&d.launchers[d.shots[shot].launcher], run_seconds(fireworks, display));
        }

        /// A curve's value, 0 when it has no points.
        f32 value_at(const particles::Curve* curve, f32 t)
        {
            return curve->values.empty() ? 0.0f : curve->at(t);
        }

        void fire(ParkScene* scene, usize which, const particles::Shot* shot)
        {
            const particles::Display& display = scene->fireworks.displays[which];
            const auto i = launcher_object(&scene->objects, &display.launchers[shot->launcher]);
            if (!i)
                return;
            const auto tube = static_cast<usize>(std::max(shot->tube, 0));
            const auto index = static_cast<usize>(shot - display.shots.data());
            const particles::Aim aim = aim_now(&scene->fireworks, which, index);
            // Lasers and jets keep to the display's clock, as in the game: one goes on from its time in the show, not
            // from the frame that fired it, so a show loaded part way through has them where they would be.
            const f32 shot_at = scene->park_clock - (run_seconds(&scene->fireworks, which) - shot->seconds);
            if (shot->kind == particles::ShotKind::Laser)
            {
                if (shot->laser && shot->laser->seconds > 0)
                    scene->fireworks.lasers.push_back({ .display = which, .shot = index, .object = save::model::PlacedObjectIndex { *i }, .tube = tube, .shot_at = shot_at });
                return;
            }
            if (shot->kind == particles::ShotKind::WaterJet)
            {
                if (!shot->jet || shot->jet->seconds <= 0)
                    return;
                const auto& speeds = shot->jet->pressure.values;
                // Its drops live long enough to come down from the highest it shoots, and a little to splash.
                const f32 highest = speeds.empty() ? 0.0f : std::ranges::max(speeds);
                const f32 life = 2 * highest / units::kGravity.value + kJetLinger.value;
                // The pattern's widening, near 1, is read as what the stream's width is multiplied by each second.
                const f32 spread = kJetRadius.value * std::max(value_at(&shot->jet->widening, 0) - 1, 0.0f);
                scene->jets.push_back(ParkScene::Jet { .object = save::model::PlacedObjectIndex { *i }, .water = rct3::park::water::WaterJet(life, kJetRadius.value, spread, kJetBreakup), .pattern = shot->jet, .shot_at = shot_at, .tube = tube, .launcher = shot->launcher, .aim = aim, .display = which });
                return;
            }
            const rct3::park::object::PlacedEffect from = tube_of(scene, *i, tube, aim);
            if (!fire_park_particles(&scene->particles, shot->effect, from.position, from.axes[1]))
                logging::logger("fireworks").debug("no firework effect {}", shot->effect);
        }

    } // namespace

    void load_park_fireworks(render::Device* device, ParkScene* scene, const save::SaveFile* file, std::optional<std::span<const particles::Display>> saved)
    {
        ParkFireworks& fireworks = scene->fireworks;
        destroy_park_fireworks(device, &fireworks);
        constexpr std::array kAttributes {
            render::VertexAttribute { 0, render::VertexFormat::Float3, offsetof(ParkFireworks::BeamCorner, position) },
            render::VertexAttribute { 1, render::VertexFormat::Float4, offsetof(ParkFireworks::BeamCorner, colour) },
        };
        if (auto made = device->create_pipeline({ .shader = render::Shader::VertexColor, .layout = { sizeof(ParkFireworks::BeamCorner), kAttributes }, .blend = render::BlendMode::Add, .depth_write = false, .label = "laser beams" }))
            fireworks.beams = *made;
        else
            logging::logger("fireworks").warning("laser beams: {}", made.error());
        if (saved)
        {
            // Saved with the park's, after them.
            for (const particles::Display& d : *saved)
                (d.show != 0 ? fireworks.show_displays : fireworks.displays).push_back(d);
        }
        else if (auto displays = particles::read_park_displays(file))
        {
            fireworks.displays = std::move(*displays);
            if (auto shows = particles::read_show_displays(file))
                fireworks.show_displays = std::move(*shows);
        }
        else
        {
            logging::logger("fireworks").warning("the park's firework displays: {}", particles::to_string(displays.error()));
            return;
        }
        fireworks.played_today.assign(fireworks.displays.size(), 0);
        fireworks.posted_message.assign(fireworks.displays.size(), 0);
        for (usize i = 0; i < fireworks.displays.size(); ++i)
        {
            const particles::DisplayState state = fireworks.displays[i].state;
            fireworks.played_today[i] = state.played_today ? 1 : 0;
            fireworks.posted_message[i] = state.posted_message ? 1 : 0;
            if (state.playing_at)
                (void)start_park_display(scene, i, units::Seconds { *state.playing_at });
        }
    }

    std::vector<particles::Display> park_displays_to_save(const ParkFireworks* fireworks)
    {
        std::vector<particles::Display> displays = fireworks->displays;
        for (usize i = 0; i < displays.size(); ++i)
        {
            const auto p = std::ranges::find(fireworks->playing, i, &ParkFireworks::Playing::display);
            displays[i].state = { .played_today = fireworks->played_today[i] != 0, .posted_message = fireworks->posted_message[i] != 0, .playing_at = p != fireworks->playing.end() ? std::optional(p->run.seconds) : std::nullopt };
        }
        displays.insert(displays.end(), fireworks->show_displays.begin(), fireworks->show_displays.end());
        return displays;
    }

    void destroy_park_fireworks(render::Device* device, ParkFireworks* fireworks)
    {
        if (fireworks->beams)
            device->destroy_pipeline(fireworks->beams);
        *fireworks = { };
    }

    bool start_park_display(ParkScene* scene, usize display, units::Seconds from)
    {
        ParkFireworks& fireworks = scene->fireworks;
        if (display >= fireworks.displays.size())
            return false;
        std::erase_if(fireworks.playing, [&](const ParkFireworks::Playing& p) { return p.display == display; });
        std::erase_if(fireworks.lasers, [&](const ParkFireworks::Shining& l) { return l.display == display; });
        const particles::Display& d = fireworks.displays[display];
        glm::vec3 sum { 0.0f };
        usize standing = 0;
        for (const particles::Launcher& l : d.launchers)
            if (const auto i = launcher_object(&scene->objects, &l))
            {
                sum += glm::vec3(object_place(scene, *i)[3]);
                ++standing;
            }
        const u32 length = simulation::ticks(particles::display_seconds(&d) + kAfterLastShot.value);
        ParkFireworks::Playing& playing = fireworks.playing.emplace_back(ParkFireworks::Playing { .display = display, .run = { }, .centre = standing > 0 ? sum / static_cast<f32>(standing) : glm::vec3(0.0f), .ticks_left = length - std::min(length - 1, simulation::ticks(from.value)) });
        if (from.value > 0)
        {
            // The lasers and jets that would still be going on; the fireworks' bursts are over.
            for (const particles::Shot& shot : particles::advance_display(&playing.run, &d, from.value))
                if (shot.kind != particles::ShotKind::Firework)
                    fire(scene, display, &shot);
            (void)particles::advance_display(&playing.ticked, &d, from.value);
        }
        fireworks.played_today[display] = 1;
        logging::logger("fireworks").info("display {} starts at {:.1f} s, {} shots from {} launchers", d.name, from.value, d.shots.size(), standing);
        return true;
    }

    std::optional<rct3::park::ParkCamera> park_display_view(const ParkScene* scene, f32 yaw)
    {
        std::vector<glm::vec3> points;
        for (const ParkFireworks::Playing& p : scene->fireworks.playing)
            for (const particles::Launcher& l : scene->fireworks.displays[p.display].launchers)
                if (const auto i = launcher_object(&scene->objects, &l))
                {
                    const glm::vec3 at = object_place(scene, *i)[3];
                    points.push_back(at);
                    points.push_back(at + glm::vec3(0, kShowHeight.value, 0));
                }
        if (points.empty())
            return std::nullopt;
        return rct3::park::framed(points, yaw, kShowPitch.value);
    }

    std::vector<rct3::park::object::PlacedEffect> park_display_tubes(const ParkScene* scene, usize display)
    {
        std::vector<rct3::park::object::PlacedEffect> tubes;
        if (!std::ranges::contains(scene->fireworks.playing, display, &ParkFireworks::Playing::display))
            return tubes;
        for (const particles::Launcher& l : scene->fireworks.displays[display].launchers)
            if (const auto i = launcher_object(&scene->objects, &l))
                tubes.push_back(tube_of(scene, *i, 0, particles::aim_at(&l, run_seconds(&scene->fireworks, display))));
        return tubes;
    }

    void stop_park_display(ParkScene* scene)
    {
        scene->fireworks.playing.clear();
        scene->fireworks.lasers.clear();
        scene->fireworks.spots.clear();
    }

    void tick_park_fireworks(ParkScene* scene)
    {
        ParkFireworks& fireworks = scene->fireworks;
        entt::registry& r = scene->sim.registry;
        simulation::FireworkShow* show = r.ctx().find<simulation::FireworkShow>();
        if (show == nullptr)
            show = &r.ctx().emplace<simulation::FireworkShow>();
        show->playing.clear();
        show->ended.clear();
        show->shots.clear();
        for (ParkFireworks::Playing& p : fireworks.playing)
            if (--p.ticks_left == 0)
                show->ended.push_back(static_cast<u32>(p.display));
        std::erase_if(fireworks.playing, [](const ParkFireworks::Playing& p) { return p.ticks_left == 0; });
        std::erase_if(fireworks.lasers, [&](const ParkFireworks::Shining& l) { return !std::ranges::contains(fireworks.playing, l.display, &ParkFireworks::Playing::display); });
        if (fireworks.playing.empty())
            fireworks.spots.clear();
        const f32 minutes = scene->day_clock.time * kMinutesPerDay;
        for (usize i = 0; i < fireworks.displays.size(); ++i)
        {
            bool posted = fireworks.posted_message[i] != 0;
            const bool announces = particles::display_announces(&fireworks.displays[i], &posted, std::ranges::contains(fireworks.playing, i, &ParkFireworks::Playing::display), scene->park.date.month, minutes);
            bool played = fireworks.played_today[i] != 0;
            const bool starts = particles::display_starts(&fireworks.displays[i], &played, scene->park.date.month, minutes);
            fireworks.played_today[i] = played ? 1 : 0;
            // A start the clock came to without passing the time before it, as an always-night park's does from
            // its morning to its evening, is told of as it begins.
            if (announces || (starts && !posted))
                simulation::park::post(&scene->park.messages, { .text_key = std::string(kDisplayMessage), .subject_name = fireworks.displays[i].name });
            fireworks.posted_message[i] = posted || starts ? 1 : 0;
            if (starts)
                (void)start_park_display(scene, i);
        }
        constexpr std::array kSights { simulation::ShowSight::Firework, simulation::ShowSight::Laser, simulation::ShowSight::WaterJet }; // By particles::ShotKind
        for (ParkFireworks::Playing& p : fireworks.playing)
        {
            const particles::Display& d = fireworks.displays[p.display];
            show->playing.push_back(static_cast<u32>(p.display));
            for (const particles::Shot& shot : particles::advance_display(&p.ticked, &d, simulation::kTickSeconds))
                if (const auto i = launcher_object(&scene->objects, &d.launchers[shot.launcher]))
                    show->shots.push_back({ .at = glm::vec3(object_place(scene, *i)[3]), .sight = kSights.at(std::to_underlying(shot.kind)), .display = static_cast<u32>(p.display) });
        }
        if (show->playing.empty() && show->ended.empty())
            r.ctx().erase<simulation::FireworkShow>();
    }

    void update_park_fireworks(ParkScene* scene, units::Seconds park_time)
    {
        ParkFireworks& fireworks = scene->fireworks;
        for (usize p = 0; p < fireworks.playing.size(); ++p)
        {
            const usize which = fireworks.playing[p].display;
            for (const particles::Shot& shot : particles::advance_display(&fireworks.playing[p].run, &fireworks.displays[which], park_time.value))
                fire(scene, which, &shot);
        }
        // A drawing laser's beam leaves a spot where it lands on the ground, at the colour it shines then.
        for (ParkFireworks::Shining& shining : fireworks.lasers)
        {
            const particles::Laser& laser = *fireworks.displays[shining.display].shots[shining.shot].laser;
            if (laser.look != particles::LaserLook::Drawing || shining.object.value >= scene->objects.size())
                continue;
            const rct3::park::object::PlacedEffect from = tube_of(scene, shining.object.value, shining.tube, aim_now(&fireworks, shining.display, shining.shot));
            const f32 into = std::min(scene->park_clock - shining.shot_at, laser.seconds);
            for (; shining.traced + kSpotStep.value <= into; shining.traced += kSpotStep.value)
            {
                const f32 at = shining.traced + kSpotStep.value;
                particles::laser_beams(&laser, at, &fireworks.ways);
                if (fireworks.ways.empty())
                    continue;
                const glm::vec3 way = glm::normalize(from.axes * fireworks.ways.front());
                // A drawing laser always stops at the ground and scenery, whatever the Laser occlusion option says.
                const f32 hit = beam_reach(scene, shining.object.value, { .origin = from.position, .direction = way }, laser.power);
                if (hit >= laser.power)
                    continue;
                const f32 t = at / laser.seconds;
                const glm::vec3 light = glm::vec3(laser.colour[0].at(t), laser.colour[1].at(t), laser.colour[2].at(t)) * laser.colour[3].at(t);
                fireworks.spots.push_back({ .from = from.position, .at = from.position + way * hit, .light = light, .laid_at = scene->park_clock });
            }
        }
        std::erase_if(fireworks.spots, [&](const ParkFireworks::Spot& spot) { return scene->park_clock - spot.laid_at >= kSpotLife.value; });
        std::erase_if(fireworks.lasers, [&](const ParkFireworks::Shining& l) { return scene->park_clock - l.shot_at >= fireworks.displays[l.display].shots[l.shot].laser->seconds; });
        for (ParkScene::Jet& jet : scene->jets)
            if (jet.pattern && std::ranges::contains(fireworks.playing, jet.display, &ParkFireworks::Playing::display) && jet.launcher < fireworks.displays[jet.display].launchers.size())
                jet.aim = particles::aim_at(&fireworks.displays[jet.display].launchers[jet.launcher], run_seconds(&fireworks, jet.display));
        // The show's jets shoot as their patterns say, each from its start; past its end one is let be, and stops.
        for (ParkScene::Jet& jet : scene->jets)
        {
            const f32 into = scene->park_clock - jet.shot_at;
            if (!jet.pattern || into >= jet.pattern->seconds || jet.object.value >= scene->objects.size())
                continue;
            const f32 t = into / jet.pattern->seconds;
            const rct3::park::object::PlacedEffect from = tube_of(scene, jet.object.value, jet.tube, jet.aim);
            const glm::vec3 up = from.axes[1];
            // Its lean, in radians, tips it toward the launcher's front, and back below 0: a guess, as the files do not
            // say which way it leans.
            const glm::vec3 ahead = glm::mat3(object_place(scene, jet.object.value)) * glm::vec3(0, 0, 1);
            const glm::vec3 across = ahead - glm::dot(ahead, up) * up;
            const glm::vec3 front = glm::length(across) > 1e-4f ? glm::normalize(across) : from.axes[2];
            const f32 lean = value_at(&jet.pattern->elevation, t);
            // Its pressure is read as the speed the water leaves at, meters a second: a common pressure of 10 then
            // rises five meters, about as high as the jets look in the game.
            jet.water.aim(from.position, value_at(&jet.pattern->pressure, t) * (std::cos(lean) * up + std::sin(lean) * front));
            jet.fed = true;
        }
    }

    void draw_park_lasers(render::Device* device, ParkScene* scene, glm::mat4 view_projection, glm::vec3 eye)
    {
        ParkFireworks& fireworks = scene->fireworks;
        if ((fireworks.lasers.empty() && fireworks.spots.empty()) || !fireworks.beams)
            return;
        constexpr units::Distance kBeamHalfWidth { 0.06f }; ///< Chosen by eye: a beam where it leaves the tube, at a width of 1
        /// Chosen by eye: how fast a beam opens with distance for each unit its width is past 1, so a searchlight's
        /// width of about 1.6 throws a broad cone while the common 1 stays a thin line.
        constexpr f32 kOpeningPerWidth = 0.25f;
        constexpr f32 kThinnestSeen = 0.0025f;         ///< Chosen by eye: the least half width, as a share of the distance from the eye, two or three pixels, so far beams do not flicker away
        constexpr f32 kFarEnd = 0.15f;                 ///< Chosen by eye: how bright a beam still is at its far end, fading into the air
        constexpr f32 kDimmest = 0.04f;                ///< Chosen by eye: the least a wide beam dims to
        constexpr usize kTrailCopies = 3;              ///< Chosen by eye: the earlier beams drawn fainter behind a moving one
        constexpr units::Distance kSpotHalf { 0.15f }; ///< Chosen by eye: half the width of a drawing laser's spot
        constexpr f32 kSpotLift = 0.05f;               ///< Chosen by eye: meters a spot is drawn toward the eye, off the ground it lies on
        constexpr usize kSpotBeams = 12;               ///< Chosen by eye: the spots a faint beam is drawn to each frame, so a picture's light seems to come from its tube
        constexpr f32 kSpotBeamLight = 0.35f;          ///< Chosen by eye: how bright those faint beams are

        // A beam from `a` to `b`: at each end a band across it as the eye sees it, bright down its middle, dark at its
        // edges.
        const auto beam = [&](glm::vec3 a, glm::vec3 b, f32 near, f32 far, glm::vec3 light) {
            const glm::vec3 along = glm::normalize(b - a);
            const auto across = [&](glm::vec3 p, f32 half) {
                const glm::vec3 side = glm::cross(along, eye - p);
                const f32 size = glm::length(side);
                return size > 1e-6f ? side / size * std::max(half, glm::distance(eye, p) * kThinnestSeen) : glm::vec3(0.0f);
            };
            const glm::vec3 across_a = across(a, near);
            const glm::vec3 across_b = across(b, far);
            const glm::vec4 bright { light, 1 };
            const glm::vec4 faint { light * kFarEnd, 1 };
            const glm::vec4 dark { 0, 0, 0, 1 };
            for (const f32 side : { -1.0f, 1.0f })
            {
                const ParkFireworks::BeamCorner edge_a { a + side * across_a, dark };
                const ParkFireworks::BeamCorner middle_a { a, bright };
                const ParkFireworks::BeamCorner middle_b { b, faint };
                const ParkFireworks::BeamCorner edge_b { b + side * across_b, dark };
                fireworks.beam_corners.insert(fireworks.beam_corners.end(), { edge_a, middle_a, middle_b, edge_a, middle_b, edge_b });
            }
        };

        fireworks.beam_corners.clear();
        for (const ParkFireworks::Shining& shining : fireworks.lasers)
        {
            if (shining.object.value >= scene->objects.size())
                continue;
            const particles::Laser& laser = *fireworks.displays[shining.display].shots[shining.shot].laser;
            const rct3::park::object::PlacedEffect from = tube_of(scene, shining.object.value, shining.tube, aim_now(&fireworks, shining.display, shining.shot));
            const f32 into = scene->park_clock - shining.shot_at;
            const f32 length = std::max(laser.power, 1.0f);
            for (usize copy = 0; copy <= kTrailCopies && (copy == 0 || laser.trail_seconds > 0); ++copy)
            {
                const f32 at = into - laser.trail_seconds * static_cast<f32>(copy) / kTrailCopies;
                if (at < 0)
                    break;
                const f32 t = at / laser.seconds;
                const f32 width = std::max(laser.width.at(t), 0.0f);
                const f32 near = kBeamHalfWidth.value * width;
                const f32 far = near + length * kOpeningPerWidth * std::max(width - 1, 0.0f);
                // A wide beam spreads its light over its width, so many wide beams do not wash the view white.
                const f32 dim = std::clamp(std::sqrt(2 * kBeamHalfWidth.value / std::max(near + far, 1e-4f)), kDimmest, 1.0f);
                const f32 fade = 1 - static_cast<f32>(copy) / (kTrailCopies + 1);
                const f32 opacity = laser.colour[3].at(t);
                const glm::vec3 light = glm::vec3(laser.colour[0].at(t), laser.colour[1].at(t), laser.colour[2].at(t)) * opacity * dim * fade;
                if (glm::all(glm::lessThan(light, glm::vec3(1e-3f))))
                    continue;
                particles::laser_beams(&laser, at, &fireworks.ways);
                for (const glm::vec3& way : fireworks.ways)
                {
                    const glm::vec3 along = glm::normalize(from.axes * way);
                    // A drawing laser's beam always ends where its picture is drawn; the others as the option says.
                    const bool stopped = laser.look == particles::LaserLook::Drawing || fireworks.occluded;
                    const f32 reach = stopped ? beam_reach(scene, shining.object.value, { .origin = from.position, .direction = along }, length) : length;
                    beam(from.position, from.position + along * reach, near, far, light);
                }
            }
        }

        // Each spot a square facing the eye, bright in its middle and dark at its corners, fading as it ages.
        const usize spots = fireworks.spots.size();
        for (usize i = 0; i < spots; ++i)
        {
            const ParkFireworks::Spot& spot = fireworks.spots[i];
            const f32 fade = 1 - (scene->park_clock - spot.laid_at) / kSpotLife.value;
            if (fade <= 0)
                continue;
            const glm::vec3 light = spot.light * fade;
            const glm::vec3 to_eye = eye - spot.at;
            const f32 distance = glm::length(to_eye);
            if (distance < 1e-3f)
                continue;
            const glm::vec3 facing = to_eye / distance;
            const glm::vec3 level = glm::cross(facing, glm::vec3(0, 1, 0));
            const glm::vec3 side = glm::length(level) > 1e-3f ? glm::normalize(level) : glm::vec3(1, 0, 0);
            const glm::vec3 up = glm::cross(side, facing);
            const f32 half = std::max(kSpotHalf.value, distance * kThinnestSeen);
            const glm::vec3 middle = spot.at + facing * kSpotLift;
            const std::array corners { middle - (side + up) * half, middle + (side - up) * half, middle + (side + up) * half, middle - (side - up) * half };
            for (usize c = 0; c < corners.size(); ++c)
                fireworks.beam_corners.insert(fireworks.beam_corners.end(), { { middle, { light, 1 } }, { corners[c], { 0, 0, 0, 1 } }, { corners[(c + 1) % corners.size()], { 0, 0, 0, 1 } } });
        }
        // A few faint beams from the tube to spots, others each frame, so the picture's light flickers back to its tube.
        const usize first = static_cast<usize>(scene->park_clock * 997);
        for (usize k = 0; k < std::min(spots, kSpotBeams); ++k)
        {
            const ParkFireworks::Spot& spot = fireworks.spots[(first + k * spots / kSpotBeams) % spots];
            const f32 fade = 1 - (scene->park_clock - spot.laid_at) / kSpotLife.value;
            if (fade > 0)
                beam(spot.from, spot.at, kBeamHalfWidth.value, kBeamHalfWidth.value, spot.light * fade * kSpotBeamLight);
        }
        if (fireworks.beam_corners.empty())
            return;
        const auto vertices = device->allocate_transient(std::as_bytes(std::span(fireworks.beam_corners)));
        if (!vertices)
            return;
        render::DrawCommand draw;
        draw.pipeline = fireworks.beams;
        draw.vertices = *vertices;
        draw.count = static_cast<u32>(fireworks.beam_corners.size());
        draw.transform = view_projection;
        device->draw(draw);
    }

} // namespace rct3::scene::park
