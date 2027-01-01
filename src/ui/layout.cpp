// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/layout.hpp"

#include "assets/embedded_files.hpp"
#include "config/text_file.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "strings/unicode.hpp"
#include "ui/font/set.hpp"
#include "ui/game_style.hpp"
#include "ui/placement.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/build/designs.hpp"
#include "ui/screens/build/enclosures.hpp"
#include "ui/screens/build/land.hpp"
#include "ui/screens/build/paths.hpp"
#include "ui/screens/build/picker.hpp"
#include "ui/screens/build/pictures.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/screens/build/track.hpp"
#include "ui/screens/career/picker.hpp"
#include "ui/screens/dialogs/about.hpp"
#include "ui/screens/dialogs/files.hpp"
#include "ui/screens/front/peep_designer.hpp"
#include "ui/screens/front/screen.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/screens/loading_screen.hpp"
#include "ui/screens/management/staff_roster.hpp"
#include "ui/screens/management/window.hpp"
#include "ui/screens/map/window.hpp"
#include "ui/screens/mixmaster/sequencer.hpp"
#include "ui/screens/options/dialog.hpp"
#include "ui/screens/park_view/camera_recorder.hpp"
#include "ui/screens/park_view/messages.hpp"
#include "ui/screens/park_view/ride_camera.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/park_view/top_bar.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/text_layout.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/panel.hpp"
#include "ui/widgets/rows.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/stack.hpp"
#include "ui/widgets/tickbox.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <ranges>
#include <typeinfo>
#include <utility>
#include <vector>

namespace rct3::ui
{

    namespace
    {
        enum class Kind : u8
        {
            Stack,
            Group,
            Button,
            ImageButton,
            Panel,
            Spacer,
            Image,
            Label,
            ProgressBar,
            StageList,
            Scroll,
            TextInput,
            Checkbox,
            Slider,
            Dropdown,
            Spinner,
            Table,
            Tabs,
            List,
            Window,
        };
        struct KindName
        {
            std::string_view name;
            Kind kind;
            std::string_view settings; ///< Its own, beside those every kind takes
        };
        constexpr std::array kKinds {
            KindName { "stack", Kind::Stack, "direction gap margin children" },
            KindName { "group", Kind::Group, "children rows" },
            KindName { "button", Kind::Button, "icon icon_scale icon_fit skin toggle colour on" },
            KindName { "image_button", Kind::ImageButton, "icon skin on menu" },
            KindName { "panel", Kind::Panel, "image" },
            KindName { "spacer", Kind::Spacer, "" },
            KindName { "image", Kind::Image, "image" },
            KindName { "label", Kind::Label, "text font align colour" },
            KindName { "progress_bar", Kind::ProgressBar, "value" },
            KindName { "stage_list", Kind::StageList, "font marker" },
            KindName { "scroll", Kind::Scroll, "bars style children rows" },
            KindName { "text_input", Kind::TextInput, "font max_length style" },
            KindName { "checkbox", Kind::Checkbox, "style" },
            KindName { "slider", Kind::Slider, "minimum maximum step value style" },
            KindName { "dropdown", Kind::Dropdown, "style" },
            KindName { "spinner", Kind::Spinner, "minimum maximum step decimals value style" },
            KindName { "table", Kind::Table, "columns style" },
            KindName { "tabs", Kind::Tabs, "tabs style children" },
            KindName { "list", Kind::List, "style" },
            KindName { "window", Kind::Window, "title icon style children" },
        };
        constexpr std::string_view kEveryKindsSettings = "about use kind name size place clip help";

        struct AnchorName
        {
            std::string_view name;
            Align horizontal;
            Align vertical;
        };
        constexpr std::array kAnchors {
            AnchorName { "top_left", Align::Start, Align::Start }, AnchorName { "top", Align::Centre, Align::Start }, AnchorName { "top_right", Align::End, Align::Start }, AnchorName { "left", Align::Start, Align::Centre }, AnchorName { "centre", Align::Centre, Align::Centre }, AnchorName { "right", Align::End, Align::Centre }, AnchorName { "bottom_left", Align::Start, Align::End }, AnchorName { "bottom", Align::Centre, Align::End }, AnchorName { "bottom_right", Align::End, Align::End },
        };

        constexpr std::array<std::pair<std::string_view, font::FontRole>, 4> kFonts { { { "tiny", font::FontRole::Tiny }, { "small", font::FontRole::Small }, { "medium", font::FontRole::Medium }, { "large", font::FontRole::Large } } };
        constexpr std::array<std::pair<std::string_view, Align>, 3> kAligns { { { "start", Align::Start }, { "centre", Align::Centre }, { "end", Align::End } } };

        constexpr std::array kParts {
            kToolRowPart,
            kParkBarPart,
            screens::info::kInfoPanelPart,
            screens::info::kPlacingPanelPart,
            screens::info::kDesignPlacingPanelPart,
            screens::dialogs::kAboutPart,
            screens::dialogs::kLoadFilePart,
            screens::dialogs::kSaveFilePart,
            kLoadingPart,
            screens::front::kFrontPart,
            screens::front::kPeepDesignerPart,
            screens::front::kPeepNamePart,
            // The options and career windows, the park's messages and ride camera.
            screens::options::kOptionsPart,
            screens::career::kCareerPickerPart,
            screens::park_view::kRideCameraPart,
            screens::park_view::kMessagesPart,
            screens::park_view::kCameraRecorderPart,
            // Map, management, tutorial and MixMaster windows.
            screens::map::kMapWindowPart,
            screens::management::kManagementWindowPart,
            screens::management::kStaffRosterPart,
            screens::tutorial::kTutorialGuidePart,
            screens::mixmaster::kMixMasterParts[0],
            screens::mixmaster::kMixMasterParts[1],
            screens::mixmaster::kMixMasterParts[2],
            // The build screens (screens/build/).
            screens::build::kPickerPart,
            screens::build::kDesignsPart,
            screens::build::kPicturesPart,
            screens::build::kDeleteAreaPart,
            screens::build::kStructureGrabPart,
            screens::build::kStructurePlacePart,
            screens::build::kFootpathPanelPart,
            screens::build::kLandPanelPart,
            screens::build::kPoolPanelPart,
            screens::build::kEnclosurePanelPart,
            screens::build::kTrackPart,
        };
        constexpr std::string_view kTemplates = "templates";
        constexpr std::string_view kBuiltinFolder = "ui/layout/";
    } // namespace

