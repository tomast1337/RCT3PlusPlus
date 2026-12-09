// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/animated_ride.hpp"

#include "core/types.hpp"

namespace rct3::ovl
{

    namespace
    {

        constexpr std::string_view kTag = "anr";

        struct Variant
        {
            detail::AttractionLayout layout;
            usize size;                   // bytes of the item that are read
            usize minimum;                // bytes that must be there: the spline slots are missing from some items
            std::optional<usize> splines; // offset of the four spline slots
        };

        Variant variant(OvlLayout layout)
        {
            switch (layout)
            {
                case OvlLayout::NoStream:
                    return { { .type_id = 0x00, .name_text = 0x04, .description_text = 0x08, .icon = 0x0C, .spline = 0x24, .value_a = 0x10, .value_b = 0x14, .value_c = 0x20 }, 0x28, 0x28, std::nullopt };
                case OvlLayout::OneStream:
                    return { { .type_id = 0x68, .name_text = 0x6C, .description_text = 0x70, .icon = 0x74, .style = 0x18, .spline = 0x8C, .value_a = 0x78, .value_b = 0x7C, .value_c = 0x88, .flags = 0x98 }, 0xB8, 0x90, 0xA8 };
                default:
                    return { { .type_id = 0x70, .name_text = 0x74, .description_text = 0x78, .icon = 0x7C, .style = 0x18, .spline = 0x94, .value_a = 0x80, .value_b = 0x84, .value_c = 0x90, .flags = 0xA0 }, 0xC4, 0x98, 0xB4 };
            }
        }

    } // namespace

    std::vector<AnimatedRideItem> read_animated_rides(const Overlay* overlay, const Part* part)
    {
        const AddressSpace space = overlay->space();
        const ReferenceIndex refs(part, &space);
        const OvlLayout layout = part->file.header.layout;
        const Variant v = variant(layout);

        std::vector<AnimatedRideItem> items;
        for (const auto& symbol : part->symbols)
        {
            if (!symbol.is_pointer)
                continue;
            const SymbolName parts = split_symbol_name(symbol.name);
            if (parts.tag != kTag)
                continue;

            AnimatedRideItem item { parts.name, std::nullopt };
            if (const auto record = ItemRecord::open_up_to(&space, &refs, symbol.data, v.size, v.minimum))
            {
                AnimatedRide ride;
                ride.info = detail::read_attraction(&*record, &v.layout, layout);
                if (v.splines)
                {
                    for (usize i = 0; i < ride.splines.size(); ++i)
                    {
                        ride.splines[i] = record->ref(*v.splines + i * 4, "spl");
                    }
                }
                if (layout != OvlLayout::NoStream)
                {
                    ride.guests = detail::read_ride_guests(&space, &refs, symbol.data + 0x2C);
                    ride.seating = detail::read_ride_seating(&space, &refs, symbol.data + 0x2C);
                }
                else
                {
                    // Version 1 items hold the block 0x30 or 0x38 bytes in: the one whose words at 0x0C and 0x10
                    // read 1 and -1.
                    for (const u32 at : { 0x30u, 0x38u })
                    {
                        const auto block = ItemRecord::open(&space, &refs, symbol.data + at, 0x20);
                        if (block && block->read_u32(0x0C) == 1 && block->read_u32(0x10) == 0xFFFFFFFFu)
                        {
                            ride.guests = detail::read_ride_guests(&space, &refs, symbol.data + at);
                            ride.seating = detail::read_ride_seating(&space, &refs, symbol.data + at);
                            break;
                        }
                    }
                }
                item.ride = ride;
            }
            items.push_back(item);
        }
        return items;
    }

} // namespace rct3::ovl
