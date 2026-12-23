// SPDX-License-Identifier: GPL-3.0-or-later
//
// The car of a tower ridden up and down, as an observation tower's cabin or an elevator's car: carried up the tower
// at the ride's fixed speed and back down to where it set off, gravity aside. It eases off from where it set off,
// slowed to a crawl as it comes to where it stops. At the top it waits the ride's time there, or stops at the
// station there, a stop of its train (Coaster::stops), for its riders to get off and others on.
#pragma once

#include "core/types.hpp"
#include "simulation/coaster.hpp"

namespace rct3::simulation
{

    /// Moves the running car of `coaster`, a tower ridden up and down (Shuttle::UpAndDown), on by `seconds`. Whether
    /// it is back where it set off, where it stops. At a station at the top it stops too, no longer running, but this
    /// gives false.
    bool drive_up_and_down(Coaster* coaster, f32 seconds);

} // namespace rct3::simulation