    std::expected<std::unique_ptr<Widget>, std::string> build_widget(const config::Json* given, const BuildContext* context, std::string_view path)
    {
        // The first thing wrong with the node; the readers below note it and go on with a value that harms nothing.
        std::string problem;
        const auto wrong = [&](std::string what) {
            if (problem.empty())
                problem = std::format("{}: {}", path, what);
        };
        const auto failed = [&] { return std::unexpected(problem); };

        // ── 1. Merge the template: the node's own settings win ──
        if (!given->is_object())
            return std::unexpected(std::format("{}: not a group of settings", path));
        // Each level adds one part to the path; a user file nested without end would run out of stack below.
        if (std::ranges::count(path, '/') > 32)
            return std::unexpected(std::format("{}: nested too deep", path));
        config::Json node = *given;
        if (const auto use = given->find("use"); use != given->end())
        {
            const config::Json* found = nullptr;
            if (use->is_string() && context->templates)
            {
                if (const auto held = context->templates->find(use->get_ref<const std::string&>()); held != context->templates->end() && held->is_object())
                    found = &*held;
            }
            if (found == nullptr)
                return std::unexpected(std::format("{}: no template named {}", path, use->dump()));
            node = *found;
            for (const auto& [name, value] : given->items())
                node[name] = value;
        }
        const auto text = [&](const config::Json* from, const char* name) -> std::string {
            const auto found = from->find(name);
            if (found == from->end())
                return { };
            if (!found->is_string())
            {
                wrong(std::format("{} is not text", name));
                return { };
            }
            return found->get<std::string>();
        };
        const auto number = [&](const config::Json* from, const char* name, f32 without) -> f32 {
            const auto found = from->find(name);
            if (found == from->end())
                return without;
            if (!found->is_number() || !std::isfinite(found->get<f32>()))
            {
                wrong(std::format("{} is not a number", name));
                return without;
            }
            return found->get<f32>();
        };
        // A whole number from the file, kept in range so the cast is defined.
        const auto whole = [&](const char* name, i32 without, i32 low, i32 high) -> i32 { return static_cast<i32>(std::clamp(number(&node, name, static_cast<f32>(without)), static_cast<f32>(low), static_cast<f32>(high))); };
        // [x, y], or one number for both.
        const auto pair = [&](const config::Json* from, const char* name) -> std::optional<Point> {
            const auto found = from->find(name);
            if (found == from->end())
                return std::nullopt;
            if (found->is_number() && std::isfinite(found->get<f32>()))
                return Point { found->get<f32>(), found->get<f32>() };
            if (found->is_array() && found->size() == 2 && (*found)[0].is_number() && (*found)[1].is_number() && std::isfinite((*found)[0].get<f32>()) && std::isfinite((*found)[1].get<f32>()))
                return Point { (*found)[0].get<f32>(), (*found)[1].get<f32>() };
            wrong(std::format("{} is not a number or a pair of numbers", name));
            return std::nullopt;
        };
        // [x0, y0, x1, y1].
        const auto four = [&](const config::Json* from, const char* name) -> std::optional<Rect> {
            const auto found = from->find(name);
            if (found == from->end())
                return std::nullopt;
            if (found->is_array() && found->size() == 4 && std::ranges::all_of(*found, [](const config::Json& held) { return held.is_number() && std::isfinite(held.get<f32>()); }))
                return Rect { (*found)[0].get<f32>(), (*found)[1].get<f32>(), (*found)[2].get<f32>(), (*found)[3].get<f32>() };
            wrong(std::format("{} is not four numbers", name));
            return std::nullopt;
        };
        // One of `names` by the text at `name`, or `without` when the node has none.
        const auto named = [&](const char* name, const auto& names, auto without) {
            const std::string chosen = text(&node, name);
            if (chosen.empty())
                return without;
            for (const auto& [key, value] : names)
            {
                if (key == chosen)
                    return value;
            }
            wrong(std::format("no {} named \"{}\"", name, chosen));
            return without;
        };
        // The slot of the value the node binds at `name`, as in "value": { "bind": "loading.progress" }: in a row, a
        // field of the row's item first.
        struct BoundSlot
        {
            const ValueTable* table = nullptr;
            usize slot = 0;
        };
        const auto bound = [&](const char* name) -> std::optional<BoundSlot> {
            const auto found = node.find(name);
            if (found == node.end())
                return std::nullopt;
            const std::string value = found->is_object() ? text(&*found, "bind") : std::string { };
            for (const ValueTable* table : { context->row_values, context->values })
            {
                if (const auto slot = table ? table->find(value) : std::nullopt)
                    return BoundSlot { .table = table, .slot = *slot };
            }
            if (context->values && context->values->find_list(value))
                wrong(std::format("{}: \"{}\" is a list, which only rows bind", name, value));
            else
                wrong(std::format("{}: no value named \"{}\" to bind", name, value));
            return std::nullopt;
        };

        const Palette* palette = context->palette;
        if (palette == nullptr)
            palette = &builtin_palette();
        const StyleTable* styles = context->styles;
        if (styles == nullptr)
        {
            static const StyleTable kBuiltin = game_skins::style_table(&builtin_palette());
            styles = &kBuiltin;
        }
        // The palette's colour the node names at "colour".
        // The style the node names among its kind's, or the kind's first.
        const auto style = [&]<typename Style>(const NamedStyles<Style>& of_kind) -> const Style& {
            static const Style kNone { };
            const std::string chosen = text(&node, "style");
            for (const auto& [key, held] : of_kind)
            {
                if (chosen.empty() || key == chosen)
                    return held;
            }
            if (!chosen.empty())
                wrong(std::format("style: no style named \"{}\" for this kind", chosen));
            return kNone;
        };
        const auto colour = [&]() -> std::optional<Color> {
            const std::string chosen = text(&node, "colour");
            if (chosen.empty())
                return std::nullopt;
            std::optional<Color> found;
            each_palette_colour(palette, [&](std::string_view, std::string_view key, const Color* value) {
                if (key == chosen)
                    found = *value;
            });
            if (!found)
                wrong(std::format("the palette has no colour named {}", chosen));
            return found;
        };

        // ── 2. Make the widget by its kind ──
        const std::string kind_name = text(&node, "kind");
        const auto kind = std::ranges::find(kKinds, kind_name, &KindName::name);
        if (kind == kKinds.end())
            wrong(std::format("no kind named \"{}\"", kind_name));
        if (!problem.empty())
            return failed();
        for (const auto& [name, _] : node.items())
        {
            const auto listed = [&](std::string_view settings) { return std::ranges::any_of(std::views::split(settings, ' '), [&](auto word) { return std::string_view(word) == name; }); };
            if (!listed(kEveryKindsSettings) && !listed(kind->settings))
                wrong(std::format("a {} has no setting named {}", kind->name, name));
        }
        const std::string name = text(&node, "name");
        std::unique_ptr<Widget> made;
        Widget* group = nullptr;
        widgets::Stack* stack = nullptr;
        widgets::Button* button = nullptr;
        widgets::Label* label = nullptr;
        screens::loading_screen::ProgressBar* bar = nullptr;
        widgets::Tabs* tabs = nullptr;
        // What a string key shows: the string in the language shown, or the key itself with no strings to look in.
        const auto shown = [&](const std::string& key) {
            if (context->strings)
                return std::u16string(context->strings->get(key));
            return strings::to_utf16(key);
        };
        // The bar of a list and a table.
        static const ScrollStyle kNoBars { };
        const ScrollStyle* bars = &kNoBars;
        if (!styles->scroll.empty())
            bars = &styles->scroll.front().second;
        // A group or a scroll's content that holds a row for each item of a list the code keeps, built from a template
        // as the code adds them. What a row needs from here is kept with them: the row's tree, the templates and the
        // looks; the tables and strings outlive the widgets, as BuildContext asks.
        const auto rows_of = [&](std::string called) -> std::unique_ptr<widgets::Rows> {
            const config::Json& rows = node["rows"];
            if (!rows.is_object())
            {
                wrong("rows is not a group of settings");
                return nullptr;
            }
            for (const auto& [setting, _] : rows.items())
            {
                if (setting != "use" && setting != "bind" && setting != "direction" && setting != "gap" && setting != "group" && setting != "align" && setting != "about")
                    wrong(std::format("rows has no setting named {}", setting));
            }
            const std::string use = text(&rows, "use");
            const config::Json* row = nullptr;
            if (context->templates)
            {
                if (const auto held = context->templates->find(use); held != context->templates->end() && held->is_object())
                    row = &*held;
            }
            const std::string list_name = text(&rows, "bind");
            const auto list = context->values ? context->values->find_list(list_name) : std::nullopt;
            if (row == nullptr)
                wrong(std::format("rows: no template named \"{}\"", use));
            else if (!list && context->values && context->values->find(list_name))
                wrong(std::format("rows: \"{}\" is a value, not a list", list_name));
            else if (!list)
                wrong(std::format("rows: no list named \"{}\" to bind", list_name));
            if (!problem.empty())
                return nullptr;

            std::string rows_path = std::format("{}/rows", path);
            // A row binds only its item's fields: the table that declares the list may not outlive the widgets.
            BuildContext in_row { .templates = nullptr, .actions = context->actions, .values = nullptr, .palette = palette, .strings = context->strings, .styles = nullptr };
            // Built once now, so a template that cannot be built is told while the layout is checked, not when a
            // row is first added.
            {
                ValueTable item;
                for (const std::string& field : list->fields)
                    (void)item.add(field);
                in_row.templates = context->templates;
                in_row.styles = styles;
                in_row.row_values = &item;
                if (const auto tried = build_widget(row, &in_row, rows_path); !tried)
                {
                    problem = tried.error();
                    return nullptr;
                }
            }
            widgets::Rows::BuildRow build = [tree = *row, templates = *context->templates, looks = *styles, in_row, rows_path](std::string row_name, const ValueTable* item) -> std::unique_ptr<Widget> {
                BuildContext with = in_row;
                with.templates = &templates;
                with.styles = &looks;
                with.row_values = item;
                // The row is called what the code names it, so widget paths find it.
                config::Json named = tree;
                named["name"] = row_name;
                auto built = build_widget(&named, &with, std::format("{}/{}", rows_path, row_name));
                if (!built)
                {
                    logging::logger("ui").error("{}", built.error());
                    return nullptr;
                }
                return std::move(*built);
            };
            auto made_rows = std::make_unique<widgets::Rows>(std::move(called), std::move(build), list->fields);
            const std::string direction = text(&rows, "direction");
            if (direction == "row")
                made_rows->direction = widgets::StackDirection::Row;
            else if (!direction.empty() && direction != "column")
                wrong("rows: direction is not \"row\" or \"column\"");
            made_rows->gap = number(&rows, "gap", 0);
            const std::string align = text(&rows, "align");
            if (align == "end")
                made_rows->along = Align::End;
            else if (!align.empty() && align != "start")
                wrong("rows: align is not \"start\" or \"end\"");
            if (const auto group = rows.find("group"); group != rows.end())
            {
                const std::string field = group->is_object() ? text(&*group, "bind") : std::string { };
                made_rows->group = made_rows->field(field);
                made_rows->group_gap = group->is_object() ? number(&*group, "gap", 0) : 0;
                if (!made_rows->group)
                    wrong(std::format("rows: group binds no field of {} named \"{}\"", list_name, field));
            }
            return made_rows;
        };

        switch (kind->kind)
        {
            case Kind::Stack:
            {
                auto widget = std::make_unique<widgets::Stack>(name);
                stack = widget.get();
                const std::string direction = text(&node, "direction");
                if (direction == "column")
                    stack->direction = widgets::StackDirection::Column;
                else if (direction != "row")
                    wrong("direction is not \"row\" or \"column\"");
                stack->gap = number(&node, "gap", 0);
                stack->margin = number(&node, "margin", 0);
                made = std::move(widget);
                break;
            }
            case Kind::Group:
                if (node.contains("rows"))
                    made = rows_of(name);
                if (!made)
                    made = std::make_unique<Widget>(name);
                group = made.get();
                break;
            case Kind::Button:
            {
                auto widget = std::make_unique<widgets::Button>(name, text(&node, "skin"), text(&node, "icon"));
                button = widget.get();
                button->icon_scale = number(&node, "icon_scale", button->icon_scale);
                button->icon_fit = number(&node, "icon_fit", button->icon_fit);
                button->text_colour = colour();
                if (const auto toggle = node.find("toggle"); toggle != node.end())
                {
                    if (toggle->is_boolean())
                        button->toggle = toggle->get<bool>();
                    else
                        wrong("toggle is not true or false");
                }
                made = std::move(widget);
                break;
            }
            case Kind::Panel:
                made = std::make_unique<widgets::Panel>(name, text(&node, "image"));
                break;
            case Kind::ImageButton:
            {
                const std::string icon = text(&node, "icon");
                if (icon.empty())
                    wrong("an image_button needs an icon");
                made = std::make_unique<Widget>(name);
                button = &made->add<widgets::Button>(icon, text(&node, "skin"), icon);
                break;
            }
            case Kind::Spacer:
                made = std::make_unique<Widget>(name);
                break;
            case Kind::Image:
                made = std::make_unique<screens::loading_screen::Image>(name, text(&node, "image"));
                break;
            case Kind::Label:
            {
                auto widget = std::make_unique<widgets::Label>(name, std::u16string { }, named("font", kFonts, font::FontRole::Small));
                label = widget.get();
                label->style = { .colour = colour().value_or(palette->text), .horizontal = named("align", kAligns, Align::Start), .vertical = Align::Centre };
                made = std::move(widget);
                break;
            }
            case Kind::ProgressBar:
            {
                auto widget = std::make_unique<screens::loading_screen::ProgressBar>(name);
                bar = widget.get();
                made = std::move(widget);
                break;
            }
            case Kind::StageList:
            {
                auto list = std::make_unique<screens::loading_screen::StageList>(name);
                list->font = named("font", kFonts, font::FontRole::Medium);
                list->marker = number(&node, "marker", list->marker);
                made = std::move(list);
                break;
            }
            case Kind::Scroll:
            {
                const ScrollStyle& look = style(styles->scroll);
                const std::string ways = text(&node, "bars");
                if (!ways.empty() && ways != "down" && ways != "across" && ways != "both")
                    wrong("bars is not \"down\", \"across\" or \"both\"");
                std::optional<widgets::ScrollBarStyle> down;
                std::optional<widgets::ScrollBarStyle> across;
                if (ways != "across")
                    down = look.down;
                if (ways == "across" || ways == "both")
                    across = look.across;
                auto widget = std::make_unique<widgets::ScrollArea>(name, std::move(down), std::move(across));
                if (node.contains("rows"))
                {
                    if (auto content = rows_of(std::string(widget->content().name())))
                        widget->set_content(std::move(content));
                }
                group = &widget->content();
                made = std::move(widget);
                break;
            }
            case Kind::TextInput:
            {
                const TextInputStyle& look = style(styles->text_input);
                auto widget = std::make_unique<widgets::EditBox>(name);
                widget->skin = look.skin;
                widget->focused_skin = look.focused_skin;
                widget->font = named("font", kFonts, widget->font);
                widget->max_length = static_cast<usize>(whole("max_length", 0, 0, 1 << 16));
                made = std::move(widget);
                break;
            }
            case Kind::Checkbox:
            {
                const CheckboxStyle& look = style(styles->checkbox);
                made = std::make_unique<widgets::Tickbox>(name, look.box, look.tick);
                break;
            }
            case Kind::Slider:
            {
                auto widget = std::make_unique<widgets::Slider>(name, style(styles->slider));
                widget->minimum = number(&node, "minimum", widget->minimum);
                widget->maximum = number(&node, "maximum", widget->maximum);
                widget->step = number(&node, "step", widget->step);
                widget->set_value(number(&node, "value", widget->minimum));
                made = std::move(widget);
                break;
            }
            case Kind::Dropdown:
                made = std::make_unique<widgets::Dropdown>(name, style(styles->dropdown));
                break;
            case Kind::Spinner:
            {
                auto widget = std::make_unique<widgets::Spinner>(name, style(styles->spinner));
                constexpr i32 kLimit = 1'000'000'000;
                widget->minimum = whole("minimum", widget->minimum, -kLimit, kLimit);
                widget->maximum = whole("maximum", widget->maximum, -kLimit, kLimit);
                widget->step = whole("step", widget->step, -kLimit, kLimit);
                widget->decimals = whole("decimals", 0, 0, 9);
                widget->set_value(whole("value", widget->minimum, -kLimit, kLimit));
                made = std::move(widget);
                break;
            }
            case Kind::Table:
            {
                auto widget = std::make_unique<widgets::ColumnTable>(name, style(styles->table), bars->down);
                if (const auto columns = node.find("columns"); columns != node.end() && !columns->is_array())
                    wrong("columns is not a list");
                else if (columns != node.end())
                {
                    for (const config::Json& column : *columns)
                    {
                        if (!column.is_object())
                        {
                            wrong("a column is not a group of settings");
                            continue;
                        }
                        widgets::TableColumn held { .heading = shown(text(&column, "heading")), .width = { number(&column, "width", 0) } };
                        for (const auto& [setting, value] : column.items())
                        {
                            if (setting == "align")
                            {
                                const auto align = std::ranges::find(kAligns, text(&column, "align"), [](const auto& entry) { return entry.first; });
                                if (align == kAligns.end())
                                    wrong("a column's align is not \"start\", \"centre\" or \"end\"");
                                else
                                    held.align = align->second;
                            }
                            else if (setting == "sortable" && value.is_boolean())
                                held.sortable = value.get<bool>();
                            else if (setting != "heading" && setting != "width" && setting != "about")
                                wrong(std::format("a column has no setting named {}, or it is of the wrong kind", setting));
                        }
                        widget->columns.push_back(std::move(held));
                    }
                }
                made = std::move(widget);
                break;
            }
            case Kind::Tabs:
            {
                auto widget = std::make_unique<widgets::Tabs>(name, style(styles->tabs));
                tabs = widget.get();
                made = std::move(widget);
                break;
            }
            case Kind::List:
                made = std::make_unique<widgets::ListBox>(name, style(styles->list), bars->down);
                break;
            case Kind::Window:
            {
                // Centred on the desktop, as windows open; a place moves it.
                const Point extent = pair(&node, "size").value_or(Point { });
                if (extent.x <= 0 || extent.y <= 0)
                    wrong("a window needs a size");
                auto widget = std::make_unique<widgets::Window>(name, style(styles->window), extent.x, extent.y);
                if (const std::string title = text(&node, "title"); !title.empty())
                    widget->title = shown(title);
                widget->icon = text(&node, "icon");
                group = &widget->content();
                made = std::move(widget);
                break;
            }
        }

        if (const std::string help = text(&node, "help"); !help.empty() && context->strings)
            made->tooltip = context->strings->get(help);

        // ── 3. Size and place ──
        std::optional<Point> size = pair(&node, "size");
        if (const auto clip = node.find("clip"); clip != node.end())
        {
            if (clip->is_boolean())
                made->clip_children = clip->get<bool>();
            else
                wrong("clip is not true or false");
        }
        if (const auto place = node.find("place"); place == node.end())
        {
            // Only a size: the slot the widget asks of the stack that holds it. A window has placed itself.
            if (size && kind->kind != Kind::Window)
                made->placement = top_left(0, 0, size->x, size->y);
        }
        else
        {
            if (!place->is_object())
                wrong("place is not a group of settings");
            else
            {
                for (const auto& [setting, _] : place->items())
                {
                    if (setting != "anchor" && setting != "offset" && setting != "size" && setting != "anchors" && setting != "offsets" && setting != "about")
                        wrong(std::format("place has no setting named {}", setting));
                }
            }
            if (place->is_object() && place->contains("anchors"))
            {
                // Each edge tied to a fraction of the parent, so the widget follows a window that is resized.
                if (stack)
                    wrong("place.anchors: a stack is as large as what it holds");
                else if (place->contains("anchor") || place->contains("offset") || place->contains("size"))
                    wrong("place has anchors and offsets, or an anchor, an offset and a size");
                else if (const auto anchors = four(&*place, "anchors"))
                    made->placement = { *anchors, four(&*place, "offsets").value_or(Rect { }) };
            }
            else if (place->is_object())
            {
                const std::string anchor_name = text(&*place, "anchor");
                const auto anchor = std::ranges::find(kAnchors, anchor_name, &AnchorName::name);
                const Point offset = pair(&*place, "offset").value_or(Point { });
                if (const auto placed_size = pair(&*place, "size"))
                {
                    if (stack)
                        wrong("place.size: a stack is as large as what it holds");
                    size = placed_size;
                }
                if (size)
                    made->placement = top_left(0, 0, size->x, size->y);
                if (anchor == kAnchors.end())
                    wrong(std::format("place has no anchor named \"{}\"", anchor_name));
                else if (stack)
                {
                    stack->horizontal = anchor->horizontal;
                    stack->vertical = anchor->vertical;
                    stack->offset = offset;
                }
                else if (!size)
                    wrong("a place needs a size");
                else
                {
                    // An edge tied to the parent's start, middle or end, as the placement helpers tie it.
                    const auto tie = [](Align align, f32 in, f32 length, f32* fraction0, f32* fraction1, f32* edge0, f32* edge1) {
                        f32 fraction = 0;
                        f32 from = in;
                        if (align == Align::Centre)
                        {
                            fraction = 0.5f;
                            from = in - length / 2;
                        }
                        else if (align == Align::End)
                        {
                            fraction = 1;
                            from = -in - length;
                        }
                        *fraction0 = *fraction1 = fraction;
                        *edge0 = from;
                        *edge1 = from + length;
                    };
                    Placement placed;
                    tie(anchor->horizontal, offset.x, size->x, &placed.anchors.x0, &placed.anchors.x1, &placed.offsets.x0, &placed.offsets.x1);
                    tie(anchor->vertical, offset.y, size->y, &placed.anchors.y0, &placed.anchors.y1, &placed.offsets.y0, &placed.offsets.y1);
                    made->placement = placed;
                }
            }
        }

        // ── 4. Behaviour: the action a press runs, found now ──
        if (const auto on = node.find("on"); on != node.end() && button)
        {
            if (!on->is_object())
                wrong("on is not a group of events");
            else
            {
                for (const auto& [event, call] : on->items())
                {
                    if (event != "press")
                        wrong(std::format("on has no event named {}", event));
                    else if (!call.is_object())
                        wrong("on.press is not { do, with }");
                    else if (call.contains("script") || call.contains("call"))
                        // shortcut: only actions the code names run; hand { script, call } to the script engine
                        // (Behaviour::Kind::Script) once layout files may carry scripts.
                        wrong("on.press: scripts are not supported yet, name an action with \"do\"");
                    else
                    {
                        const std::string action = text(&call, "do");
                        const NativeAction run = context->actions ? context->actions->find(action) : nullptr;
                        if (run == nullptr)
                            wrong(std::format("on.press: no action named \"{}\"", action));
                        button->on_press = { .kind = Behaviour::Kind::Native, .run = run, .table = context->actions, .arg = text(&call, "with") };
                    }
                }
            }
        }

        // ── 5. Bind: the value a label or a bar shows, found now ──
        if (label)
        {
            if (const auto own = node.find("text"); own != node.end() && own->is_string())
                label->text = strings::to_utf16(own->get_ref<const std::string&>());
            else if (const auto slot = bound("text"))
            {
                label->values = slot->table;
                label->slot = slot->slot;
            }
        }
        if (bar)
        {
            if (const auto slot = bound("value"))
            {
                bar->values = slot->table;
                bar->slot = slot->slot;
            }
        }
        if (!problem.empty())
            return failed();

        // ── 6. Children ──
        // A tab for each child, labelled by the string "tabs" names for it.
        const auto labels = node.find("tabs");
        if (tabs && labels != node.end() && !labels->is_array())
            return std::unexpected(std::format("{}: tabs is not a list", path));
        if (const auto children = node.find("children"); children != node.end() && (stack || group || tabs))
        {
            if (!children->is_array())
                return std::unexpected(std::format("{}: children is not a list", path));
            if (tabs && (labels == node.end() || labels->size() != children->size()))
                return std::unexpected(std::format("{}: tabs does not name a string for each child", path));
            usize place = 0;
            for (const config::Json& child : *children)
            {
                std::string called = std::to_string(place++);
                if (child.is_object() && child.contains("name") && child["name"].is_string())
                    called = child["name"].get<std::string>();
                auto built = build_widget(&child, context, std::format("{}/{}", path, called));
                if (!built)
                    return built;
                if (stack)
                    stack->add_slot(std::move(*built));
                else if (group)
                    group->adopt(std::move(*built));
                else
                {
                    // The page is the tabs' own widget, so it takes the child's name and what the child holds.
                    const config::Json& label = (*labels)[place - 1];
                    const Widget& child = **built;
                    if (!label.is_string() || typeid(child) != typeid(Widget))
                        return std::unexpected(std::format("{}/{}: a tabs' child is a group, with a string named for it in tabs", path, called));
                    Widget& page = tabs->add_page(called, shown(label.get<std::string>()));
                    while (!(*built)->children().empty())
                        page.adopt((*built)->remove((*built)->children().front().get()));
                }
            }
        }
        return made;
    }

