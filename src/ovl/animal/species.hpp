// SPDX-License-Identifier: GPL-3.0-or-later
//
// Animal species for zoo enclosures: one item per species, with what the park builder shows of it and the
// four animals of the species a park can buy (adult male and female, young male and female).
#pragma once

#include "core/types.hpp"
#include "ovl/overlay.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ovl::animal
{

    /// A sound an animal makes with one of its motions, heard from where it stands: full loud up to `near`, gone at
    /// `far`. Each time the motion starts or comes round, one of the motion's sounds is picked.
    struct AnimalSound
    {
        std::string sound; ///< "snd" item
        u32 motion = 0;    ///< Slot of its motion set (animal/motions.hpp)
        f32 delay = 0;     ///< Into the motion
        f32 pitch_low = 1, pitch_high = 1;
        f32 volume_low = 1, volume_high = 1;
        f32 near = 10, far = 100;
    };

    /// One animal of a species that can be bought.
    struct AnimalVariant
    {
        std::string_view model;            ///< "mdl" item (animal/model.hpp)
        std::string_view motions;          ///< "wad" item (animal/motions.hpp)
        std::string_view description_text; ///< "txt" item
        std::string_view icon;             ///< "gsi" item; adults of both sexes often share one
        i32 price = 0;                     ///< Hundredths of the currency unit
        f32 rarity = 0;                    ///< From 0, common, to 1, endangered
        i32 danger = 0;                    ///< To people, from 0, harmless, to 3, the most dangerous
        std::vector<AnimalSound> sounds { };
    };

    /// The order of `AnimalSpecies::variants`.
    enum class AnimalAge : u8
    {
        AdultMale,
        AdultFemale,
        YoungMale,
        YoungFemale,
    };

    /// What keeps the animals of a species well, from its data.
    struct SpeciesCare
    {
        i32 space = 0;       ///< Tiles of enclosure each animal wants
        i32 appetite = 0;    ///< How much an animal eats, from 1 to 20 at most; each animal's own lies near it
        i32 sociability = 0; ///< How much it wants others of its kind about, from 0 to 20 at most; likewise
        i32 appeal = 0;      ///< How much guests take to it, from 0 to 20 at most; likewise
        i32 water = 0;       ///< Tiles under water it makes use of, from 0 to 20 at most; likewise
    };

    /// How a species breeds, from its statistics block.
    struct AnimalBreeding
    {
        i32 contentment = 0; ///< The least contentment, in percent, either parent needs to breed
        i32 rest_months = 0; ///< After a birth, before the mother breeds again
        i32 litter = 0;      ///< Young in an average litter
        i32 pregnant_months = 0;
    };

    struct AnimalSpecies
    {
        std::string_view own_name;         ///< As the data spells it; the keys of the species' facts start with it
        std::string_view name_text;        ///< "txt" item
        std::string_view description_text; ///< "txt" item
        std::string_view icon;             ///< "gsi" item
        std::string_view shelter;          ///< Name of the shelter the species needs, as stored (any case)
        f32 fence_strength = 0;            ///< The least strength of fence that holds the species
        SpeciesCare care { };              ///< Zero where its blocks are missing or do not fit
        /// The own names of the species its animals hunt, in any case; empty for an animal that hunts none.
        std::vector<std::string_view> prey { };
        /// How it breeds, from its statistics block; nothing where the block is missing or does not fit.
        std::optional<AnimalBreeding> breeding;
        /// Nothing where the pointer is null or the record does not fit its block.
        std::array<std::optional<AnimalVariant>, 4> variants;
    };

    struct AnimalSpeciesItem
    {
        std::string_view name;                ///< Symbol name without the tag
        std::optional<AnimalSpecies> species; ///< Nothing when the record does not fit its block
    };

    /// Animal species of one part of an overlay: pointer symbols tagged "was". Parks name a species by its
    /// symbol name. The record holds a pointer to its own name at 0x04, its name, description and icon references from 0x08, four pointers to the animals
    /// (each with its model, motion set, description, icon and price), a pointer to the name of its shelter and the fence strength it needs. Two more
    /// pointers lead to blocks of its care: at 0x28 the middle of its animals' nature (appetite at 0x00, appeal to guests at 0x04, sociability at 0x08, all i32) and at 0x2C its
    /// statistics (the number of species it preys on, i32 at 0x00, a pointer at 0x04 to as many pointers to their own names, and the
    /// space each animal wants, i32 at 0x0C; further on, how it breeds). An animal's block holds how dangerous it is (i32 at
    /// 0x4C) and its sounds: a count (i32 at 0x50) and a pointer (0x54) to that many entries of 0x2C bytes: the sound reference, the motion slot (i32), a delay,
    /// lowest and highest pitch, lowest and highest volume, and the near and far distances (f32 each, -1 for 10 and 100).
    /// Views in the result point into the overlay's bytes.
    [[nodiscard]] std::vector<AnimalSpeciesItem> read_animal_species(const Overlay* overlay, const Part* part);

} // namespace rct3::ovl::animal