// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/track/trains.hpp"

#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "ovl/ride_train.hpp"
#include "ovl/tracked_ride.hpp"
#include "park/asset_index.hpp"
#include "park/object/models.hpp"
#include "park/track/rules.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/track/building.hpp"
#include "simulation/actions/ids.hpp"
#include "simulation/actions/queue.hpp"
#include "simulation/import_park.hpp"
#include "simulation/rides.hpp"
#include "simulation/train_fit.hpp"
#include "strings/ascii.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/info/attraction.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <span>
#include <string_view>

namespace rct3::scene::track
{

    std::optional<std::filesystem::path> train_file(const config::game::GameInstall& install, std::string_view train_name)
    {
        std::error_code error;
        const std::filesystem::path cars = install.find("Cars").value_or(std::filesystem::path { });
        for (auto it = std::filesystem::recursive_directory_iterator(cars, error); !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
            if (strings::equals_ignoring_case(it->path().filename().string(), std::format("{}.common.ovl", train_name)))
                return it->path();
        return std::nullopt;
    }

    namespace
    {

        /// The car counts trains of the kind named `train_name` allow, as the install's file of it sets them.
        ui::screens::info::TrainLimits train_limits_of(const config::game::GameInstall& install, std::string_view train_name)
        {
            ui::screens::info::TrainLimits limits;
            const auto file = train_file(install, train_name);
            if (!file)
                return limits;
            const auto car_file = ovl::Overlay::load(*file);
            for (const auto part : car_file ? std::array { core::maybe(&car_file->common()), car_file->unique() } : std::array<std::optional<const ovl::Part&>, 2> { })
                for (const ovl::RideTrainItem& t : part ? ovl::read_ride_trains(*car_file, *part) : std::vector<ovl::RideTrainItem> { })
                    if (t.train && strings::equals_ignoring_case(t.name, train_name) && t.train->fewest_cars > 0 && t.train->fewest_cars <= t.train->most_cars)
                        limits = { .fewest_cars = static_cast<i32>(t.train->fewest_cars), .most_cars = static_cast<i32>(t.train->most_cars), .usual_cars = static_cast<i32>(std::clamp(t.train->usual_cars, t.train->fewest_cars, t.train->most_cars)) };
            return limits;
        }

        /// The path of the train file `file` as a ride's trains keep it: from the install's folder, without its ending.
        std::string overlay_path_of(const config::game::GameInstall& install, const std::filesystem::path& file)
        {
            std::string path = std::filesystem::relative(file, install.root()).generic_string();
            path.resize(path.size() - std::string_view(".common.ovl").size());
            return path;
        }

        /// The kind of train named `train_name`, its file at `path` (as a ride's trains keep it), as the tracked ride
        /// `index` runs it: its car models' fits, seats and arms, its file's car counts and platforms, its boats'
        /// handling, and the track its course's lift car carries.
        simulation::TrainKind load_train_kind(const park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, std::string_view train_name, std::string_view path)
        {
            rct3::park::AssetIndex found = rct3::park::AssetIndex::scan(install.root(), { });
            if (const auto file = install.find(std::format("{}.common.ovl", path)))
                (void)found.add_file(*file);
            park::add_referenced(found, install); // Links between cars are often in files of their own
            const auto& course = index.value < scene.courses.size() ? scene.courses[index.value] : std::nullopt;
            const auto& lift = index.value < scene.track_rules.size() ? scene.track_rules[index.value].lift_car : std::nullopt;
            const auto lift_file = lift && course && !course->lifts.empty() ? train_file(install, lift->train) : std::nullopt;
            if (lift_file)
                (void)found.add_file(*lift_file);
            rct3::park::object::ModelLoader loader(found);
            const ui::screens::info::TrainLimits limits = train_limits_of(install, train_name);
            simulation::TrainKind kind { .name = std::string(train_name), .overlay_path = std::string(path), .fewest_cars = limits.fewest_cars, .most_cars = limits.most_cars, .usual_cars = limits.usual_cars };
            for (usize slot = 0; slot < kind.designs.size(); ++slot)
                if (const auto design = loader.load_car(train_name, path, slot))
                {
                    kind.designs[slot] = simulation::CarTraits { .fit = design->car_fit, .seats = design->seats, .arms = !design->arm_joints.empty(), .mass = units::Mass { design->mass } };
                    kind.boat_handling = design->boat_handling; // Its train's, the same for each car
                }
            if (lift_file)
            {
                if (const auto carrier = loader.load_car(lift->train, overlay_path_of(install, *lift_file), 0); carrier && rct3::park::track::carried_length(*carrier) > 0)
                    kind.lift_carries = units::Distance { rct3::park::track::carried_length(*carrier) };
            }
            const auto file = train_file(install, train_name);
            const auto car_file = ovl::Overlay::load(file.value_or(std::filesystem::path { }));
            for (const auto part : car_file ? std::array { core::maybe(&car_file->common()), car_file->unique() } : std::array<std::optional<const ovl::Part&>, 2> { })
                for (const ovl::RideTrainItem& t : part ? ovl::read_ride_trains(*car_file, *part) : std::vector<ovl::RideTrainItem> { })
                    if (t.train && !t.train->platform.empty() && strings::equals_ignoring_case(t.name, train_name))
                        kind.platform = t.train->platform;
            return kind;
        }

        /// Fits the tracked ride `index` `trains` trains of `cars` cars of the kind of train the scene keeps for it, as
        /// fit_trains does once that is loaded.
        bool fit_kind(park::ParkScene& scene, save::model::RideIndex index, i32 trains, i32 cars)
        {
            const auto& course = index.value < scene.courses.size() ? scene.courses[index.value] : std::nullopt;
            auto fitted = simulation::fit_trains(scene.rides.rides[index.value], scene.train_kinds[index], course ? core::maybe(&*course) : std::nullopt, index.value < scene.track_rules.size() ? scene.track_rules[index.value].most_trains : std::nullopt, trains, cars);
            if (!fitted)
                return false;
            scene.car_fits[index] = std::move(fitted->fits);
            return fitted->arms;
        }

    } // namespace

    bool fit_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, i32 trains, i32 cars)
    {
        save::model::Ride& ride = scene.rides.rides[index.value];
        if (ride.trains.empty() || trains < 1 || cars < 1)
            return false;
        const std::string_view symbol = ride.trains.front().symbol;
        scene.train_kinds[index] = load_train_kind(scene, install, index, symbol.substr(0, symbol.find(':')), ride.trains.front().overlay_path);
        return fit_kind(scene, index, trains, cars);
    }

