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
#include "simulation/import_park.hpp"
#include "simulation/rides.hpp"
#include "simulation/train_fit.hpp"
#include "strings/ascii.hpp"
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

    } // namespace

    bool fit_trains(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, i32 trains, i32 cars)
    {
        save::model::Ride& ride = scene.rides.rides[index.value];
        if (ride.trains.empty() || trains < 1 || cars < 1)
            return false;
        const std::string symbol = ride.trains.front().symbol;
        const std::string path = ride.trains.front().overlay_path;
        const std::string_view name = std::string_view(symbol).substr(0, symbol.find(':'));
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
        const auto limits = scene.train_limits.find(index);
        simulation::TrainKind kind { .fewest_cars = limits != scene.train_limits.end() ? limits->second.fewest_cars : 1 };
        for (usize slot = 0; slot < kind.designs.size(); ++slot)
            if (const auto design = loader.load_car(name, path, slot))
                kind.designs[slot] = simulation::CarTraits { .fit = design->car_fit, .seats = design->seats, .arms = !design->arm_joints.empty(), .boat_handling = design->boat_handling };
        if (lift_file)
        {
            std::string lift_path = std::filesystem::relative(*lift_file, install.root()).generic_string();
            lift_path.resize(lift_path.size() - std::string_view(".common.ovl").size());
            if (const auto carrier = loader.load_car(lift->train, lift_path, 0); carrier && rct3::park::track::carried_length(*carrier) > 0)
                kind.lift_carries = units::Distance { rct3::park::track::carried_length(*carrier) };
        }
        auto fitted = simulation::fit_trains(ride, kind, course ? core::maybe(&*course) : std::nullopt, index.value < scene.track_rules.size() ? scene.track_rules[index.value].most_trains : std::nullopt, trains, cars);
        if (!fitted)
            return false;
        scene.car_fits[index] = std::move(fitted->fits);
        return fitted->arms;
    }

    std::optional<bool> use_train(park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, std::string_view train_name)
    {
        save::model::Ride& ride = scene.rides.rides[index.value];
        if (const auto file = train_file(install, train_name))
        {
            std::string path = std::filesystem::relative(*file, install.root()).generic_string();
            path.resize(path.size() - std::string_view(".common.ovl").size());
            ride.trains.assign(1, save::model::Train { });
            save::model::Train& train = ride.trains.front();
            train.symbol = std::format("{}:rit", train_name);
            train.overlay_path = path;
            // Its stations take the platforms its train names, where the train names some; else its kind's.
            // shortcut: a train naming none keeps the platforms of the train before it; upgrade by keeping the
            // kind's own platform type apart if a ride offers trains of both sorts.
            const auto car_file = ovl::Overlay::load(*file);
            for (const auto part : car_file ? std::array { core::maybe(&car_file->common()), car_file->unique() } : std::array<std::optional<const ovl::Part&>, 2> { })
                for (const ovl::RideTrainItem& t : part ? ovl::read_ride_trains(*car_file, *part) : std::vector<ovl::RideTrainItem> { })
                    if (t.train && !t.train->platform.empty() && strings::equals_ignoring_case(t.name, train_name))
                        ride.platform_type = t.train->platform;
            // As many cars as its kind usually has, and the fewest and most it may have.
            const ui::screens::info::TrainLimits& limits = scene.train_limits[index] = train_limits_of(install, train_name);
            return fit_trains(scene, install, index, 1, limits.usual_cars);
        }
        return std::nullopt;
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
        for (usize k = 0; boats && k < scene.cars.size(); ++k)
            if (const auto model = scene.car_spots[k].ride == index ? scene.models.find(rct3::park::object::model_ref(scene.cars[k])) : scene.models.end(); model != scene.models.end() && model->second.boat_handling.turn_most > 0)
                boats->handling = model->second.boat_handling;
    }

    bool set_trains(render::Device& device, park::ParkScene& scene, const config::game::GameInstall& install, save::model::RideIndex index, i32 trains, i32 cars)
    {
        save::model::Ride& ride = scene.rides.rides[index.value];
        const entt::entity e = index.value < scene.ride_entities.size() ? scene.ride_entities[index.value] : entt::null;
        auto& r = scene.sim.registry;
        const auto* fleet = e != entt::null ? r.try_get<simulation::Trains>(e) : nullptr;
        if (fleet && std::ranges::any_of(fleet->riders, [](const auto& riders) { return !riders.empty(); }))
            return false;
        if (const auto* cycle = e != entt::null && r.all_of<simulation::Boats>(e) ? r.try_get<simulation::CycleRide>(e) : nullptr; cycle && !cycle->riders.empty())
            return false;
        ready_trains(scene, install, index);
        // One with none, as the game leaves a closed ride, gets the first its kind offers; counts never set are
        // its kind's usual.
        if (ride.trains.empty())
        {
            const std::vector<std::string>& choices = scene.train_choices[index];
            if (choices.empty() || !use_train(scene, install, index, choices.front()))
                return false;
        }
        if (cars < 1)
            cars = scene.train_limits[index].usual_cars;
        scene.building.arm = fit_trains(scene, install, index, std::max(trains, 1), cars) || scene.building.arm;
        stand_trains(scene, index);
        // The park runs them from where they stand, its riders shared among them.
        const auto& course = index.value < scene.courses.size() ? scene.courses[index.value] : std::nullopt;
        if (auto coaster = fleet && !fleet->trains.empty() && course ? simulation::coaster_of(*course, ride) : std::nullopt)
        {
            coaster->start = fleet->trains.front().start;
            coaster->at = coaster->start;
            coaster->stops = fleet->trains.front().stops;
            r.replace<simulation::Trains>(e, simulation::trains_of(*coaster, ride));
            r.get<simulation::CycleRide>(e).capacity = static_cast<u32>(ride.seats.size() / std::max<usize>(ride.trains.size(), 1));
        }
        park::replace_ride_cars(device, scene, install, index);
        // Boats all go back to the dock, as many as the ride now has.
        if (e != entt::null && r.all_of<simulation::Boats>(e))
        {
            r.get<simulation::CycleRide>(e).capacity = static_cast<u32>(ride.seats.size());
            ready_boats(scene, index);
        }
        return true;
    }

} // namespace rct3::scene::track
