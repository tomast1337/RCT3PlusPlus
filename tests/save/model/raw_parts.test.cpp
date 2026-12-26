// SPDX-License-Identifier: GPL-3.0-or-later
#include "save/model/raw_parts.hpp"

#include "core/types.hpp"
#include "parkfile/park_file.hpp"
#include "save/left_out.hpp"
#include "save/save_file.hpp"
#include "save/value.hpp"
#include "simulation/sim_world.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <string>
#include <variant>
#include <vector>

using namespace rct3;
using namespace rct3::save;
using namespace rct3::save::model;

namespace
{

    // A minimal writer of the save container, enough for a few invented objects.
    struct Bytes
    {
        std::vector<std::byte> v;
        Bytes& put(const void* p, usize n)
        {
            const auto* b = static_cast<const std::byte*>(p);
            v.insert(v.end(), b, b + n);
            return *this;
        }
        Bytes& put_u8(u8 x)
        {
            return put(&x, 1);
        }
        Bytes& put_u16(u16 x)
        {
            return put(&x, 2);
        }
        Bytes& put_u32(u32 x)
        {
            return put(&x, 4);
        }
        Bytes& put_i32(i32 x)
        {
            return put(&x, 4);
        }
        Bytes& put_u64(u64 x)
        {
            return put(&x, 8);
        }
        Bytes& put_f32(f32 x)
        {
            return put(&x, 4);
        }
        Bytes& cat(const Bytes* o)
        {
            v.insert(v.end(), o->v.begin(), o->v.end());
            return *this;
        }
        Bytes& name(std::string s)
        {
            put_u16(static_cast<u16>(s.size()));
            for (const char c : s)
                put_u8(static_cast<u8>(c));
            return *this;
        }
        Bytes& blob(const Bytes* payload)
        {
            put_u32(static_cast<u32>(payload->v.size()));
            return cat(payload);
        }
    };

    struct Attr
    {
        std::string name, type;
        u32 size = 0;
        std::vector<Attr> children;
    };

    void write_class(Bytes* b, std::string name, std::vector<Attr> attrs)
    {
        const auto write_attr = [](this const auto& self, Bytes* out, const Attr* a) -> void {
            out->name(a->name).name(a->type).put_u32(a->size).put_u32(static_cast<u32>(a->children.size()));
            for (const Attr& c : a->children)
                self(out, &c);
        };
        b->name(name).put_u32(static_cast<u32>(attrs.size()));
        for (const Attr& a : attrs)
            write_attr(b, &a);
    }

    /// An invented park: a guest's session at a stall (its place skipped as rebuilt), two track pieces, one of
    /// which sets off a ride event and one whose lists are empty and whose walkers' list points at nothing, and a
    /// camera flight of one point, and two lamps.
    std::vector<std::byte> small_park()
    {
        Bytes b;
        b.put_u32(4);
        write_class(&b, "StallPersonInfo", { { "Matrix", "matrix44", 64, { } }, { "Person", "reference", 8, { } }, { "State", "int32", 4, { } }, { "WaitTime", "float32", 4, { } } });
        write_class(&b, "TrackPiece", { { "RideEventTriggers", "array", 0, { { "SourceObject", "reference", 8, { } }, { "Trigger", "bool", 1, { } } } }, { "Symbol", "int32", 4, { } }, { "WalkAlongTrackPersonInfosOnTrackPiece", "reference", 8, { } } });
        write_class(&b, "FlyingCameraRoute", { { "Route", "array", 0, { { "Position", "vector3", 12, { } }, { "Time", "float32", 4, { } } } }, { "Speed", "float32", 4, { } } });
        const std::vector<Attr> colours { { "COL0", "int32", 4, { } }, { "COL1", "int32", 4, { } }, { "COL2", "int32", 4, { } } };
        write_class(&b, "SceneryItem", { { "FlexiColourField", "struct", 12, colours }, { "LightFlexiColourField", "struct", 12, colours } });

        b.put_u32(6);
        Bytes seat;
        for (i32 i = 0; i < 16; ++i)
            seat.put_f32(i % 5 == 0 ? 1.0f : 0.0f);
        seat.put_u64(40).put_i32(3).put_f32(12.5f);
        b.put_u32(0).put_u64(10).cat(&seat);

        Bytes triggers;
        triggers.put_u32(1).put_u64(40).put_u8(1);
        Bytes piece;
        piece.blob(&triggers).put_i32(7).put_u64(0);
        b.put_u32(1).put_u64(20).cat(&piece);
        Bytes nothing;
        nothing.put_u32(0);
        Bytes bare;
        bare.blob(&nothing).put_i32(8).put_u64(999);
        b.put_u32(1).put_u64(21).cat(&bare);

        Bytes route;
        route.put_u32(1).put_f32(1).put_f32(2).put_f32(3).put_f32(0.5f);
        Bytes flight;
        flight.blob(&route).put_f32(1.75f);
        b.put_u32(2).put_u64(30).cat(&flight);

        // A lamp whose light is coloured as the lamp, and one whose light is not.
        b.put_u32(3).put_u64(50).put_i32(3).put_i32(18).put_i32(0).put_i32(3).put_i32(18).put_i32(0);
        b.put_u32(3).put_u64(51).put_i32(3).put_i32(18).put_i32(0).put_i32(0).put_i32(0).put_i32(7);
        return b.v;
    }