    std::expected<std::unique_ptr<Widget>, std::string> build_part(const InterfaceLayout* layout, std::string_view part, const BuildContext* context)
    {
        const auto node = layout->parts.find(std::string(part));
        if (!layout->parts.is_object() || node == layout->parts.end())
            return std::unexpected(std::format("no part named {}", part));
        BuildContext with_templates = *context;
        if (const auto templates = layout->parts.find(std::string(kTemplates)); templates != layout->parts.end())
            with_templates.templates = &*templates;
        // Made here, once for the part, so the styles take the colours the part is built with.
        StyleTable in_palette;
        if (with_templates.styles == nullptr && with_templates.palette != nullptr)
        {
            in_palette = game_skins::style_table(with_templates.palette);
            with_templates.styles = &in_palette;
        }
        return build_widget(&*node, &with_templates, part);
    }

    std::expected<InterfaceLayout, std::string> parse_layout(std::string_view json, InterfaceLayout base)
    {
        const auto root = config::parse_json_object(json);
        if (!root)
            return std::unexpected("not a JSON object");
        if (!base.parts.is_object())
            base.parts = config::Json::object();
        for (const auto& [name, part] : root->items())
        {
            if (name == "about")
                continue;
            if (!part.is_object())
                return std::unexpected(std::format("{} is not a group of settings", name));
            if (name == kTemplates)
            {
                for (const auto& [called, body] : part.items())
                    base.parts[std::string(kTemplates)][called] = body;
                continue;
            }
            // A name the interface lacks is an error, so a misspelt one is not quietly left out.
            if (!std::ranges::contains(kParts, std::string_view(name)))
                return std::unexpected(std::format("no part named {}", name));
            base.parts[name] = part;
        }
        return base;
    }

