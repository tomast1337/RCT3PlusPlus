// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/zoo_animals.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "math/portable.hpp"
#include "park/camera.hpp"
#include "park/item_category.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animals.hpp"
#include "simulation/show_off.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <numbers>
#include <string_view>
#include <utility>

namespace rct3::scene
{

    namespace
    {
        /// Seconds one animal's motion runs ahead of the one before, so they do not move as one.
        constexpr f32 kMotionSpread = 0.37f;
        /// Of a walk's pace, beyond which an animal is running; over 1 so rounding never makes a walk a run.
        constexpr f32 kRunningOver = 1.1f;
        /// A predator running after its prey springs at it once this near, as in the original game.
        constexpr units::Distance kLeapReach { 8 };
        /// How high the helicopter starts lowering a crate from, and how far above the crate it hangs.
        constexpr units::Distance kDropHeight { 30 };
        constexpr units::Distance kRopeLength { 12 };

        /// Uploads the pictures of the bodies read since the last upload.
        void upload_new_pictures(render::Device* device, park::ParkScene* scene)
        {
            DrawnAnimals& drawn = scene->drawn_animals;
            rct3::park::ground::GroundImages fresh;
            for (const auto& [key, picture] : drawn.library->pictures())
                if (!drawn.textures.contains(key))
                    fresh.emplace(key, picture);
            if (fresh.empty())
                return;
            park::fit_texture_detail(scene, &fresh);
            if (auto uploaded = ui::upload_textures(device, &fresh))
                drawn.textures.merge(*uploaded);
            else
                logging::logger("park").warning("animal pictures: {}", uploaded.error());
        }

        /// The body `animal` (an Animal, or the Carcass of one) is drawn with, by age and sex.
        template<typename AnimalOrBody> ovl::animal::AnimalAge age_of(const AnimalOrBody* animal)
        {
            using enum ovl::animal::AnimalAge;
            if (animal->adult)
                return animal->male ? AdultMale : AdultFemale;
            return animal->male ? YoungMale : YoungFemale;
        }

        /// What `animal` (`e`) is doing as its motions show it, standing at `pose`.
        rct3::park::AnimalActivity activity_of(const entt::registry* r, entt::entity e, const simulation::Animal* animal, const simulation::Pose* pose)
        {
            using simulation::AnimalJob;
            using enum rct3::park::AnimalActivity;
            // A predator after its prey, and the prey, go faster than any animal walks.
            if (glm::distance(pose->position, pose->was) > simulation::kAnimalRates.animal_pace.value * simulation::kTickSeconds * kRunningOver)
            {
                const auto* hunter = r->try_get<simulation::Hunter>(e);
                const bool near_prey = hunter != nullptr && r->valid(hunter->quarry) && glm::distance(r->get<simulation::Pose>(hunter->quarry).position, pose->position) <= kLeapReach.value;
                return near_prey ? Leaping : Running;
            }
            if (pose->position != pose->was)
                return Walking;
            // Turning on the spot to set off: the step by what is left to turn, as the game picks it.
            if (animal->job == AnimalJob::Strolling && pose->heading.value != pose->was_heading.value)
            {
                const auto* route = r->try_get<simulation::AnimalRoute>(e);
                const glm::vec2 toward = route != nullptr && !route->turns.empty() ? route->turns.back() : glm::vec2 { animal->goal.x, animal->goal.z };
                const f32 left = std::remainder(math::atan2(toward.x - pose->position.x, toward.y - pose->position.z) - pose->heading.value, 2 * std::numbers::pi_v<f32>);
                return static_cast<rct3::park::AnimalActivity>(std::to_underlying(left > 0 ? TurningLeft20 : TurningRight20) + simulation::turn_step({ left }));
            }
            if (animal->job == AnimalJob::Feeding)
                return animal->hunger.value >= animal->thirst.value ? Eating : Drinking;
            // A darted animal lies down as one going to sleep does, then sleeps.
            if (animal->job == AnimalJob::Sleeping || animal->job == AnimalJob::Tranquilised || animal->job == AnimalJob::AwaitingPickup)
                return Sleeping;
            // At play once its time together runs; the one that sought the other plays the first half.
            if (animal->job == AnimalJob::Playing && animal->busy.value < simulation::kAnimalRates.playing.value && r->valid(animal->partner))
                return animal->partner > e ? PlayingFirst : PlayingSecond;
            // At its toy: biting an ice block as it eats, hitting any other.
            if (animal->job == AnimalJob::PlayingWithToy)
                for (const auto [t, toy] : r->view<const simulation::Toy>().each())
                    if (toy.player == e)
                        return simulation::edible(&toy) ? Eating : HittingToy;
            if (const auto* showing = r->try_get<simulation::ShowingOff>(e); showing != nullptr && showing->there)
                return showing->second_motion ? ShowingOffSecond : ShowingOffFirst;
            return Standing;
        }
    } // namespace

