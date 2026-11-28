// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actions on a tracked ride's trains: how many it runs and how many cars each has, and which kind of train it runs.
// Both fit the trains to its course from the record of its kind of train (simulation::TrainKind), which whoever runs
// the park keeps for it from the car models it loads, and stand them on the course. None changes while riders are
// aboard.
#pragma once

#include "save/model/rides.hpp"
#include "simulation/actions/world.hpp"

#include <string>

namespace rct3::simulation::actions
{

    /// Gives the tracked ride saved under `ride` `trains` trains of `cars` cars of the kind it runs, as many as its
    /// course takes; below one car, as many as its kind usually has.
    struct SetTrains
    {
        save::model::ObjectId ride = 0;
        i32 trains = 1;
        i32 cars = 0;
    };

    /// Gives the tracked ride saved under `ride` one train of the kind named `train`, as many cars long as that kind
    /// usually is.
    struct SetCarKind
    {
        save::model::ObjectId ride = 0;
        std::string train { };
    };

    [[nodiscard]] Outcome check(const World& world, const SetTrains& action);
    void apply(World& world, const SetTrains& action);
    [[nodiscard]] Outcome check(const World& world, const SetCarKind& action);
    void apply(World& world, const SetCarKind& action);

} // namespace rct3::simulation::actions