    std::expected<void, std::string> check_layout(const InterfaceLayout* layout, ActionTable* actions)
    {
        using namespace screens::park_view;

        // ── 1. The tool row: every tool stays reachable, a row without one would lock its windows away ──
        const BuildContext context { .actions = actions };
        const auto row = build_part(layout, kToolRowPart, &context);
        if (!row)
            return std::unexpected(row.error());
        // What is wrong with the menus is told after what is wrong with the tools themselves.
        const auto menus = read_tool_menus(layout);
        if (dynamic_cast<const widgets::Stack*>(row->get()) == nullptr)
            return std::unexpected(std::format("{} is not a stack", kToolRowPart));
        for (usize i = 0; i < kParkToolCount; ++i)
        {
            const std::string_view tool = kParkToolNames[i];
            const auto held = std::ranges::count_if((*row)->children(), [&](const auto& child) { return child->name() == tool; });
            if (held == 0)
                return std::unexpected(std::format("{} leaves out {}", kToolRowPart, tool));
            if (held > 1)
                return std::unexpected(std::format("{} names {} twice", kToolRowPart, tool));
            const Widget& slot = *core::as_pointer((*row)->find(tool));
            const widgets::Button* button = nullptr;
            if (!slot.children().empty())
                button = dynamic_cast<const widgets::Button*>(slot.children().front().get());
            if (button == nullptr)
                return std::unexpected(std::format("{}/{} is not an image_button", kToolRowPart, tool));
            if (menus && menus->of_tool[i].empty() && button->on_press.run == nullptr)
                return std::unexpected(std::format("{}/{} has no menu, and no on.press says what it does", kToolRowPart, tool));
        }

        if (!menus)
            return std::unexpected(menus.error());

        // ── 2. The park bar ──
        if (const auto bar = build_park_bar(layout, &builtin_palette(), nullptr); !bar)
            return std::unexpected(bar.error());

        // ── 3. The round panels ──
        for (const std::string_view part : { screens::info::kInfoPanelPart, screens::info::kPlacingPanelPart, screens::info::kDesignPlacingPanelPart })
        {
            screens::info::InfoPanelStyle unused;
            if (const auto read = screens::info::read_info_panel(layout, part, &unused); !read)
                return std::unexpected(read.error());
        }

        // ── 4. The dialogs ──
        if (const auto about = screens::dialogs::build_about_window(layout, &builtin_palette(), nullptr); !about)
            return std::unexpected(about.error());
        for (const screens::dialogs::FileDialogMode mode : { screens::dialogs::FileDialogMode::Load, screens::dialogs::FileDialogMode::Save })
        {
            if (const auto files = screens::dialogs::build_file_dialog(layout, mode, nullptr); !files)
                return std::unexpected(files.error());
        }

        // ── Map, management, tutorial and MixMaster windows ──
        if (const auto map = screens::map::build_map_window(layout); !map)
            return std::unexpected(map.error());
        if (const auto window = screens::management::build_management_window(layout, &builtin_palette()); !window)
            return std::unexpected(window.error());
        if (const auto staff = screens::management::build_staff_roster(layout, &builtin_palette(), nullptr); !staff)
            return std::unexpected(staff.error());
        if (const auto guide = screens::tutorial::build_tutorial_guide(layout, &builtin_palette()); !guide)
            return std::unexpected(guide.error());
        for (const screens::mixmaster::MixMasterWindow window : { screens::mixmaster::MixMasterWindow::Sequencer, screens::mixmaster::MixMasterWindow::Effects, screens::mixmaster::MixMasterWindow::Displays })
        {
            if (const auto held = screens::mixmaster::build_mixmaster_window(layout, window, nullptr); !held)
                return std::unexpected(held.error());
        }

        // ── 5. The front screen's menus ──
        if (const auto front = screens::front::read_front_menus(layout); !front)
            return std::unexpected(front.error());
        if (const auto designer = screens::front::build_peep_designer(layout, nullptr); !designer)
            return std::unexpected(designer.error());
        if (const auto prompt = screens::front::build_peep_name(layout, nullptr); !prompt)
            return std::unexpected(prompt.error());

        // ── 6. The loading screen ──
        if (const auto view = screens::loading_screen::build_view(layout, &builtin_palette()); !view)
            return std::unexpected(view.error());

        // ── 7. The options and career windows, the park's messages, ride camera and camera recorder ──
        if (const auto options = screens::options::build_options_dialog(layout, nullptr); !options)
            return std::unexpected(options.error());
        if (const auto careers = screens::career::build_career_dialog(layout, nullptr); !careers)
            return std::unexpected(careers.error());
        if (const auto riding = build_ride_camera_panel(layout, nullptr); !riding)
            return std::unexpected(riding.error());
        if (const auto messages = build_message_drawer(layout, nullptr); !messages)
            return std::unexpected(messages.error());
        if (const auto recorder = screens::park_view::build_camera_recorder(layout, nullptr); !recorder)
            return std::unexpected(recorder.error());

        // ── 8. The build screens (screens/build/) ──
        if (const auto picker = screens::build::build_picker_window(layout, &builtin_palette()); !picker)
            return std::unexpected(picker.error());
        if (const auto designs = screens::build::build_design_browser(layout, &builtin_palette()); !designs)
            return std::unexpected(designs.error());
        if (const auto pictures = screens::build::build_picture_browser(layout, &builtin_palette()); !pictures)
            return std::unexpected(pictures.error());
        for (const std::string_view part : { screens::build::kDeleteAreaPart, screens::build::kStructureGrabPart, screens::build::kStructurePlacePart })
        {
            if (const auto panel = screens::build::build_delete_area_panel(layout, part, nullptr); !panel)
                return std::unexpected(panel.error());
        }
        for (const std::string_view part : { screens::build::kFootpathPanelPart, screens::build::kLandPanelPart, screens::build::kPoolPanelPart, screens::build::kEnclosurePanelPart })
        {
            if (const auto place = screens::build::read_build_panel(layout, part); !place)
                return std::unexpected(place.error());
        }
        const screens::build::ConstructionPanelStyle track_style = game_skins::construction_panel_style(&builtin_palette());
        if (const auto track = screens::build::build_construction_panel(layout, &track_style, &builtin_palette(), nullptr); !track)
            return std::unexpected(track.error());
        return { };
    }

