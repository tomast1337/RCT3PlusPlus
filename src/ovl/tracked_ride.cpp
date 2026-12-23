// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/tracked_ride.hpp"

#include "core/types.hpp"
#include "ovl/track_section.hpp"

#include <algorithm>
#include <cstring>

namespace rct3::ovl
{

    namespace
    {

        constexpr usize kHeaderSize = 0x28; // the no-stream fields shared by all attractions
        constexpr usize kLaterSize = 0x130; // up to and including the pointer to the attraction fields
        constexpr detail::AttractionLayout kFields { .type_id = 0x00, .name_text = 0x04, .description_text = 0x08, .icon = 0x0C, .spline = 0x24, .value_a = 0x10, .value_b = 0x14, .value_c = 0x20, .addon = 0x38, .flags = 0x30 };
        constexpr usize kLaterFieldsSize = 0x3C; // later items' fields run on to the add-on pack

        /// Later items point at 0x12C to a block whose attraction fields start 0x3C bytes in (one-stream) or
        /// 0x44 bytes in (many-stream).
        u32 attraction_offset(OvlLayout layout)
        {
            return layout == OvlLayout::OneStream ? 0x3C : 0x44;
        }

        /// The ride parameters sit at the start of later items and 0x50 bytes in in no-stream items, after
        /// the attraction fields; from there the layout is the same.
        constexpr usize kOperatingSize = 0x110;

        std::optional<RideOperatingDefaults> read_operating(const AddressSpace* space, const ReferenceIndex* refs, u32 address, OvlLayout layout)
        {
            const auto r = ItemRecord::open(space, refs, address + (layout == OvlLayout::NoStream ? 0x50 : 0), kOperatingSize);
            if (!r)
                return std::nullopt;
            RideOperatingDefaults d;
            d.mode = r->read_u32(0x48);
            d.allowed_modes = r->read_u32(0x4C);
            d.station_speed = r->real(0x54);
            d.launch_station_force = r->real(0x60);
            d.launch_speed = r->real(0x5C);
            d.lift_speed = r->real(0x64);
            d.brake_speed = r->real(0x6C);
            d.brake_force = r->real(0x70);
            d.block_brake_speed = r->real(0x74);
            d.block_brake_force = r->real(0x78);
            if (const f32 fixed = r->real(0x7C); fixed > 0)
                d.fixed_speed = fixed;
            d.gravity = r->real(0x8C);
            d.lift_min = r->real(0xF0);
            d.lift_max = r->real(0xF4);
            d.cost = r->read_i32(0xFC);
            d.height_cost = r->read_i32(0xCC);
            d.launch_min = r->real(0x108);
            d.launch_max = r->real(0x10C);
            d.platform = r->text(0x38);
            d.lift_car = r->text(0x24);
            d.lift_car_up = r->real(0x28);
            d.lift_car_down = r->real(0x2C);
            d.top_wait = units::Seconds { r->real(0xB4) };
            d.top_short = units::Distance { r->real(0xB8) };
            d.out_and_back = r->read_u32(0xBC) != 0;
            if (const auto water = layout == OvlLayout::NoStream ? std::nullopt : ItemRecord::open(space, refs, address, 0x194))
            {
                d.water_pace = water->real(0x160);
                d.water_hold = water->real(0x164);
                d.flow_alone = water->read_u32(0x184) != 0;
                d.flow_speed = water->real(0x188);
                d.flow_force = water->real(0x18C);
                d.flow_hold = water->real(0x190);
            }
            constexpr u32 kMostTrains = 64; // Our own bound against a stray count
            const u32 list = r->read_u32(0x0C);
            for (u32 i = 0; i < std::min(r->read_u32(0x08), kMostTrains) && list != 0; ++i)
            {
                const auto entry = space->bytes_at(list + i * 4, 4);
                if (!entry)
                    break;
                u32 name = 0;
                std::memcpy(&name, entry->data(), 4);
                if (const auto text = space->cstring_at(name); text && !text->empty())
                    d.trains.push_back(*text);
            }
            return d;
        }

        /// The pieces the ride lists: a pointer at 0x04 of the ride parameters to a list of "tks" references.
        /// The count is at 0x00, or at 0x130 when 0x00 holds -1, as in later items.
        std::vector<std::string_view> read_pieces(const AddressSpace* space, const ReferenceIndex* refs, u32 address, OvlLayout layout)
        {
            std::vector<std::string_view> out;
            const auto r = ItemRecord::open(space, refs, address + (layout == OvlLayout::NoStream ? 0x50 : 0), 0x134);
            if (!r)
                return out;
            constexpr u32 kMostPieces = 4096; // A bound against a stray count
            const u32 count = std::min(r->read_u32(0x00) == 0xFFFFFFFF ? r->read_u32(0x130) : r->read_u32(0x00), kMostPieces);
            const auto list = count == 0 ? std::nullopt : ItemRecord::open(space, refs, r->read_u32(0x04), usize { count } * 4);
            for (u32 i = 0; list && i < count; ++i)
            {
                if (const std::string_view name = list->ref(i * 4, kTrackSectionTag); !name.empty())
                    out.push_back(name);
            }
            return out;
        }

