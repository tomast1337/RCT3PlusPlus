// SPDX-License-Identifier: GPL-3.0-or-later
//
// The interface's parts as data: the files of assets/ui/layout/ describe each part as a tree of widgets (one file
// per group of parts, and templates.json), and files of the same shape in the layout folder of the user's
// config folder replace the parts they name, whole. A node says what it is ("kind"),
// what it is called in widget paths ("name"), how large ("size") and where ("place") it is, what it holds
// ("children"), which action a press runs ("on": the code names its actions, see ui/actions.hpp), and which
// value the code keeps up to date it shows ("bind", see ui/values.hpp). "use" starts a node from a template of
// the file's "templates"; the node's own settings win. "rows" on a group or a scroll repeats a template once
// per item of a list the code keeps (ui/values.hpp), each row bound to its own item's fields:
//   "rows": { "use": "file_row", "bind": "dialogs.files", "direction": "column", "gap": 0, "align": "start",
//             "group": { "bind": "starts_group", "gap": 8 } }
// ("group": more room before a row whose field is not 0; "align": "end" packs the rows against the far edge).
// The code adds and removes rows as its list changes (widgets/rows.hpp). Names are looked up when the widgets
// are built, never while they are used.
//
// shortcut: only the parts listed in layout.cpp are built from the files; a screen still laid out in code moves
// here as told below, when its arrangement is wanted as data.
//
// How to move a screen
//
// 1. The part. Name it group.screen ("dialogs.about", "park.bar"); a window with several faces gets a part for
//    each ("dialogs.load_file", "dialogs.save_file"). Declare the name as a k...Part constant in the screen's
//    header and list it in kParts in layout.cpp. Its tree goes in assets/ui/layout/<group>.json, the file of
//    its group; a new group gets a new file, nothing else to register. Shared shapes go in templates.json.
// 2. The tree. Write the widgets the screen makes in code as nodes, with the sizes and offsets the code used, so
//    the screen looks as before. Every widget keeps its name: widget paths ("files/open") are what scripts,
//    tests and the screen's own code find widgets by. "about" tells a reader of the file what the part is and
//    which names the game looks for.
// 3. The screen's code. Give it a build_...(layout, ...) function that builds the part (build_part) and checks,
//    with dynamic_cast, that each widget its class finds by name is there and of the right class; the class
//    takes the built tree, adopts its children and finds them once, in its constructor. check_layout calls the
//    function, so a user's file that breaks the screen is set aside at start instead of failing later. Measures
//    that moved to the file leave the screen's style struct.
// 4. What stays in code. Which rows there are (a list's lines, a window's tabs: the file draws one with "rows",
//    the code adds one per item and writes its fields), what a widget shows from the game, and what a change
//    does: the owner fills and reads its widgets (take_change and the like) as before. Rows of different
//    shapes (an options page, a table's columns) or a grid that reflows stay in code. A press
//    that only starts something the game names is an action: "on": { "press": { "do": "park.leave" } }, added
//    to the ActionTable by the code that owns it (ui/actions.hpp). A text or a bar the code only writes to
//    is a bound value (ui/values.hpp). Strings the file names ("help", a window's "title", a table's
//    "heading", "tabs") are keys of the string table.
// 5. Looks. A kind that has styles takes "style", a name in the StyleTable (game_style.hpp's style_table makes
//    it); leave it out for the kind's usual look. A look the table lacks is added there, with its name, not
//    spelt out in a file. A widget class the builder has no kind for gets one: an entry in Kind and kKinds and
//    a case in build_widget's switch (and in dump_tree), with a test in tests/ui/layout.test.cpp.
// 6. The proof. A test builds the part on a 1280x720 desktop and checks the rectangles the widgets had before
//    the move, and that a part missing a widget the screen needs is an error; a script takes a screenshot. While
//    working, a developer's build reads the files of assets/ui/layout/ again as they change (no build needed),
//    a script can do so at once with ui.reloadLayout(), and ui.tree(path) gives the built tree's rectangles.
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
        const ValueTable* values = nullptr;     ///< Must outlive the widgets
        const Palette* palette = nullptr;       ///< For colours named in the tree; the built-in one without
        const StringTable* strings = nullptr;   ///< For "help"; no tooltips without
        const StyleTable* styles = nullptr;     ///< For "style"; the game's in `palette` without
        const ValueTable* row_values = nullptr; ///< In a row (see "rows"), its item's fields, bound before `values`
    };

    /// The widget `node` describes, with all it holds. `path` says where the node is, for errors: a kind, a
    /// setting, a template, an action or a value the node names and nothing knows is one, as is a value of the
    /// wrong shape.
    ///
    /// Kinds: "stack" (direction "row" or "column", gap, margin, children, see widgets/stack.hpp), "group"
    /// (children, each with a place in it, or rows of a template, see the file's head), "button" (icon, icon_scale, icon_fit, skin, toggle, colour of its
    /// text), "image_button" (icon; the widget named `name` holds the button, named by its icon, so what the
    /// button opens can live beside it), "panel" (image), "spacer", "image" (image), "label" (text, font, align,
    /// colour), "progress_bar" (value) and "stage_list" (font, marker); and the widgets windows are made of, each
    /// taking a "style" of the StyleTable: "scroll" (bars "down", "across" or "both"; children or rows,
    /// in what it scrolls), "text_input" (font, max_length), "checkbox", "slider" (minimum, maximum, step, value), "dropdown",
    /// "spinner" (minimum, maximum, step, decimals, value), "table" (columns, each a heading's string, width, align
    /// and sortable), "tabs" (children, each a group that becomes a page, and tabs, the string of each one's tab),
    /// "list" and "window" (size, title's string, icon, children, in its content; centred unless placed). What
    /// such a widget holds and tells (rows, items, a change) is its owner's code to set and read. "help" names the string a widget shows
    /// while the pointer rests on it. An image_button's "menu" is for the code that owns the button to read (the tool
    /// row's: screens/park_view/tool_menus.hpp). "size" is [width, height] or one number for both. "place" is an anchor
    /// ("top_left", "top", "top_right", "left", "centre", "right", "bottom_left", "bottom", "bottom_right") with
    /// an "offset" in from it: for a stack, where its run lies; for another widget with a "size", where it lies
    /// in its parent. A widget that follows its parent as a window is resized has instead "anchors", the fraction
    /// of the parent each edge is tied to ([left, top, right, bottom]), and "offsets", how far each edge is from
    /// there (see placement.hpp).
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

    /// The name of every part the files may hold, in the order the code lists them.
    [[nodiscard]] std::span<const std::string_view> layout_parts();

    /// The built-in arrangement (the files of assets/ui/layout/), read once.
    [[nodiscard]] const InterfaceLayout& builtin_layout();

} // namespace rct3::ui