    void load_zoo_animals(park::ParkScene* scene, const config::game::GameInstall* install)
    {
        constexpr std::string_view kAnimalFolder = "WildAnimals";
        const auto folder = install->find(kAnimalFolder);
        if (!folder)
            return;
        const std::string name = folder->filename().string();
        const std::array<std::string_view, 1> folders { name };
        scene->drawn_animals.library.emplace(&install->root(), folders);
    }

    save::model::PlacedObject animal_crate()
    {
        save::model::PlacedObject crate;
        crate.symbol = "Crate01";
        crate.overlay = "WildAnimals/Crates/Crates";
        return crate;
    }

    save::model::PlacedObject animal_helicopter()
    {
        save::model::PlacedObject helicopter;
        helicopter.symbol = "Helicopter";
        helicopter.overlay = "WildAnimals/Helicopter/Helicopter";
        return helicopter;
    }

    save::model::PlacedObject animal_dart(bool dinosaur)
    {
        save::model::PlacedObject dart;
        dart.symbol = dinosaur ? "SafariTrex" : "Darts";
        dart.overlay = dinosaur ? "Style/Themed/Prehistoric/Scenery/TyrranosaurusRex/SafariTrex" : "WildAnimals/Darts/Darts";
        return dart;
    }

    void animals_changed(render::Device* device, park::ParkScene* scene)
    {
        DrawnAnimals& drawn = scene->drawn_animals;
        for (save::model::PlacedObject shape : { animal_crate(), animal_helicopter(), animal_dart(false), animal_dart(true) })
            if (scene->models.contains(rct3::park::object::model_key(&shape)))
                park::add_textures(device, scene, rct3::park::moving_meshes(std::span(&shape, 1), &scene->models, &scene->grid).mesh.batches);
        if (drawn.library)
        {
            // Each animal's room and turning, from its body: its width, and its turn motions' angles over their lengths.
            for (const auto [e, animal] : scene->sim.registry.view<const simulation::Animal>().each())
                if (const auto body = drawn.library->body(animal.species, age_of(&animal)))
                {
                    simulation::AnimalBuild& build = scene->sim.registry.get_or_emplace<simulation::AnimalBuild>(e);
                    build.half_width = { (body->high.x - body->low.x) / 2 };
                    for (usize step = 0; step < build.turning.size(); ++step)
                        if (const f32 seconds = rct3::park::motion_seconds(&*body, static_cast<ovl::animal::AnimalMotion>(std::to_underlying(ovl::animal::AnimalMotion::TurnLeft20) + step)); seconds > 0)
                            build.turning[step] = { simulation::kTurnSteps[step].value / seconds };
                }
            drawn.library->close_files();
            upload_new_pictures(device, scene);
        }
        drawn.crated.clear();
        drawn.crates = { };
        place_animals(scene, rct3::park::eye(&scene->camera, scene->seat));
    }