        /// A piece test as an entry stores it: a word whose low byte is the kind and next byte the flags (0x1
        /// negate, 0x2 forward, 0x4 backward, 0x8 first, 0x10 last), then the group's name or the piece.
        PieceTest piece_test(const ItemRecord* entry, usize at)
        {
            const u32 word = entry->read_u32(at);
            PieceTest t;
            t.kind = static_cast<u8>(word & 0xFF);
            t.name = t.kind == 0 ? entry->text(at + 4) : t.kind == 1 ? entry->ref(at + 4, kTrackSectionTag) : std::string_view { };
            const u32 f = word >> 8;
            t.negate = (f & 0x1) != 0;
            t.forward = (f & 0x2) != 0;
            t.backward = (f & 0x4) != 0;
            t.first = (f & 0x8) != 0;
            t.last = (f & 0x10) != 0;
            return t;
        }

        /// The rules of a later item at `address`, its attraction fields block at `fields` (0 when it has none).
        TrackRules read_rules(const AddressSpace* space, const ReferenceIndex* refs, u32 address, u32 fields, OvlLayout layout)
        {
            TrackRules rules;
            if (const auto doors = fields == 0 ? std::nullopt : ItemRecord::open(space, refs, fields, 0x30))
            {
                rules.entrances = doors->read_u32(0x28);
                rules.exits = doors->read_u32(0x2C);
            }
            if (const auto block = fields == 0 ? std::nullopt : ItemRecord::open(space, refs, fields + attraction_offset(layout), 0x34))
                rules.flags = block->read_u32(0x30);
            // Attraction fields 0x34: the most height units the track may stand over the ground, -1 for no limit.
            if (const auto block = fields == 0 ? std::nullopt : ItemRecord::open(space, refs, fields + attraction_offset(layout), 0x38); block && block->read_i32(0x34) >= 0)
                rules.most_height = block->read_u32(0x34);
            const auto r = ItemRecord::open(space, refs, address, 0x184);
            if (!r)
                return rules;
            if (const i32 least = r->read_i32(0x17C); least >= 0)
                rules.min_pieces = static_cast<u32>(least);
            rules.circuit_only = r->read_u32(0x180) != 0;
            if (const i32 most = r->read_i32(0xEC); most >= 0)
                rules.most_trains = static_cast<u32>(most);
            rules.car_rotation = r->read_u32(0xB0) != 0;
            if (const auto longer = ItemRecord::open(space, refs, address, 0x1A8))
                rules.car_facing = longer->read_u32(0x1A4);
            // A list of (count, pointer) pairs, each pointing at that many 16-byte entries: the piece test,
            // then what the piece becomes.
            const u32 count = r->read_u32(0x148);
            const auto list = count == 0 ? std::nullopt : ItemRecord::open(space, refs, r->read_u32(0x14C), usize { count } * 8);
            for (u32 i = 0; list && i < count; ++i)
            {
                const u32 n = list->read_u32(i * 8);
                const auto entries = n == 0 ? std::nullopt : ItemRecord::open(space, refs, list->read_u32(i * 8 + 4), usize { n } * 16);
                if (!entries)
                    continue;
                auto& pattern = rules.patterns.emplace_back();
                for (u32 k = 0; k < n; ++k)
                    pattern.push_back({ piece_test(&*entries, k * 16), piece_test(&*entries, k * 16 + 8) });
            }
            return rules;
        }

    } // namespace

    std::vector<TrackedRideItem> read_tracked_rides(const Overlay* overlay, const Part* part)
    {
        const AddressSpace space = overlay->space();
        const ReferenceIndex refs(part, &space);
        const OvlLayout layout = part->file.header.layout;

        std::vector<TrackedRideItem> items;
        for (const auto& symbol : part->symbols)
        {
            if (!symbol.is_pointer)
                continue;
            const SymbolName parts = split_symbol_name(symbol.name);
            if (parts.tag != kTrackedRideTag)
                continue;

            TrackedRideItem item { parts.name, std::nullopt };
            if (layout == OvlLayout::NoStream)
            {
                // Through the flags word after the shared fields, where the block reaches it.
                if (const auto record = ItemRecord::open_up_to(&space, &refs, symbol.data, kHeaderSize + 0xC, kHeaderSize))
                {
                    TrackedRide ride;
                    ride.info = detail::read_attraction(&*record, &kFields, layout);
                    ride.operating = read_operating(&space, &refs, symbol.data, layout);
                    ride.guests = detail::read_ride_guests(&space, &refs, symbol.data + 0x38);
                    ride.pieces = read_pieces(&space, &refs, symbol.data, layout);
                    item.ride = ride;
                }
            }
            else if (const auto record = ItemRecord::open(&space, &refs, symbol.data, kLaterSize))
            {
                TrackedRide ride;
                for (usize i = 0; i < ride.track_sections.size(); ++i)
                {
                    ride.track_sections[i] = record->ref(0xD4 + i * 4, kTrackSectionTag);
                    ride.splines[i] = record->ref(0x114 + i * 4, "spl");
                }
                const u32 fields = record->read_u32(0x12C);
                if (const auto block = fields == 0 ? std::nullopt : ItemRecord::open_up_to(&space, &refs, fields + attraction_offset(layout), kLaterFieldsSize, kHeaderSize))
                    ride.info = detail::read_attraction(&*block, &kFields, layout);
                // The guests lead the block the attraction fields are in.
                if (fields != 0)
                    ride.guests = detail::read_ride_guests(&space, &refs, fields);
                ride.operating = read_operating(&space, &refs, symbol.data, layout);
                ride.rules = read_rules(&space, &refs, symbol.data, fields, layout);
                ride.pieces = read_pieces(&space, &refs, symbol.data, layout);
                item.ride = std::move(ride);
            }
            items.push_back(std::move(item));
        }
        return items;
    }

} // namespace rct3::ovl
