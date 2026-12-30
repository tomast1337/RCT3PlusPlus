// SPDX-License-Identifier: GPL-3.0-or-later
//
// The interface's parts as data: the files of assets/ui/layout/ describe each part as a tree of widgets (one file
// per group of parts, and templates.json), and files of the same shape in the layout folder of the user's
// config folder replace the parts they name, whole. A node says what it is ("kind"),
// what it is called in widget paths ("name"), how large ("size") and where ("place") it is, what it holds
// ("children"), which action a press runs ("on": the code names its actions, see ui/actions.hpp), and which
// value the code keeps up to date it shows ("bind", see ui/values.hpp). "use" starts a node from a template of
// the file's "templates"; the node's own settings win. Names are looked up when the widgets are built, never
// while they are used.
//
// shortcut: only the parts named below are built from the file, and the kinds are the ones they need; give
// the next screen a part, and add its kinds to build_widget, when its arrangement is wanted as data.
#pragma once

#include "config/json_text.hpp"
#include "core/types.hpp"
#include "ui/actions.hpp"
#include "ui/palette.hpp"
#include "ui/string_table.hpp"
#include "ui/values.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/column_table.hpp"
#include "ui/widgets/dropdown.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/scroll_bar.hpp"
#include "ui/widgets/slider.hpp"
#include "ui/widgets/spinner.hpp"
#include "ui/widgets/tabs.hpp"
#include "ui/widgets/window.hpp"

#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui
{

    inline constexpr std::string_view kToolRowPart = "park.tool_row";
    inline constexpr std::string_view kParkBarPart = "park.bar";
    inline constexpr std::string_view kLoadingPart = "loading";

    struct InterfaceLayout
    {
        config::Json parts; ///< Each part's tree by its name, and "templates"
    };

    template<typename Style> using NamedStyles = std::vector<std::pair<std::string_view, Style>>;

    struct ScrollStyle
    {
        widgets::ScrollBarStyle down;
        widgets::ScrollBarStyle across;
    };
    struct TextInputStyle
    {
        std::string skin;
        std::string focused_skin;
    };
    struct CheckboxStyle
    {
        std::string box;
        std::string tick;
    };

    /// The looks a tree can name with "style", by the kind that takes them, each made once before the widgets are
    /// built (game_style.hpp makes the game's from a palette). A node without "style" gets its kind's first.
    struct StyleTable
    {
        NamedStyles<ScrollStyle> scroll;
        NamedStyles<TextInputStyle> text_input;
        NamedStyles<CheckboxStyle> checkbox;
        NamedStyles<widgets::SliderStyle> slider;
        NamedStyles<widgets::DropdownStyle> dropdown;
        NamedStyles<widgets::SpinnerStyle> spinner;
        NamedStyles<widgets::ColumnTableStyle> table;
        NamedStyles<widgets::TabsStyle> tabs;
        NamedStyles<widgets::ListBoxStyle> list;
        NamedStyles<widgets::WindowStyle> window;
    };

    /// What a tree is built with. Anything left out is not there to be named: a tree that asks for it is an error.
    struct BuildContext
    {
        const config::Json* templates = nullptr;
        ActionTable* actions = nullptr;
        const ValueTable* values = nullptr;   ///< Must outlive the widgets
        const Palette* palette = nullptr;     ///< For colours named in the tree; the built-in one without
        const StringTable* strings = nullptr; ///< For "help"; no tooltips without
        const StyleTable* styles = nullptr;   ///< For "style"; the game's in `palette` without
    };

    /// The widget `node` describes, with all it holds. `path` says where the node is, for errors: a kind, a
    /// setting, a template, an action or a value the node names and nothing knows is one, as is a value of the
    /// wrong shape.
    ///
    /// Kinds: "stack" (direction "row" or "column", gap, margin, children, see widgets/stack.hpp), "group"
    /// (children, each with a place in it), "button" (icon, icon_scale, icon_fit, skin, toggle, colour of its
    /// text), "image_button" (icon; the widget named `name` holds the button, named by its icon, so what the
    /// button opens can live beside it), "panel" (image), "spacer", "image" (image), "label" (text, font, align,
    /// colour), "progress_bar" (value) and "stage_list" (font, marker); and the widgets windows are made of, each
    /// taking a "style" of the StyleTable: "scroll" (bars "down", "across" or "both"; children, in what it
    /// scrolls), "text_input" (font, max_length), "checkbox", "slider" (minimum, maximum, step, value), "dropdown",
    /// "spinner" (minimum, maximum, step, decimals, value), "table" (columns, each a heading's string, width, align
    /// and sortable), "tabs" (children, each a group that becomes a page, and tabs, the string of each one's tab),
    /// "list" and "window" (size, title's string, icon, children, in its content; centred unless placed). What
    /// such a widget holds and tells (rows, items, a change) is its owner's code to set and read. "help" names the string a widget shows
    /// while the pointer rests on it. An image_button's "menu" is for the code that owns the button to read (the tool
    /// row's: screens/park_view/tool_menus.hpp). "size" is [width, height] or one number for both. "place" is an anchor
    /// ("top_left", "top", "top_right", "left", "centre", "right", "bottom_left", "bottom", "bottom_right") with
    /// an "offset" in from it: for a stack, where its run lies; for another widget with a "size", where it lies
    /// in its parent.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_widget(const config::Json* node, const BuildContext* context, std::string_view path);

    /// build_widget for the part of `layout` called `part`, with the layout's templates.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_part(const InterfaceLayout* layout, std::string_view part, const BuildContext* context);

    /// `base` with the parts `json` names replaced whole, and its templates added by name; an error when it is
    /// not a JSON object or names a part the interface lacks.
    [[nodiscard]] std::expected<InterfaceLayout, std::string> parse_layout(std::string_view json, InterfaceLayout base);

    /// Whether every part of `layout` can be built, with `actions` to name, and the tool row holds each park
    /// tool once, as an image button that opens a menu or runs an action.
    [[nodiscard]] std::expected<void, std::string> check_layout(const InterfaceLayout* layout, ActionTable* actions);

    /// `base` with each .json file of `folder` read over it as parse_layout does, in the order of their names;
    /// `base` itself when there is no such folder. An error names the file it is in.
    [[nodiscard]] std::expected<InterfaceLayout, std::string> read_layout_folder(const std::filesystem::path* folder, InterfaceLayout base);

    /// `root` and all it holds, as laid out, for a script or a test to read an arrangement: each widget's "name",
    /// its "path" (`path` for the root, then name after name, as Widget::find follows them), its "kind" (as a
    /// layout file names the widget's class; "widget" for one the files do not name), its "rect" ([left, top,
    /// right, bottom] in desktop units), "hidden" when it is not shown, and its "children".
    [[nodiscard]] config::Json dump_tree(const Widget* root, std::string_view path);

    /// The parts whose trees differ between two layouts; every part when their templates differ.
    [[nodiscard]] std::vector<std::string_view> changed_parts(const InterfaceLayout* before, const InterfaceLayout* after);

    /// What folders of layout files hold at one moment; two that differ tell that a file was written, added or
    /// taken away in between.
    struct LayoutStamp
    {
        usize files = 0;
        std::uintmax_t bytes = 0;
        std::filesystem::file_time_type newest { };

        [[nodiscard]] bool operator==(const LayoutStamp&) const = default;
    };
    [[nodiscard]] LayoutStamp layout_stamp(std::span<const std::filesystem::path> folders);

    /// The built-in arrangement (the files of assets/ui/layout/), read once.
    [[nodiscard]] const InterfaceLayout& builtin_layout();

} // namespace rct3::ui
