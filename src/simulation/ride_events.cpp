// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/ride_events.hpp"

#include "core/function_ref.hpp"
#include "core/types.hpp"
#include "random/generator.hpp"
#include "save/model/raw_parts.hpp"
#include "simulation/coaster.hpp"
#include "simulation/components.hpp"
#include "simulation/entt.hpp"
#include "simulation/rides.hpp"
#include "simulation/sim_world.hpp"
#include "simulation/systems.hpp"
#include "simulation/tuning.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>
#include <variant>

namespace rct3::simulation
{

    namespace
    {
        /// The value of `object`'s field at `path`, when it is there and a `T`.
        template<typename T> std::optional<T> value_at(const save::model::RawObject* object, std::string_view path)
        {
            const auto field = std::ranges::find(object->fields, path, &save::model::RawField::path);
            const T* value = field == object->fields.end() ? nullptr : std::get_if<T>(&field->value);
            return value != nullptr ? std::optional(*value) : std::nullopt;
        }
    } // namespace

    usize import_ride_events(SimWorld* world, const save::model::RawParts* parts, std::function_ref<std::optional<units::Seconds>(u64)> length_of)
    {
        std::vector<RideEvent> events;
        for (const save::model::RawObject& o : parts->objects)
        {
            if (o.class_name != save::model::kRideEventClass)
                continue;
            const auto scenery = value_at<save::model::RawRef>(&o, "\"SceneryItem\""); // The quotes are part of its name
            const auto length = scenery ? length_of(scenery->id) : std::nullopt;
            if (!length)
                continue;
            const i64 kind = value_at<i64>(&o, "EventType").value_or(0);
            events.push_back({ .object = scenery->id, .kind = kind >= 0 && kind <= std::to_underlying(RideEventKind::Truck) ? static_cast<RideEventKind>(kind) : RideEventKind::Plain, .length = *length });
        }
        for (const save::model::RawObject& o : parts->objects)
        {
            if (o.class_name != save::model::kTrackPieceClass)
                continue;
            const i64 triggers = value_at<i64>(&o, save::model::kRideEventTriggers).value_or(0);
            for (i64 i = 0; i < triggers; ++i)
            {
                const auto target = value_at<save::model::RawRef>(&o, std::format("{}[{}].TargetObject", save::model::kRideEventTriggers, i));
                // A park keeps triggers whose event is long gone.
                const auto event = target ? std::ranges::find(events, target->id, &RideEvent::object) : events.end();
                if (event != events.end() && value_at<bool>(&o, std::format("{}[{}].Trigger", save::model::kRideEventTriggers, i)).value_or(false))
                    event->pieces.push_back(o.id);
            }
        }
        for (RideEvent& event : events)
            world->registry.emplace<RideEvent>(world->registry.create(), std::move(event));
        return events.size();
    }

    std::optional<units::Seconds> event_motion(const entt::registry* r, u64 object)
    {
        for (const auto [e, event] : r->view<const RideEvent>().each())
            if (event.object == object)
                return event.into;
        return std::nullopt;
    }

    bool front_reached(const Coaster* train, f32 at)
    {
        const f32 length = train->length();
        f32 moved = train->at - train->was_at;
        if (train->closed && moved < -length / 2)
            moved += length; // Round past the track's end
        f32 ahead = at - train->was_at;
        if (train->closed && ahead <= 0)
            ahead += length;
        return ahead > 0 && ahead <= moved;
    }

    void step_ride_events(SimWorld* world, std::optional<profiling::Scope>* phase)
    {
        entt::registry& r = world->registry;
        const auto events = r.view<RideEvent>();
        if (events.empty())
            return;
        phase->emplace("Ride events");
        const f32 now = static_cast<f32>(world->tick) * kTickSeconds;
        for (const auto [e, event] : events.each())
            if (event.into && (event.into->value += kTickSeconds) >= event.length.value)
                event.into.reset();
        for (const auto [ride, fleet] : r.view<const Trains>().each())
            for (usize t = 0; t < fleet.trains.size(); ++t)
            {
                const Coaster& train = fleet.trains[t];
                if (train.crashed || train.splashed || train.at == train.was_at)
                    continue;
                for (const auto [e, event] : events.each())
                {
                    // By place along the way, as a train run out and back comes to each piece twice.
                    bool reached = false;
                    for (usize p = 0; p < train.piece_ids.size() && p < train.piece_starts.size() && !reached; ++p)
                        reached = std::ranges::contains(event.pieces, train.piece_ids[p]) && front_reached(&train, train.piece_starts[p]);
                    // shortcut: a second train that passes during that time finds it playing, and its riders say nothing; upgrade
                    // when a park with two trains so close shows what they do.
                    if (!reached || event.into)
                        continue;
                    event.into = units::Seconds { };
                    if (t >= fleet.riders.size())
                        continue;
                    for (const entt::entity rider : fleet.riders[t])
                    {
                        ThoughtKind said = ThoughtKind::RideEvent;
                        if (event.kind != RideEventKind::Plain && random::chance(&r.get<Dice>(rider).state, kTuning.thoughts.names_event.value))
                            said = event.kind == RideEventKind::Shark ? ThoughtKind::SharkEvent : ThoughtKind::TruckEvent;
                        think(&r, rider, said, e, now);
                    }
                }
            }
    }

} // namespace rct3::simulation
