// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tracked ride's trains: the kinds its install offers, fitting them to the track's stations, standing them at
// the station and handing them to the park to run; boats for the rides that sail.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "park/path/clearance.hpp"
#include "render/device.hpp"
#include "save/model/rides.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace rct3::scene::park
{
    struct ParkScene;
} // namespace rct3::scene::park

namespace rct3::ui
{
    struct InterfaceAssets;
} // namespace rct3::ui

namespace rct3::scene::track
{

    /// Reads, the first time it is asked of the tracked ride `index`, the trains its kind offers and the car
    /// counts its train allows (the scene's train_choices and train_limits).
    void ready_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index);

    /// Stands the trains of the tracked ride `index` on its course as simulation::stand_trains does. Nothing for a
    /// ride whose cars are not fitted (car_fits).
    void stand_trains(park::ParkScene& scene, save::model::RideIndex index);

    /// Gives the boat ride `index`, once the park runs it, a boat for each of its trains, all at its dock, sailing
    /// on the park's water as it is now and handling as its boats' kind does.
    void ready_boats(park::ParkScene& scene, save::model::RideIndex index);

    /// What boats cannot sail through or under: what stands in the park's water or hangs low over it, paths' decks
    /// among them.
    [[nodiscard]] rct3::park::path::SolidTiles boat_obstacles(const park::ParkScene& scene);

    /// Asks the park to give the tracked ride `index` `trains` trains of `cars` cars (SetTrains), its kind's first
    /// kind of train before that when it has none; loads the kind of train it is to run for the action first.
    void ask_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, i32 trains, i32 cars);

    /// Asks the park to give the tracked ride `index` a train of the kind named `train_name` (SetCarKind), loading
    /// that kind, and the platforms it brings, for the action first. False when the install has no such train.
    bool ask_train_kind(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, std::string_view train_name);

    /// Draws again what the actions on trains changed (simulation::actions::Changed): the rides' cars and their boats
    /// sent back to the dock; a ride readied (ParkScene::readied) joins the paths.
    void show_changed_trains(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets);

    /// The file of the train named `train_name` among the install's cars.
    std::optional<std::filesystem::path> train_file(const config::game::GameInstall& install, std::string_view train_name);

} // namespace rct3::scene::track