    std::optional<bool> use_train(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, std::string_view train_name)
    {
        save::model::Ride& ride = scene.rides.rides[index.value];
        const auto file = train_file(install, train_name);
        if (!file)
            return std::nullopt;
        const std::string path = overlay_path_of(install, *file);
        ride.trains.assign(1, save::model::Train { .symbol = std::format("{}:rit", train_name), .overlay_path = path });
        // As SetCarKind does: its kind's platforms, the fewest and most cars it may have, and as many as it usually has.
        const simulation::TrainKind& kind = scene.train_kinds[index] = load_train_kind(scene, install, index, train_name, path);
        if (!kind.platform.empty())
            ride.platform_type = kind.platform;
        scene.train_limits[index] = { .fewest_cars = kind.fewest_cars, .most_cars = kind.most_cars, .usual_cars = kind.usual_cars };
        return fit_kind(scene, index, 1, kind.usual_cars);
    }

    void ready_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index)
    {
        const save::model::Ride& ride = scene.rides.rides[index.value];
        if (ride.kind != save::model::RideKind::Tracked || scene.train_limits.contains(index))
            return;
        // The trains its kind's file offers, the first of them when it has none.
        std::vector<std::string>& choices = scene.train_choices[index];
        const std::string_view kind = std::string_view(ride.base.symbol).substr(0, ride.base.symbol.find(':'));
        if (const auto file = choices.empty() ? install.find(std::format("{}.common.ovl", ride.base.overlay_path)) : std::nullopt)
        {
            const auto overlay = ovl::Overlay::load(*file);
            for (const auto part : overlay ? std::array { core::maybe(&overlay->common()), overlay->unique() } : std::array<std::optional<const ovl::Part&>, 2> { })
                for (const ovl::TrackedRideItem& t : part ? ovl::read_tracked_rides(*overlay, *part) : std::vector<ovl::TrackedRideItem> { })
                    if (strings::equals_ignoring_case(t.name, kind) && t.ride && t.ride->operating)
                        choices.assign(t.ride->operating->trains.begin(), t.ride->operating->trains.end());
        }
        const std::string_view symbol = ride.trains.empty() ? std::string_view { } : std::string_view(ride.trains.front().symbol);
        const std::string_view train = ride.trains.empty() ? (choices.empty() ? std::string_view { } : std::string_view(choices.front())) : symbol.substr(0, symbol.find(':'));
        scene.train_limits[index] = train_limits_of(install, train);
    }

    void stand_trains(park::ParkScene& scene, save::model::RideIndex index)
    {
        const auto& course = index.value < scene.courses.size() ? scene.courses[index.value] : std::nullopt;
        if (const auto fits = scene.car_fits.find(index); course && fits != scene.car_fits.end())
            simulation::stand_trains(scene.rides.rides[index.value], *course, fits->second);
    }

    rct3::park::path::SolidTiles boat_obstacles(const park::ParkScene& scene)
    {
        rct3::park::path::SolidTiles solids = rct3::park::path::solid_tiles(scene.objects, scene.models, scene.grid);
        rct3::park::path::add_path_decks(solids, scene.footpaths.paths, scene.grid);
        return solids;
    }

    void ready_boats(park::ParkScene& scene, save::model::RideIndex index)
    {
        const entt::entity e = index.value < scene.ride_entities.size() ? scene.ride_entities[index.value] : entt::null;
        if (e == entt::null || index.value >= scene.courses.size())
            return;
        save::model::RideModel one;
        one.rides.push_back(scene.rides.rides[index.value]);
        simulation::import_boats(scene.sim, one, std::span(&e, 1), std::span(&scene.courses[index.value], 1), scene.grid, scene.footpaths.water.bodies, boat_obstacles(scene));
        auto* boats = scene.sim.registry.try_get<simulation::Boats>(e);
        // As its kind of train handles, once loaded here; else as its drawn boats do, as a park loaded has them.
        if (const auto kind = scene.train_kinds.find(index); boats && kind != scene.train_kinds.end())
        {
            if (kind->second.boat_handling.turn_most > 0)
                boats->handling = kind->second.boat_handling;
            return;
        }
        for (usize k = 0; boats && k < scene.cars.size(); ++k)
            if (const auto model = scene.car_spots[k].ride == index ? scene.models.find(rct3::park::object::model_ref(scene.cars[k])) : scene.models.end(); model != scene.models.end() && model->second.boat_handling.turn_most > 0)
                boats->handling = model->second.boat_handling;
    }

    bool set_trains(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets, save::model::RideIndex index, i32 trains, i32 cars)
    {
        if (!assets.install)
            return false;
        const config::game::GameInstall& install = *assets.install;
        save::model::Ride& ride = scene.rides.rides[index.value];
        ready_trains(scene, install, index);
        // One with none, as the game leaves a closed ride, gets the first its kind offers; counts never set are
        // its kind's usual.
        if (ride.trains.empty())
        {
            const std::vector<std::string>& choices = scene.train_choices[index];
            if (choices.empty() || !use_train(scene, install, index, choices.front()))
                return false;
        }
        const std::string_view symbol = ride.trains.front().symbol;
        scene.train_kinds[index] = load_train_kind(scene, install, index, symbol.substr(0, symbol.find(':')), ride.trains.front().overlay_path);
        // Through the queue, applied now, on the tick the ride is readied at.
        simulation::actions::World world = park::action_world(scene);
        const simulation::actions::SetTrains set { .ride = ride.base.id, .trains = trains, .cars = cars };
        const bool done = simulation::actions::check(world, set).has_value();
        simulation::actions::ask(scene.actions, scene.sim, set);
        simulation::actions::apply_due(scene.actions, world);
        show_changed_trains(device, scene, assets);
        return done;
    }

    void ask_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, i32 trains, i32 cars)
    {
        const save::model::Ride& ride = scene.rides.rides[index.value];
        if (ride.trains.empty())
        {
            // One with none gets the first its kind offers first.
            const std::vector<std::string>& choices = scene.train_choices[index];
            if (choices.empty() || !ask_train_kind(scene, install, index, choices.front()))
                return;
        }
        else
        {
            // Loaded again, as its track may have changed since.
            const std::string_view symbol = ride.trains.front().symbol;
            scene.train_kinds[index] = load_train_kind(scene, install, index, symbol.substr(0, symbol.find(':')), ride.trains.front().overlay_path);
        }
        simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetTrains { .ride = ride.base.id, .trains = trains, .cars = cars });
    }

    bool ask_train_kind(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, std::string_view train_name)
    {
        const auto file = train_file(install, train_name);
        if (!file)
            return false;
        scene.train_kinds[index] = load_train_kind(scene, install, index, train_name, overlay_path_of(install, *file));
        simulation::actions::ask(scene.actions, scene.sim, simulation::actions::SetCarKind { .ride = scene.rides.rides[index.value].base.id, .train = std::string(train_name) });
        return true;
    }

    void show_changed_trains(render::Device& device, park::ParkScene& scene, const ui::InterfaceAssets& assets)
    {
        simulation::actions::Changed& changed = scene.actions.changed;
        for (const save::model::ObjectId id : changed.retrained_rides)
        {
            const auto ride = simulation::actions::ride_of(scene.rides, id);
            if (!ride || !assets.install)
                continue;
            const save::model::RideIndex index { static_cast<usize>(&*ride - scene.rides.rides.data()) };
            const auto kind = scene.train_kinds.find(index);
            if (kind == scene.train_kinds.end())
                continue;
            // Its riders sit on arms where a car of its trains has them; its window offers the counts its kind allows.
            scene.building.arm = scene.building.arm || std::ranges::any_of(ride->trains.empty() ? std::vector<save::model::Car> { } : ride->trains.front().cars, [&](const save::model::Car& car) {
                                     const auto& design = kind->second.designs[static_cast<usize>(car.design_slot)];
                                     return design && design->arms;
                                 });
            ui::screens::info::TrainLimits& limits = scene.train_limits[index];
            limits = { .fewest_cars = kind->second.fewest_cars, .most_cars = kind->second.most_cars, .usual_cars = kind->second.usual_cars, .most_trains = limits.most_trains };
            park::replace_ride_cars(device, scene, *assets.install, index);
            // Boats all go back to the dock, as many as the ride now has.
            if (const entt::entity e = index.value < scene.ride_entities.size() ? scene.ride_entities[index.value] : entt::null; e != entt::null && scene.sim.registry.all_of<simulation::Boats>(e))
                ready_boats(scene, index);
            scene.info_after_actions = true;
        }
        for (const save::model::ObjectId id : changed.rekinded_rides)
            if (const auto ride = simulation::actions::ride_of(scene.rides, id))
                update_platforms(scene, save::model::RideIndex { static_cast<usize>(&*ride - scene.rides.rides.data()) }, assets);
        changed.retrained_rides.clear();
        changed.rekinded_rides.clear();
    }

} // namespace rct3::scene::track
