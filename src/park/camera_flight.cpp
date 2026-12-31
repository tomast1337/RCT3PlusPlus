// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/camera_flight.hpp"

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace rct3::park
{

    namespace
    {

        constexpr std::string_view kRouteClass = "FlyingCameraRoute";
        /// The header of the newer effect files, which a flight file shares.
        constexpr save::Header kFileHeader { .words = { 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 0 } };

        glm::vec3 vector(const save::Value* parent, std::string_view name)
        {
            const auto v = parent->field(name);
            if (!v || v->kind() != save::ValueKind::Vector3 || v->floats().size() != 3)
                return glm::vec3 { 0.0f };
            return { v->floats()[0], v->floats()[1], v->floats()[2] };
        }

        CameraFlight flight_of(const save::DecodedObject* o)
        {
            CameraFlight flight { .id = o->id };
            if (const auto v = o->find("Name"); v && v->kind() == save::ValueKind::String)
                flight.name = std::string(v->text());
            if (const auto v = o->find("Speed"); v && v->kind() == save::ValueKind::Float)
                flight.speed = v->as_float();
            if (const auto v = o->find("Flags"); v && v->kind() == save::ValueKind::Integer)
                flight.flags = static_cast<i32>(v->as_integer());
            if (const auto route = o->find("Route"); route && route->kind() == save::ValueKind::List)
                for (const save::Value& p : route->items())
                {
                    const auto time = p.field("Time");
                    flight.points.push_back(
                        {
                            .position = vector(&p, "Position"),
                            .target = vector(&p, "Target"),
                            .control = vector(&p, "Control"),
                            .time = time && time->kind() == save::ValueKind::Float ? time->as_float() : 0.0f,
                        });
                }
            return flight;
        }

    } // namespace

    const char* to_string(FlightError e) noexcept
    {
        switch (e)
        {
            case FlightError::Container:
                return "not a readable container";
            case FlightError::NoFlight:
                return "no camera flight in it";
            case FlightError::BadObject:
                return "the flight could not be decoded or written";
        }
        return "unknown";
    }

    std::vector<CameraKey> flight_keys(const CameraFlight* flight, Easing easing)
    {
        // A flight with no speed of its own plays at the speed it was recorded at.
        const f32 speed = flight->speed > 0 && std::isfinite(flight->speed) ? flight->speed : 1.0f;
        std::vector<CameraKey> keys;
        units::Seconds at { };
        for (const FlightPoint& p : flight->points)
        {
            if (!keys.empty() && std::isfinite(p.time))
                at += units::Seconds { std::max(p.time, 0.0f) / speed };
            keys.push_back({ .time = at, .from = p.position, .at = p.position + p.target, .easing = easing });
        }
        return keys;
    }

    FlightPoint flight_point(const ParkCamera* camera, f32 time)
    {
        const glm::vec3 from = eye(camera);
        return { .position = from, .target = eye_forward(camera) * kTargetDistance, .time = time };
    }

    std::vector<CameraFlight> flights_in(const save::SaveFile* file)
    {
        std::vector<CameraFlight> flights;
        for (const save::Object& o : file->objects)
            if (o.class_index < file->classes.size() && file->classes[o.class_index].name == kRouteClass)
                if (const auto decoded = save::decode_object(file, &o))
                    flights.push_back(flight_of(&*decoded));
        return flights;
    }

    std::expected<CameraFlight, FlightError> read_flight(std::span<const std::byte> data)
    {
        const auto file = save::read_save(data, { .verify_checksum = false });
        if (!file)
            return std::unexpected(FlightError::Container);
        const auto root = std::ranges::find_if(file->objects, [&](const save::Object& o) { return o.class_index < file->classes.size() && file->classes[o.class_index].name == kRouteClass; });
        if (root == file->objects.end())
            return std::unexpected(FlightError::NoFlight);
        const auto decoded = save::decode_object(&*file, &*root);
        if (!decoded)
            return std::unexpected(FlightError::BadObject);
        CameraFlight flight = flight_of(&*decoded);
        flight.id = 0;
        return flight;
    }

    std::expected<std::vector<std::byte>, FlightError> write_flight(const CameraFlight* flight)
    {
        using save::Attribute;
        using save::Value;
        using save::ValueKind;
        const Attribute vec3[3] = { { .name = "Control", .type = "vector3", .size = 12 }, { .name = "Position", .type = "vector3", .size = 12 }, { .name = "Target", .type = "vector3", .size = 12 } };
        const save::Class route {
            .name = kRouteClass,
            .attributes = {
                { .name = "Flags", .type = "int32", .size = 4 },
                { .name = "Name", .type = "string" },
                { .name = "Route", .type = "list", .children = { vec3[0], vec3[1], vec3[2], { .name = "Time", .type = "float32", .size = 4 } } },
                { .name = "Speed", .type = "float32", .size = 4 },
            },
        };
        std::vector<Value> points;
        for (const FlightPoint& p : flight->points)
        {
            std::vector<Value> v;
            for (const glm::vec3 at : { p.control, p.position, p.target })
                v.push_back(Value::make_floats(ValueKind::Vector3, { at.x, at.y, at.z }));
            v.push_back(Value::make_float(p.time));
            points.push_back(Value::make_struct({ "Control", "Position", "Target", "Time" }, std::move(v)));
        }
        std::vector<Value> fields;
        fields.push_back(Value::make_integer(flight->flags.value_or(0)));
        fields.push_back(Value::make_string(flight->name));
        fields.push_back(Value::make_list(std::move(points)));
        fields.push_back(Value::make_float(flight->speed));
        const Value object = Value::make_struct({ "Flags", "Name", "Route", "Speed" }, std::move(fields));
        const auto payload = save::encode_object(&route, &object);
        if (!payload)
            return std::unexpected(FlightError::BadObject);
        const save::ObjectRecord record { .class_index = 0, .id = 1, .payload = *payload };
        auto file = save::write_save(kFileHeader, std::span(&route, 1), std::span(&record, 1));
        if (!file)
            return std::unexpected(FlightError::BadObject);
        return std::move(*file);
    }

} // namespace rct3::park