    const RawField* field(const RawObject* o, std::string_view path)
    {
        const auto f = std::ranges::find(o->fields, path, &RawField::path);
        return f != o->fields.end() ? &*f : nullptr;
    }

} // namespace

TEST_CASE("read_raw_parts keeps sessions, ride events and camera flights field by field, and leaves them read")
{
    const std::vector<std::byte> bytes = small_park();
    const FieldReads reads(bytes);
    const auto file = read_save(bytes, { .verify_checksum = false });
    REQUIRE(file);
    const ObjectIndex index(&*file);
    const RawParts parts = read_raw_parts(&*file, &index);

    REQUIRE(parts.objects.size() == 4); // The bare track piece holds nothing, the first lamp's light is its own colour
    const RawObject& seat = parts.objects[0];
    CHECK(seat.id == 10);
    CHECK(seat.class_name == "StallPersonInfo");
    CHECK(field(&seat, "Matrix") == nullptr); // Left on purpose
    REQUIRE(field(&seat, "Person"));
    CHECK(std::get<RawRef>(field(&seat, "Person")->value).id == 40);
    CHECK(std::get<i64>(field(&seat, "State")->value) == 3);
    CHECK(std::get<f32>(field(&seat, "WaitTime")->value) == 12.5f);

    const RawObject& piece = parts.objects[1];
    CHECK(piece.id == 20);
    CHECK(field(&piece, "Symbol") == nullptr); // Only the ride events and walkers of a piece are kept
    CHECK(field(&piece, "WalkAlongTrackPersonInfosOnTrackPiece") == nullptr);
    CHECK(std::get<i64>(field(&piece, "RideEventTriggers")->value) == 1);
    CHECK(std::get<RawRef>(field(&piece, "RideEventTriggers[0].SourceObject")->value).id == 40);
    CHECK(std::get<bool>(field(&piece, "RideEventTriggers[0].Trigger")->value));

    const RawObject& flight = parts.objects[2];
    REQUIRE(field(&flight, "Route[0].Position"));
    CHECK(field(&flight, "Route[0].Position")->kind == ValueKind::Vector3);
    CHECK(std::get<std::vector<f32>>(field(&flight, "Route[0].Position")->value) == std::vector<f32> { 1, 2, 3 });
    CHECK(std::get<f32>(field(&flight, "Speed")->value) == 1.75f);

    const RawObject& lamp = parts.objects[3];
    CHECK(lamp.id == 51);
    CHECK(field(&lamp, "FlexiColourField.COL0") == nullptr);
    CHECK(std::get<i64>(field(&lamp, "LightFlexiColourField.COL2")->value) == 7);

    // Left unread: the piece's own other field, and the lamps' own colours, which the world's loader reads.
    const LeftOut left = left_out(&*file, &reads);
    REQUIRE(left.classes.size() == 2);
    CHECK(left.classes[0].name == "TrackPiece");
    CHECK(left.classes[0].fields == std::vector<std::string> { "Symbol" });
    CHECK(left.classes[1].name == "SceneryItem");
    CHECK(left.classes[1].fields == std::vector<std::string> { "FlexiColourField.COL0", "FlexiColourField.COL1", "FlexiColourField.COL2" });
}

TEST_CASE("a park's raw parts come back from our own park file as they went in")
{
    const std::vector<std::byte> bytes = small_park();
    const auto file = read_save(bytes, { .verify_checksum = false });
    REQUIRE(file);
    const ObjectIndex index(&*file);
    simulation::SimWorld world;
    world.registry.ctx().emplace<RawParts>(read_raw_parts(&*file, &index));

    const auto read = parkfile::read_park_file(parkfile::write_park_file(&world));
    REQUIRE_MESSAGE(read, read.error());
    const RawParts* back = read->registry.ctx().find<RawParts>();
    REQUIRE(back != nullptr);
    const RawParts& was = world.registry.ctx().get<RawParts>();
    CHECK(back->objects == was.objects);
    CHECK(std::get<f32>(field(&back->objects[0], "WaitTime")->value) == 12.5f);
}
