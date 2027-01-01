// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/animated_ride.hpp"

#include "core/types.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>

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

        // The list of amounts a ride item points to from the third word of its guests block: addresses of entries,
        // ending with 0. Each entry is a kind word and then its own words, as many as its kind has:
        //   0      ends the conditions before it (1 word)
        //   1      a condition on the operating mode (2 words)
        //   2..7   a condition comparing something with a number (3 words)
        //   8      an amount: excitement, intensity and nausea, what they go by, and a scale (6 words)
        //   9      three factors (4 words)
        //   10, 11 a number and what it goes by (3 words)
        //   12     three weights (4 words)
        // What an amount goes by is a number in the low three bytes, with 0 in the top byte in version 1 files and 1
        // in later ones (other top bytes name things only tracked rides have): 0 and 1 always, 2 the circuits of a
        // round, 4 its seconds, 5 the scenery round it, as a share. Checked by summing every flat ride's amounts,
        // with the circuits it ran, against the intensity and nausea saved parks hold for it: all of them match.
        constexpr std::array<u32, 13> kEntryWords { 1, 2, 3, 3, 3, 3, 3, 3, 6, 4, 3, 3, 4 };
        constexpr u32 kMostEntries = 64; ///< Far more than any ride item has; a longer list is not one
        constexpr u32 kAmount = 8;
        constexpr u32 kEndConditions = 0;
        constexpr f32 kLargest = 1000;  ///< Past any amount or scale an item holds
        constexpr u32 kGoesByBits = 24; ///< What an amount goes by: its number's bits, the rest above them

        std::optional<RideRatingItems> read_ratings(const AddressSpace* space, u32 list)
        {
            const auto word = [&](u32 address) -> std::optional<u32> {
                const auto bytes = space->bytes_at(address, 4);
                if (!bytes)
                    return std::nullopt;
                u32 v = 0;
                std::memcpy(&v, bytes->data(), sizeof v);
                return v;
            };
            if (list == 0)
                return std::nullopt;
            RideRatingItems out;
            bool conditioned = false;
            for (u32 k = 0;; ++k)
            {
                const auto entry = word(list + k * 4);
                if (!entry || k >= kMostEntries)
                    return std::nullopt;
                if (*entry == 0)
                    return out;
                const auto kind = word(*entry);
                if (!kind || *kind >= kEntryWords.size())
                    return std::nullopt;
                std::array<u32, 6> w { };
                for (u32 i = 0; i < kEntryWords[*kind]; ++i)
                {
                    const auto v = word(*entry + i * 4);
                    if (!v)
                        return std::nullopt;
                    w[i] = *v;
                }
                if (*kind == kEndConditions)
                    conditioned = false;
                else if (*kind < kAmount)
                    conditioned = true;
                if (*kind != kAmount || conditioned || (w[4] >> kGoesByBits) > 1)
                    continue;
                const f32 scale = std::bit_cast<f32>(w[5]);
                const std::array<f32, 3> amount { std::bit_cast<f32>(w[1]) * scale, std::bit_cast<f32>(w[2]) * scale, std::bit_cast<f32>(w[3]) * scale };
                if (!std::ranges::all_of(amount, [](f32 a) { return std::abs(a) < kLargest; }) || !(std::abs(scale) < kLargest))
                    return std::nullopt;
                std::array<f32, 3>* into = nullptr;
                switch (w[4] & ((1u << kGoesByBits) - 1))
                {
                    case 0:
                    case 1:
                        into = &out.fixed;
                        break;
                    case 2:
                        into = &out.per_circuit;
                        break;
                    case 4:
                        into = &out.per_second;
                        break;
                    case 5:
                        into = &out.scenery;
                        break;
                    default:
                        break;
                }
                if (into != nullptr)
                    for (usize i = 0; i < amount.size(); ++i)
                        (*into)[i] += amount[i];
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
                    if (const auto block = ItemRecord::open(&space, &refs, symbol.data + 0x2C, 0x20))
                        ride.ratings = read_ratings(&space, block->read_u32(8));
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
                            ride.ratings = read_ratings(&space, block->read_u32(8));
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
