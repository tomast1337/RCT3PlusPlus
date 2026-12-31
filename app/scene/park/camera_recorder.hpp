// SPDX-License-Identifier: GPL-3.0-or-later
//
// The flying camera in a played park: the park's camera flights (park/camera_flight.hpp), and the recorder window
// they are recorded, played and kept in (ui/screens/park_view/camera_recorder.hpp), which the Lean name cheat
// opens. A flight plays in the main view through the scene's keyed camera flight, as a script's does.
//
// Recording adds the view to the flight picked every half second; a waypoint adds it once, a few seconds after the
// point before. Flights are saved to and loaded from the player's camera flights folder, a file each, named
// after the flight.
#pragma once

#include "core/types.hpp"
#include "park/camera_flight.hpp"
#include "park/camera_path.hpp"
#include "units/units.hpp"

#include <optional>
#include <vector>

namespace rct3::ui
{
    struct InterfaceAssets;
} // namespace rct3::ui

namespace rct3::scene::park
{

    struct ParkScene;

    struct ParkCameraRecorder
    {
        std::vector<rct3::park::CameraFlight> flights; ///< The park's, saved with it
        std::optional<usize> picked;                   ///< In the window, as it last showed
        std::optional<usize> playing;                  ///< The flight the view flies, while it does
        bool recording = false;
        units::Seconds since_point { }; ///< While recording, since the last point was added
    };

    /// Opens the recorder, when it is not open.
    void open_camera_recorder(ParkScene* scene, const ui::InterfaceAssets* assets);

    /// Follows the recorder: what the player asked of it since the last frame, a point recorded `elapsed` seconds on,
    /// and what it shows.
    void update_camera_recorder(ParkScene* scene, const ui::InterfaceAssets* assets, units::Seconds elapsed);

    /// Plays flight `flight` of the park from its start in the main view, its points joined as `easing` gives; false
    /// when there is no such flight or it has no points.
    bool play_camera_flight(ParkScene* scene, usize flight, rct3::park::Easing easing);

} // namespace rct3::scene::park
