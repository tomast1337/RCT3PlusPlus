// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/trains.hpp"

#include "simulation/actions/ids.hpp"
#include "simulation/actions/track.hpp"
#include "simulation/components.hpp"
#include "simulation/import_park.hpp"
#include "simulation/race.hpp"
#include "simulation/rides.hpp"
#include "simulation/train_fit.hpp"

#include <algorithm>
#include <format>
#include <string_view>

namespace rct3::simulation::actions
{

    namespace
    {

        save::model::RideIndex index_of(const World* world, const save::model::Ride* ride)
        {
            return save::model::RideIndex { static_cast<usize>(ride - world->rides.rides.data()) };
        }

        /// The record of the kind of train the ride kept at `index` is to run, when it is the one named `train`.
        std::optional<const TrainKind&> kind_named(const World* world, save::model::RideIndex index, std::string_view train)
        {
            const auto found = world->train_kinds.find(index);
            return found != world->train_kinds.end() && found->second.name == train ? std::optional<const TrainKind&>(found->second) : std::nullopt;
        }

        /// Whether any of the running ride saved under `id`'s trains or boats has riders aboard.
        bool riders_aboard(const World* world, save::model::ObjectId id)
        {
            const auto& r = world->sim.registry;
            for (const auto [e, a] : r.view<const Attraction>().each())
            {
                if (a.saved != id)
                    continue;
                if (const auto* fleet = r.try_get<Trains>(e); fleet && std::ranges::any_of(fleet->riders, [](const auto& riders) { return !riders.empty(); }))
                    return true;
                if (const auto* cycle = r.all_of<Boats>(e) ? r.try_get<CycleRide>(e) : nullptr; cycle && !cycle->riders.empty())
                    return true;
            }
            return false;
        }

        /// Fits `trains` trains of `cars` cars of `kind` to the ride saved under `id`, stands them on its course and
        /// has the park run them from there, its riders shared among them.
        void refit(World* world, save::model::ObjectId id, save::model::Ride* ride, const TrainKind* kind, i32 trains, i32 cars)
        {
            const save::model::RideIndex index = index_of(world, ride);
            const auto& course = index.value < world->courses.size() ? world->courses[index.value] : std::nullopt;
            const std::optional<u32> most_trains = index.value < world->track_rules.size() ? world->track_rules[index.value].most_trains : std::nullopt;
            auto fitted = fit_trains(ride, kind, course ? std::optional<const rct3::park::track::TrackCourse&>(*course) : std::nullopt, most_trains, std::max(trains, 1), cars < 1 ? kind->usual_cars : cars);
            if (!fitted)
                return;
            if (course)
                stand_trains(ride, &*course, fitted->fits);
            world->car_fits[index] = std::move(fitted->fits);
            auto& r = world->sim.registry;
            for (const auto [e, a] : r.view<const Attraction>().each())
            {
                if (a.saved != id)
                    continue;
                const auto* fleet = r.try_get<Trains>(e);
                if (auto coaster = fleet && !fleet->trains.empty() && course ? coaster_of(&*course, ride) : std::nullopt)
                {
                    coaster->start = fleet->trains.front().start;
                    coaster->at = coaster->start;
                    coaster->stops = fleet->trains.front().stops;
                    r.replace<Trains>(e, trains_of(&*coaster, ride));
                    ready_race(&r, e, ride, RaceFrom::Grid);
                    r.get<CycleRide>(e).capacity = static_cast<u32>(ride->seats.size() / std::max<usize>(ride->trains.size(), 1));
                }
                // Boats all go back to the dock, as many as the ride now has, once whoever runs the park sails them again.
                if (r.all_of<Boats>(e))
                    r.get<CycleRide>(e).capacity = static_cast<u32>(ride->seats.size());
            }
            world->changed.retrained_rides.push_back(id);
        }

    } // namespace

    Outcome check(const World* world, SetTrains action)
    {
        const std::optional<save::model::Ride&> ride = ride_of(&world->rides, action.ride);
        if (!ride || ride->trains.empty())
            return std::unexpected(Refusal::Missing);
        const std::string_view symbol = ride->trains.front().symbol;
        if (!kind_named(world, index_of(world, &*ride), symbol.substr(0, symbol.find(':'))))
            return std::unexpected(Refusal::Missing);
        if (riders_aboard(world, action.ride))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, SetTrains action)
    {
        const std::optional<save::model::Ride&> found = ride_of(&world->rides, action.ride);
        save::model::Ride& ride = *found;
        const std::string_view symbol = ride.trains.front().symbol;
        const std::optional<const TrainKind&> kind = kind_named(world, index_of(world, &ride), symbol.substr(0, symbol.find(':')));
        refit(world, action.ride, &ride, &*kind, action.trains, action.cars);
    }

    Outcome check(const World* world, const SetCarKind* action)
    {
        const std::optional<save::model::Ride&> ride = ride_of(&world->rides, action->ride);
        if (!ride || !kind_named(world, index_of(world, &*ride), action->train))
            return std::unexpected(Refusal::Missing);
        if (riders_aboard(world, action->ride))
            return std::unexpected(Refusal::Forbidden);
        return Checked { };
    }

    void apply(World* world, const SetCarKind* action)
    {
        const std::optional<save::model::Ride&> found = ride_of(&world->rides, action->ride);
        save::model::Ride& ride = *found;
        const std::optional<const TrainKind&> named = kind_named(world, index_of(world, &ride), action->train);
        const TrainKind& kind = *named;
        ride.trains.assign(1, save::model::Train { .symbol = std::format("{}:rit", kind.name), .overlay_path = kind.overlay_path });
        // Its stations take the platforms its train names, where the train names some; else its kind's.
        // shortcut: a train naming none keeps the platforms of the train before it; upgrade by keeping the kind's own
        // platform type apart if a ride offers trains of both sorts.
        if (!kind.platform.empty())
            ride.platform_type = kind.platform;
        refit(world, action->ride, &ride, &kind, 1, kind.usual_cars);
        world->changed.rekinded_rides.push_back(action->ride);
        update_platforms(world, index_of(world, &ride));
    }

} // namespace rct3::simulation::actions
