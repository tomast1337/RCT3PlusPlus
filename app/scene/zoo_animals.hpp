// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's animals, drawn. One out of its crate is drawn with its species' own model, posed every frame in
// the motion that fits what it is doing (park/animal_motion.hpp), each start or round of a motion calling up one of
// the sounds its species makes with it. One
// still in its crate, or of a species whose model cannot be read, is drawn as the crate, which a helicopter lowers
// from the sky when the animal was just bought.
#pragma once

#include "config/game/install.hpp"
#include "park/animal_mesh.hpp"
#include "park/animal_motion.hpp"
#include "park/moving_meshes.hpp"
#include "render/device.hpp"
#include "save/model/world.hpp"
#include "simulation/entt.hpp"
#include "ui/ui_textures.hpp"

#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace rct3::scene
{

    namespace park
    {
        struct ParkScene;
    }

    struct DrawnAnimals
    {
        std::optional<rct3::park::AnimalLibrary> library;
        std::vector<rct3::park::PlacedAnimal> placed; ///< Those drawn with their models, as last posed, then the bodies of killed animals; bodies point into `library`
        std::vector<entt::entity> placed_animals { }; ///< By placed, its animal
        rct3::park::AnimalRuns runs { };
        rct3::park::object::ObjectMesh mesh; ///< As last posed
        ui::UiTextures textures;
        rct3::park::MovingMeshes crates;                                   ///< The animals still in their crates, then the helicopters lowering them, then the darts in flight
        std::vector<entt::entity> crated { };                              ///< By crate, its animal
        std::vector<entt::entity> flown { };                               ///< By helicopter, its animal; none while the helicopter's model is not loaded
        usize darts = 0;                                                   ///< In flight, drawn; none while the dart's model is not loaded
        bool crates_fading = false;                                        ///< A crate is fading in, so they are drawn see-through
        std::map<entt::entity, rct3::park::AnimalMotionState> motions { }; ///< Of the animals drawn with their models
        std::minstd_rand dice { };                                         ///< For idles and the sounds' picks
        std::optional<entt::entity> clicked { };                           ///< Just clicked, to react as it is next posed

        /// A sound an animal makes, at its pitch and volume.
        struct Call
        {
            const ovl::animal::AnimalSound* sound = nullptr; ///< Into the body of the animal in `library`
            glm::vec3 at { 0.0f };
            f32 pitch = 1, volume = 1;
        };
        std::vector<Call> calls { };                                   ///< Those of the last posing
        std::map<std::string, u32, std::less<>> called_since_open { }; ///< By sound, the calls of every posing so far
    };

    /// Finds the animals' models in `install`, to read as animals come.
    void load_zoo_animals(park::ParkScene* scene, const config::game::GameInstall* install);

    /// The crate animals come in, as an object to load the model of.
    [[nodiscard]] save::model::PlacedObject animal_crate();

    /// The helicopter that lowers a bought animal's crate, as an object to load the model of.
    [[nodiscard]] save::model::PlacedObject animal_helicopter();

    /// A tranquiliser dart, as an object to load the model of: a dinosaur while its name cheat is on.
    [[nodiscard]] save::model::PlacedObject animal_dart(bool dinosaur);

    /// Reads the models of animals that came since and uploads their pictures, and the crate's; the crate's
    /// model must be loaded.
    void animals_changed(render::Device* device, park::ParkScene* scene);

    /// Poses the animals and their crates as they are now, at the park's clock, each animal at the level of detail
    /// its distance from `eye` calls for.
    void place_animals(park::ParkScene* scene, glm::vec3 eye);

} // namespace rct3::scene