    std::expected<InterfaceLayout, std::string> read_layout_folder(const std::filesystem::path* folder, InterfaceLayout base)
    {
        std::error_code error;
        std::vector<std::filesystem::path> files;
        for (std::filesystem::directory_iterator it(*folder, error), end; !error && it != end; it.increment(error))
        {
            if (it->is_regular_file(error) && it->path().extension() == ".json")
                files.push_back(it->path());
        }
        std::ranges::sort(files); // So which file wins a part named twice does not depend on the file system
        for (const std::filesystem::path& file : files)
        {
            const auto text = config::read_text_file(&file);
            if (!text)
                return std::unexpected(text.error());
            if (!*text)
                continue;
            auto parsed = parse_layout(**text, std::move(base));
            if (!parsed)
                return std::unexpected(std::format("{}: {}", file.filename().string(), parsed.error()));
            base = std::move(*parsed);
        }
        return base;
    }

    config::Json dump_tree(const Widget* root, std::string_view path)
    {
        std::string_view kind = "widget";
        if (typeid(*root) == typeid(Widget))
            kind = "group";
        else if (dynamic_cast<const widgets::Stack*>(root) != nullptr)
            kind = "stack";
        else if (dynamic_cast<const widgets::Rows*>(root) != nullptr)
            kind = "rows";
        else if (dynamic_cast<const widgets::Button*>(root) != nullptr)
            kind = "button";
        else if (dynamic_cast<const widgets::Panel*>(root) != nullptr)
            kind = "panel";
        else if (dynamic_cast<const widgets::Label*>(root) != nullptr)
            kind = "label";
        else if (dynamic_cast<const screens::loading_screen::Image*>(root) != nullptr)
            kind = "image";
        else if (dynamic_cast<const screens::loading_screen::ProgressBar*>(root) != nullptr)
            kind = "progress_bar";
        else if (dynamic_cast<const screens::loading_screen::StageList*>(root) != nullptr)
            kind = "stage_list";
        else if (dynamic_cast<const widgets::ScrollArea*>(root) != nullptr)
            kind = "scroll";
        else if (dynamic_cast<const widgets::EditBox*>(root) != nullptr)
            kind = "text_input";
        else if (dynamic_cast<const widgets::Tickbox*>(root) != nullptr)
            kind = "checkbox";
        else if (dynamic_cast<const widgets::Slider*>(root) != nullptr)
            kind = "slider";
        else if (dynamic_cast<const widgets::Dropdown*>(root) != nullptr)
            kind = "dropdown";
        else if (dynamic_cast<const widgets::Spinner*>(root) != nullptr)
            kind = "spinner";
        else if (dynamic_cast<const widgets::ColumnTable*>(root) != nullptr)
            kind = "table";
        else if (dynamic_cast<const widgets::Tabs*>(root) != nullptr)
            kind = "tabs";
        else if (dynamic_cast<const widgets::ListBox*>(root) != nullptr)
            kind = "list";
        else if (dynamic_cast<const widgets::Window*>(root) != nullptr)
            kind = "window";
        const Rect& rect = root->rect();
        config::Json dumped { { "name", root->name() }, { "path", path }, { "kind", kind }, { "rect", { rect.x0, rect.y0, rect.x1, rect.y1 } } };
        if (!root->visible)
            dumped["hidden"] = true;
        for (const auto& child : root->children())
        {
            std::string below(child->name());
            if (!path.empty())
                below = std::format("{}/{}", path, child->name());
            dumped["children"].push_back(dump_tree(child.get(), below));
        }
        return dumped;
    }