    void place_animals(park::ParkScene* scene, glm::vec3 eye)
    {
        DrawnAnimals& drawn = scene->drawn_animals;
        const auto& r = scene->sim.registry;
        drawn.placed.clear();
        drawn.placed_animals.clear();
        drawn.calls.clear();
        std::map<entt::entity, rct3::park::AnimalMotionState> was; // Those of the last posing, the gone left out
        std::swap(was, drawn.motions);
        std::vector<entt::entity> crated;
        std::vector<glm::mat4> crate_places;
        std::vector<f32> faded; // By crate, how far in it has faded
        std::vector<entt::entity> flown;
        std::vector<glm::mat4> helicopter_places;
        const save::model::PlacedObject crate = animal_crate();
        const save::model::PlacedObject helicopter = animal_helicopter();
        const bool helicopters = scene->models.contains(rct3::park::object::model_key(&helicopter));
        const save::model::PlacedObject dart = animal_dart(scene->sim.cheats.dinosaur_darts);
        const usize darts = scene->models.contains(rct3::park::object::model_key(&dart)) ? scene->darts.size() : 0;
        for (const auto [e, animal, pose] : r.view<const simulation::Animal, const simulation::Pose>().each())
        {
            simulation::Pose at = simulation::between_steps(&pose, scene->sim_time / simulation::kTickSeconds);
            at.position = park::held_at(scene, e).value_or(at.position); // A crate carried hangs under the pointer
            const glm::mat4 world = glm::rotate(glm::translate(glm::mat4(1.0f), at.position), at.heading.value, glm::vec3(0.0f, 1.0f, 0.0f));
            // A darted animal still shows asleep while its crate fades in round it.
            const bool waiting = animal.job == simulation::AnimalJob::AwaitingPickup;
            const bool fading_in = waiting && animal.busy.value > 0;
            const auto body = animal.job == simulation::AnimalJob::Crated || (waiting && !fading_in) || !drawn.library ? std::nullopt : drawn.library->body(animal.species, age_of(&animal));
            if (!body || fading_in)
            {
                // shortcut: the helicopter hangs still and draws no rope; animate its rotor and draw the rope once
                // model animations play on moving meshes.
                // A confiscated animal's crate rises the way a new one's comes down.
                const auto* care = r.try_get<const simulation::AnimalCare>(e);
                const bool leaving = care != nullptr && care->lifted.has_value();
                const f32 lift = (leaving ? care->lifted->value : animal.flying.value) / simulation::kAnimalRates.delivery.value * kDropHeight.value;
                const glm::mat4 lifted = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, lift, 0.0f)) * world;
                crated.push_back(e);
                crate_places.push_back(lifted);
                faded.push_back(waiting ? std::clamp(1 - animal.busy.value / simulation::kAnimalRates.crate_fade.value, 0.0f, 1.0f) : 1.0f);
                if ((animal.flying.value > 0 || leaving) && helicopters)
                {
                    flown.push_back(e);
                    helicopter_places.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, kRopeLength.value, 0.0f)) * lifted);
                }
                if (!body)
                    continue;
            }
            // A newcomer's motion starts a little after the one before's, so they do not move as one.
            const auto found = was.find(e);
            const bool fresh = found == was.end();
            rct3::park::AnimalMotionState& state = drawn.motions[e] = fresh ? rct3::park::AnimalMotionState { .started = scene->park_clock - static_cast<f32>(entt::to_entity(e)) * kMotionSpread } : found->second;
            const bool clicked = drawn.clicked == e;
            if (clicked)
                drawn.clicked.reset();
            const bool cue = rct3::park::step_motion(&state, &*body, activity_of(&r, e, &animal, &pose), animal.health.value < rct3::park::kSickHealth, clicked, scene->park_clock, &drawn.dice);
            drawn.placed.push_back({ .body = &*body, .world = world });
            rct3::park::pose_motion(&drawn.placed.back(), &state, scene->park_clock);
            drawn.placed_animals.push_back(e);
            // One of the sounds it makes with the motion, as it starts or comes round.
            // shortcut: a sound's delay into its motion is left out, as every animal's is nought.
            std::vector<const ovl::animal::AnimalSound*> fitting;
            for (const ovl::animal::AnimalSound& sound : body->sounds)
                if (cue && !fresh && sound.motion == std::to_underlying(drawn.placed.back().motion))
                    fitting.push_back(&sound);
            if (fitting.empty())
                continue;
            const ovl::animal::AnimalSound* sound = fitting[std::uniform_int_distribution<usize>(0, fitting.size() - 1)(drawn.dice)];
            const auto roll = [&](f32 low, f32 high) { return std::uniform_real_distribution<f32>(std::min(low, high), std::max(low, high))(drawn.dice); };
            drawn.calls.push_back({ .sound = sound, .at = at.position, .pitch = roll(sound->pitch_low, sound->pitch_high), .volume = roll(sound->volume_low, sound->volume_high) });
            ++drawn.called_since_open[sound->sound];
        }
        if (crated != drawn.crated || flown != drawn.flown || darts != drawn.darts)
        {
            std::vector<save::model::PlacedObject> shapes(crated.size(), crate);
            shapes.insert(shapes.end(), flown.size(), helicopter);
            shapes.insert(shapes.end(), darts, dart);
            for (usize i = 0; i < shapes.size(); ++i)
                shapes[i].id = i + 1;
            drawn.crates = scene->models.contains(rct3::park::object::model_key(&crate)) ? rct3::park::moving_meshes(shapes, &scene->models, &scene->grid) : rct3::park::MovingMeshes { };
            drawn.crated = std::move(crated);
            drawn.flown = std::move(flown);
            drawn.darts = darts;
        }
        // The bodies of killed animals: falling as an animal lies down to sleep, then still, sinking into the
        // ground. A species with no motion for lying down is drawn on its side.
        for (const auto [c, carcass, pose] : r.view<const simulation::Carcass, const simulation::Pose>().each())
        {
            const auto body = drawn.library ? drawn.library->body(carcass.species, age_of(&carcass)) : std::nullopt;
            if (!body)
                continue;
            const glm::vec3 at = pose.position - glm::vec3(0.0f, carcass.sunk.value, 0.0f);
            const f32 age = simulation::kAnimalRates.carcass.value - carcass.left.value;
            const f32 falling = rct3::park::motion_seconds(&*body, ovl::animal::AnimalMotion::SleepIn);
            if (rct3::park::motion_seconds(&*body, ovl::animal::AnimalMotion::SleepLoop) > 0)
            {
                const glm::mat4 world = glm::rotate(glm::translate(glm::mat4(1.0f), at), pose.heading.value, glm::vec3(0.0f, 1.0f, 0.0f));
                drawn.placed.push_back(age < falling ? rct3::park::PlacedAnimal { .body = &*body, .motion = ovl::animal::AnimalMotion::SleepIn, .time = { age }, .world = world } : rct3::park::PlacedAnimal { .body = &*body, .motion = ovl::animal::AnimalMotion::SleepLoop, .time = { }, .world = world });
                continue;
            }
            const f32 half_wide = (body->high.x - body->low.x) / 2;
            const glm::mat4 upright = glm::rotate(glm::translate(glm::mat4(1.0f), at + glm::vec3(0.0f, half_wide, 0.0f)), pose.heading.value, glm::vec3(0.0f, 1.0f, 0.0f));
            drawn.placed.push_back({ .body = &*body, .motion = ovl::animal::AnimalMotion::Stand, .time = { }, .world = glm::rotate(upright, glm::half_pi<f32>(), glm::vec3(0.0f, 0.0f, 1.0f)) });
        }
        crate_places.insert(crate_places.end(), helicopter_places.begin(), helicopter_places.end());
        // Each dart where it flies, pointing the way it goes, its model's length along z.
        for (usize i = 0; i < darts; ++i)
        {
            const park::Dart& flying = scene->darts[i];
            const f32 speed = glm::length(flying.velocity);
            const f32 down = speed > 0 ? std::asin(std::clamp(-flying.velocity.y / speed, -1.0f, 1.0f)) : 0.0f;
            const glm::mat4 heading = glm::rotate(glm::translate(glm::mat4(1.0f), flying.at), std::atan2(flying.velocity.x, flying.velocity.z), glm::vec3(0.0f, 1.0f, 0.0f));
            crate_places.push_back(glm::rotate(heading, down, glm::vec3(1.0f, 0.0f, 0.0f)));
        }
        rct3::park::move_meshes(&drawn.crates, crate_places);
        drawn.crates_fading = false;
        for (usize i = 0; i < faded.size() && i < drawn.crates.ends.size(); ++i)
            for (u32 v = i == 0 ? 0 : drawn.crates.ends[i - 1]; v < drawn.crates.ends[i] && v < drawn.crates.own.size(); ++v)
            {
                drawn.crates.mesh.vertices[v].colour.a = drawn.crates.own[v].colour.a * faded[i];
                drawn.crates_fading |= faded[i] < 1;
            }
        // Each at the level of detail its distance from `eye` calls for, by the animal options; too far, it is not
        // drawn, though it is still placed, to be clicked and followed.
        // shortcut: every animal near enough is posed on the frame's thread, every frame; fine for the few dozen a
        // zoo holds, move to a worker once parks hold more.
        const rct3::park::object::LevelScale scale = scene->level_scales[static_cast<usize>(rct3::park::DetailKind::Animals)];
        std::vector<rct3::park::PlacedAnimal> near;
        for (rct3::park::PlacedAnimal& animal : drawn.placed)
            if (const auto level = rct3::park::animal_level(glm::distance(eye, glm::vec3(animal.world[3])), scale))
            {
                animal.level = *level;
                near.push_back(animal);
            }
        drawn.mesh = rct3::park::animal_mesh(near, &drawn.runs);
    }

} // namespace rct3::scene
