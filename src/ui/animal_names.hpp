// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zoo animals' names, made from the language's strings: a first name starting with the same letter as the word
// its species is named with, the language's word for "the", and the species' word ("Zebedee the Zebra"). The first
// names are the guests' lists, the male one for a male and the female one for a female. A park file keeps an
// animal's name as a pattern with its first names, the species' word and the suffix of its generation to put in
// ("Jr" for the second, then roman numbers).
#pragma once

#include "core/types.hpp"
#include "ovl/animal/species.hpp"
#include "random/generator.hpp"
#include "save/model/people.hpp"
#include "ui/string_table.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui
{

    /// The word the animals of `species` (its symbol, in any case) are named with; empty when the language has none.
    [[nodiscard]] std::u16string species_word(const StringTable* strings, std::string_view species);

    /// The name of an animal a park file kept: its pattern with its first names, its species' word and its
    /// generation's suffix put in.
    [[nodiscard]] std::string saved_animal_name(const StringTable* strings, const save::model::ZooAnimal* animal);

    /// The names a new animal of `species`, of the sex `age` says, may have: a first name off that sex's list among
    /// those starting with the species word's first letter (among them all when none does), then "the" and the
    /// word. Empty when the language has no first names.
    [[nodiscard]] std::vector<std::string> animal_name_choices(const StringTable* strings, std::string_view species, ovl::animal::AnimalAge age);

    /// A name for a new animal of `species`, one of animal_name_choices picked with `dice`, or the species word when
    /// there are none.
    [[nodiscard]] std::string new_animal_name(const StringTable* strings, std::string_view species, ovl::animal::AnimalAge age, random::RandomState* dice);

    /// The name of a son named after his father `father`, of generation `generation`: the father's name with his
    /// own generation's suffix, if any, swapped for the next one's.
    [[nodiscard]] std::string son_name(const StringTable* strings, std::string_view father, i32 generation);

} // namespace rct3::ui
