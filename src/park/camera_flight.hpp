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
// point, so each looks to be the time from the point before. Where the camera looks is about 10 meters from its
// place each time, so Target reads as the way it looks rather than a point in the park. Control is 0 in some
// flights and a place near the points in others. What these mean when a flight plays is still to check in game;
// they are kept as the file holds them.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"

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
        glm::vec3 target { 0.0f };   ///< Target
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

    /// Every flight of the park `file`, in the file's order.
    [[nodiscard]] std::vector<CameraFlight> flights_in(const save::SaveFile* file);
    /// The flight in a flight file.
    [[nodiscard]] std::expected<CameraFlight, FlightError> read_flight(std::span<const std::byte> data);
    /// `flight` as a flight file; a flight without flags is written with 0.
    [[nodiscard]] std::expected<std::vector<std::byte>, FlightError> write_flight(const CameraFlight* flight);

} // namespace rct3::park
