// SPDX-License-Identifier: GPL-3.0-or-later
//
// Parts of an original park that rct3++ has little behaviour for yet, kept as the file holds them so that our own save
// carries them on: riders' and walkers' sessions on attractions and the ways animals walk, ride events and the track
// that sets them off (simulation/ride_events.hpp acts on those), jumping fountains, the structure clipboard and rides'
// scenery selections, animals' toys, cars' water tanks and particle effects, fake queues, camera flights, placed items'
// own texture maps, photo spots' views, viewing galleries' animal slots, and the colours of placed items' lights where
// they are not the items' own.
//
// Each object is kept field by field. Nested lists and structs are flattened into paths ("Route[1].Position"), a
// list also giving its length under its own path; references are the ids the file gives, which name objects of
// the original park our save keeps whole. Fields a load leaves on purpose (save/left_out.hpp) are not kept. Of
// some classes only a few fields are kept, and only from objects where one of them holds something (or differs from
// the field it most often equals).
//
// What most of the other fields mean is still to be checked in game; nothing acts on them yet. Camera flights are kept
// here as well, but the flying camera reads them from the original park itself (park/camera_flight.hpp).
#pragma once

#include "core/types.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rct3::save::model
{

    /// The classes of the parts that ride events are read from (simulation/ride_events.hpp).
    inline constexpr std::string_view kRideEventClass = "RideEventBehaviour";
    inline constexpr std::string_view kTrackPieceClass = "TrackPiece";
    inline constexpr std::string_view kRideEventTriggers = "RideEventTriggers"; ///< The track piece's list of events it sets off

    /// An id of an object of the original park, 0 for none.
    struct RawRef
    {
        u64 id = 0;
        bool operator==(const RawRef&) const = default;
    };

    /// One value as the file holds it: a list's length, a bool, an integer, a float, text, a reference, the floats
    /// of a vector, orientation or matrix, or the bytes of a value of a type not understood.
    using RawValue = std::variant<std::monostate, bool, i64, f32, std::string, RawRef, std::vector<f32>, std::vector<u8>>;

    struct RawField
    {
        std::string path { };
        ValueKind kind = ValueKind::Raw;
        RawValue value { }; ///< A list's length as i64
        bool operator==(const RawField&) const = default;
    };

    struct RawObject
    {
        u64 id = 0;
        std::string class_name { };
        std::vector<RawField> fields { };
        bool operator==(const RawObject&) const = default;
    };

    // shortcut: all but ride events kept, never acted on: riders saved mid-session start their visit to the attraction
    // again, and fountains, clipboard structures, toys, water tanks, car particles, fake queues, texture maps,
    // photo spot views, gallery slots and light colours of an original park do nothing in rct3++, and a light's
    // colours do not follow its item being repainted or
    // removed; give each its own model when its feature comes (#356).
    /// A park-wide value of the simulation, so a snapshot of the park writes it.
    struct RawParts
    {
        std::vector<RawObject> objects { }; ///< In the file's order
    };

    /// The parts of `file` above, every field they keep looked up.
    [[nodiscard]] RawParts read_raw_parts(const SaveFile* file, const ObjectIndex* index);

} // namespace rct3::save::model