    std::vector<std::string_view> changed_parts(const InterfaceLayout* before, const InterfaceLayout* after)
    {
        const auto held = [](const InterfaceLayout* layout, std::string_view name) {
            const auto found = layout->parts.find(std::string(name));
            if (!layout->parts.is_object() || found == layout->parts.end())
                return config::Json();
            return *found;
        };
        const bool templates = held(before, kTemplates) != held(after, kTemplates);
        std::vector<std::string_view> changed;
        for (const std::string_view part : kParts)
        {
            if (templates || held(before, part) != held(after, part))
                changed.push_back(part);
        }
        return changed;
    }

    LayoutStamp layout_stamp(std::span<const std::filesystem::path> folders)
    {
        LayoutStamp stamp;
        for (const std::filesystem::path& folder : folders)
        {
            std::error_code error;
            for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
            {
                if (it->path().extension() != ".json")
                    continue;
                std::error_code unread;
                ++stamp.files;
                stamp.bytes += it->file_size(unread);
                stamp.newest = std::max(stamp.newest, it->last_write_time(unread));
            }
        }
        return stamp;
    }

    std::span<const std::string_view> layout_parts()
    {
        return kParts;
    }

    const InterfaceLayout& builtin_layout()
    {
        // Parsed once: the embedded files never change while the program runs.
        static const InterfaceLayout layout = [] {
            InterfaceLayout read;
            for (const assets::EmbeddedFile& file : assets::embedded_files())
            {
                if (!file.path.starts_with(kBuiltinFolder) || !file.path.ends_with(".json"))
                    continue;
                auto parsed = parse_layout(assets::as_text(file.bytes), std::move(read));
                if (!parsed)
                {
                    logging::logger("ui").error("{}: {}", file.path, parsed.error());
                    return InterfaceLayout { };
                }
                read = std::move(*parsed);
            }
            if (read.parts.is_null())
                logging::logger("ui").error("layout: not built in");
            return read;
        }();
        return layout;
    }

} // namespace rct3::ui
