// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/train_fit.hpp"

#include "core/types.hpp"
#include "park/ride/cars.hpp"
#include "simulation/coaster.hpp"
#include "simulation/import_park.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace rct3::simulation
{

    units::Mass train_mass(const TrainKind* kind, const save::model::Train* train)
    {
        units::Mass mass { };
        for (const save::model::Car& car : train->cars)
            if (car.design_slot >= 0 && static_cast<usize>(car.design_slot) < kind->designs.size() && kind->designs[static_cast<usize>(car.design_slot)])
                mass.value += kind->designs[static_cast<usize>(car.design_slot)]->mass.value;
        return mass;
    }

    std::optional<FittedTrains> fit_trains(save::model::Ride* ride, const TrainKind* kind, std::optional<const rct3::park::track::TrackCourse&> course, std::optional<u32> most_trains, i32 trains, i32 cars)
    {
        if (ride->trains.empty() || trains < 1 || cars < 1)
            return std::nullopt;
        std::array<bool, 6> filled { };
        for (usize slot = 0; slot < filled.size(); ++slot)
            filled[slot] = kind->designs[slot].has_value();
        // How each car of a train filling `slots` sits, by car; one without a model of its own takes no room.
        const auto fits_of = [&](const std::vector<usize>& slots) {
            std::vector<rct3::park::object::CarFit> fits;
            for (const usize slot : slots)
                fits.push_back(kind->designs[slot] && kind->designs[slot]->fit ? *kind->designs[slot]->fit : rct3::park::object::CarFit { });
            return fits;
        };
        // On a course with a station, as many cars as its shortest station takes, as in the game; where even the
        // fewest its kind allows do not fit, that many all the same, so that any circuit runs.
        if (course && ride->mode != save::model::OperatingMode::MiniGolf && std::ranges::contains(course->kinds, rct3::park::track::CourseKind::Station))
        {
            const i32 fewest = std::min(kind->fewest_cars, cars);
            std::vector<f32> lengths;
            for (i32 n = 1; n <= cars; ++n)
                lengths.push_back(rct3::park::track::train_length(fits_of(rct3::park::ride::car_slots(n, filled))));
            const i32 fit = rct3::park::track::cars_fitting(&*course, lengths, fewest);
            cars = fit > 0 ? fit : fewest;
        }
        // No longer than the track a lift's car carries.
        if (kind->lift_carries)
            while (cars > 1 && rct3::park::track::train_length(fits_of(rct3::park::ride::car_slots(cars, filled))) > kind->lift_carries->value)
                --cars;
        // A car more where those there have no seat, as a front car alone may have none.
        while (cars < 2 && std::ranges::none_of(rct3::park::ride::car_slots(cars, filled), [&](usize slot) { return kind->designs[slot] && kind->designs[slot]->seats > 0; }))
            ++cars;
        const std::vector<usize> slots = rct3::park::ride::car_slots(cars, filled);
        FittedTrains fitted { .fits = fits_of(slots) };
        if (std::ranges::none_of(slots, [&](usize slot) { return kind->designs[slot] && kind->designs[slot]->fit; }))
            fitted.fits.clear(); // Nothing to stand them by
        // As many trains as the course takes; a shuttle runs one.
        if (const auto coaster = course ? coaster_of(&*course, ride) : std::nullopt; coaster && coaster->shuttle != Shuttle::None)
            trains = 1;
        else if (course)
            trains = std::min(trains, rct3::park::track::trains_fitting(&*course, fitted.fits, ride->options.block_sectioned, most_trains));
        const std::string symbol = ride->trains.front().symbol;
        const std::string path = ride->trains.front().overlay_path;
        ride->trains.assign(static_cast<usize>(trains), save::model::Train { });
        ride->seats.clear();
        for (i32 t = 0; t < trains; ++t)
        {
            save::model::Train& train = ride->trains[static_cast<usize>(t)];
            train.symbol = symbol;
            train.overlay_path = path;
            for (usize car = 0; car < slots.size(); ++car)
            {
                const auto& seated = kind->designs[slots[car]];
                fitted.arms = fitted.arms || (seated && seated->arms);
                train.cars.push_back({ .index = static_cast<i32>(car), .car_count = static_cast<i32>(slots.size()), .design_slot = static_cast<i32>(slots[car]) });
                for (u32 seat = 0; seated && seat < seated->seats; ++seat)
                    ride->seats.push_back({ .car = static_cast<i32>(car), .seat = static_cast<i32>(seat), .train = t });
            }
            train.length = { rct3::park::track::train_length(fitted.fits) };
        }
        ride->train_count.emplace(trains);
        ride->cars_per_train.emplace(cars);
        return fitted;
    }

    void stand_trains(save::model::Ride* ride, const rct3::park::track::TrackCourse* course, std::span<const rct3::park::object::CarFit> fits)
    {
        const auto coaster = coaster_of(course, ride);
        // Boats wait along their dock back from where they set off, at its end.
        const bool boats = ride->mode == save::model::OperatingMode::Boat || ride->mode == save::model::OperatingMode::WaterTransport;
        if ((!coaster && !boats) || ride->trains.empty())
            return;
        if (!coaster)
        {
            f32 front = course->length();
            for (save::model::Train& train : ride->trains)
            {
                rct3::park::track::stand_train(course, &train, fits, std::max(front, 0.0f));
                front -= train.length.value + rct3::park::track::kTrainGap;
            }
            return;
        }
        // A pool slide's track has an open end: its first car waits at the station, and the rest are out of sight
        // past that end, as if gone off it, and come back to the station one at a time.
        if (coaster->splash_out)
        {
            for (usize t = 0; t < ride->trains.size(); ++t)
                rct3::park::track::stand_train(course, &ride->trains[t], fits, t == 0 ? coaster->start : course->length());
            return;
        }
        // Spread over its stations; those with no room are left out, as the game does.
        const std::vector<f32> fronts = rct3::park::track::train_fronts(course, coaster->start, ride->trains.front().length.value, static_cast<i32>(ride->trains.size()), ride->options.block_sectioned);
        const auto kept = static_cast<i32>(fronts.size());
        ride->trains.resize(fronts.size());
        std::erase_if(ride->seats, [&](const auto& seat) { return seat.train >= kept; });
        ride->train_count.emplace(kept);
        for (usize t = 0; t < fronts.size(); ++t)
            rct3::park::track::stand_train(course, &ride->trains[t], fits, fronts[t]);
    }

} // namespace rct3::simulation
