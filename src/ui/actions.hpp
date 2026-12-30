// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a widget does when it is used, as a name: the layout file says "do": "park.leave", and the code that
// knows how to leave a park puts a function under that name in a table. The name is looked up once, when the
// widget is built; a press only notes the widget's behaviour in the table, and the table's owner runs what was
// noted at the point of its frame where such things are safe to do.
#pragma once

#include "core/types.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui
{

    /// What the actions work on. The interface only hands it on: the program that owns the table says what it is.
    // shortcut: one kind of context for the whole program, the park's; make the table a template of its context
    // when a second owner wants another.
    struct ActionContext;

    struct ActionCall
    {
        ActionContext* context = nullptr; ///< What the table's owner set for its actions
        std::string_view arg;             ///< The layout file's "with"; empty without one
    };

    using NativeAction = void (*)(ActionCall*);

    struct ActionTable;

    struct Behaviour
    {
        enum class Kind : u8
        {
            Native,
            // shortcut: no behaviour is a script yet, the builder turns { script, call } away; run those through
            // the script engine here once layout files may carry scripts.
            Script,
        };
        Kind kind = Kind::Native;
        NativeAction run = nullptr;   ///< Nothing: the widget has no behaviour
        ActionTable* table = nullptr; ///< Where a press is noted
        std::string arg;
    };

    struct ActionTable
    {
        struct Entry
        {
            std::string name;
            NativeAction run = nullptr;
        };
        std::vector<Entry> entries;
        ActionContext* context = nullptr;
        std::vector<const Behaviour*> pressed; ///< Since the last run_pressed(), in order

        void add(std::string name, NativeAction run)
        {
            entries.push_back({ std::move(name), run });
        }
        [[nodiscard]] NativeAction find(std::string_view name) const
        {
            for (const Entry& entry : entries)
            {
                if (entry.name == name)
                    return entry.run;
            }
            return nullptr;
        }
        /// Runs what was pressed since the last call. The widgets pressed must still be there.
        void run_pressed()
        {
            // By place: an action may press another widget.
            for (usize i = 0; i < pressed.size(); ++i)
            {
                ActionCall call { context, pressed[i]->arg };
                pressed[i]->run(&call);
            }
            pressed.clear();
        }
    };

} // namespace rct3::ui
