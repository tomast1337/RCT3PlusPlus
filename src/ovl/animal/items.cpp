// SPDX-License-Identifier: GPL-3.0-or-later
#include "ovl/animal/items.hpp"

#include "core/types.hpp"
#include "ovl/item_record.hpp"

namespace rct3::ovl::animal
{

    namespace
    {

        constexpr std::string_view kShelterTag = "asd";
        constexpr usize kShelterSize = 0x14; // up to and including the hut
        constexpr usize kShelterHut = 0x10;

        constexpr std::string_view kToyTag = "wai";
        constexpr usize kToySize = 0x58; // up to and including the description
        constexpr usize kToyShape = 0x14;
        constexpr usize kToyPrice = 0x1C;
        constexpr usize kToyWear = 0x24;
        constexpr usize kToyIcon = 0x38;
        constexpr usize kToyName = 0x3C;
        constexpr usize kToyFlags = 0x50;
        constexpr usize kToyDescription = 0x54;
        // The flags at kToyFlags.
        constexpr u32 kForPlantEaters = 1;
        constexpr u32 kForMeatEaters = 2;
        constexpr u32 kForStrong = 4;

        template<typename Read> void each_item(const Overlay* overlay, const Part* part, std::string_view tag, Read read)
        {
            const AddressSpace space = overlay->space();
            const ReferenceIndex refs(part, &space);
            for (const auto& symbol : part->symbols)
            {
                if (!symbol.is_pointer)
                    continue;
                const SymbolName parts = split_symbol_name(symbol.name);
                if (parts.tag == tag)
                    read(parts.name, space, refs, symbol.data);
            }
        }

    } // namespace

    std::vector<ShelterItem> read_shelters(const Overlay* overlay, const Part* part)
    {
        std::vector<ShelterItem> items;
        each_item(overlay, part, kShelterTag, [&](std::string_view name, const AddressSpace& space, const ReferenceIndex& refs, u32 at) {
            if (const auto record = ItemRecord::open(&space, &refs, at, kShelterSize))
                items.push_back({ name, record->ref(0, "sid"), record->ref(kShelterHut, "sid") });
        });
        return items;
    }

    std::vector<AnimalToyItem> read_animal_toys(const Overlay* overlay, const Part* part)
    {
        std::vector<AnimalToyItem> items;
        each_item(overlay, part, kToyTag, [&](std::string_view name, const AddressSpace& space, const ReferenceIndex& refs, u32 at) {
            AnimalToyItem item { name, std::nullopt };
            if (const auto record = ItemRecord::open(&space, &refs, at, kToySize))
            {
                const u32 flags = record->read_u32(kToyFlags);
                item.toy = AnimalToy {
                    .name_text = record->ref(kToyName, "txt"),
                    .description_text = record->ref(kToyDescription, "txt"),
                    .icon = record->ref(kToyIcon, "gsi"),
                    .shape = record->ref(kToyShape, "shs"),
                    .price = record->read_i32(kToyPrice),
                    .wear = record->real(kToyWear),
                    .fit = { .plant_eaters = (flags & kForPlantEaters) != 0, .meat_eaters = (flags & kForMeatEaters) != 0, .strong = (flags & kForStrong) != 0 },
                };
            }
            items.push_back(item);
        });
        return items;
    }

} // namespace rct3::ovl::animal