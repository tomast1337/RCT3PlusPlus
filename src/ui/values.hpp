// SPDX-License-Identifier: GPL-3.0-or-later
//
// Values the code writes and widgets built from the layout file show: the file says "bind": "loading.progress",
// and the code that knows the progress declares a slot under that name before the widgets are built. The name is
// looked up once, at build; after that the code writes the slot and the widget reads it, by its place. A list is
// declared by its name and the names of its fields; rows built for it (widgets/rows.hpp) have a slot for each field.
#pragma once

#include "core/types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui
{

    struct ValueTable
    {
        std::vector<std::string> names;
        std::vector<f32> numbers;          ///< One for each name
        std::vector<std::u16string> texts; ///< And one text
        struct List
        {
            std::string name;
            std::vector<std::string> fields;
        };
        std::vector<List> lists;

        /// Declares a slot, and returns its place.
        usize add(std::string name)
        {
            names.push_back(std::move(name));
            numbers.push_back(0);
            texts.emplace_back();
            return names.size() - 1;
        }
        [[nodiscard]] std::optional<usize> find(std::string_view name) const
        {
            for (usize i = 0; i < names.size(); ++i)
            {
                if (names[i] == name)
                    return i;
            }
            return std::nullopt;
        }
        void add_list(std::string name, std::vector<std::string> fields)
        {
            lists.push_back({ std::move(name), std::move(fields) });
        }
        [[nodiscard]] std::optional<const List&> find_list(std::string_view name) const
        {
            for (const List& list : lists)
            {
                if (list.name == name)
                    return list;
            }
            return std::nullopt;
        }
    };

} // namespace rct3::ui
