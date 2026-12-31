// SPDX-License-Identifier: GPL-3.0-or-later
//
// A camera flight the player records with the flying camera: a name, a speed and a list of points, each a place
// for the camera, where it looks and a time. A park keeps its flights, one object each, and a flight file (.fcr)
// holds one alone; both are save containers (save/save_file.hpp), the file with the full header and its checksum.
// The object is of class FlyingCameraRoute:
//   Flags  int32    0 in every park we have; older parks lack it
//   Name   string
//   Route  list     the points, each a struct of Control, Position and Target (vector3) and Time (float32)
//   Speed  float32  about 0.9 to 1.8 in the parks we have
// In the parks we have, the first point's time is 0 and the others' some seconds each, not growing from point to
// point, so each is the time from the point before. Target is the way the camera looks, 10 meters long each time,
// not a point in the park. Control is 0 in some flights and in others about a third of the way to the next point, as
// a curve's handle; a flight plays along automatic curves (park/camera_path.hpp), which come out much the same, so it
// is kept as the file holds it and not used. How the speed is meant to act is still to check in game: a flight plays
// its times over its speed.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "park/camera.hpp"
#include "park/camera_path.hpp"

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rct3::save
{
    struct SaveFile;
} // namespace rct3::save

namespace rct3::park
{

    struct FlightPoint
    {
        glm::vec3 position { 0.0f }; ///< Position
        glm::vec3 target { 0.0f };   ///< Target: the way the camera looks, kTargetDistance long
        glm::vec3 control { 0.0f };  ///< Control
        f32 time = 0;                ///< Time, seconds
        bool operator==(const FlightPoint&) const = default;
    };

    struct CameraFlight
    {
        u64 id = 0; ///< The object's id in the park it was read from; 0 for one from a file
        std::string name { };
        f32 speed = 1;
        std::optional<i32> flags { }; ///< None where the park has no such field
        std::vector<FlightPoint> points { };
        bool operator==(const CameraFlight&) const = default;
    };

    enum class FlightError : u8
    {
        Container, ///< Not a readable save container
        NoFlight,  ///< It holds no flight
        BadObject, ///< The flight could not be decoded or written
    };

    [[nodiscard]] const char* to_string(FlightError e) noexcept;

    /// How long a point's target is, as the parks' flights hold it.
    inline constexpr f32 kTargetDistance = 10;

    /// The keyed path `flight` plays: a key for each point, its eye at the point's place looking the way its target goes, each
    /// reached the point's time after the one before, over the flight's speed; the curves between keys as `easing`
    /// says. None for a flight without points.
    [[nodiscard]] std::vector<CameraKey> flight_keys(const CameraFlight* flight, Easing easing);
    /// A point where `camera` looks from, `time` after the point before.
    [[nodiscard]] FlightPoint flight_point(const ParkCamera* camera, f32 time);

    /// Every flight of the park `file`, in the file's order.
    [[nodiscard]] std::vector<CameraFlight> flights_in(const save::SaveFile* file);
    /// The flight in a flight file.
    [[nodiscard]] std::expected<CameraFlight, FlightError> read_flight(std::span<const std::byte> data);
    /// `flight` as a flight file; a flight without flags is written with 0.
    [[nodiscard]] std::expected<std::vector<std::byte>, FlightError> write_flight(const CameraFlight* flight);

} // namespace rct3::park
