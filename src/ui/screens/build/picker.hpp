// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that opens beside the build menus' buttons: the rides, shops or scenery of one kind, to pick one
// to build. It has the frame of the options window: the menu's icon in the corner and its name as the title.
// Under the title a search box; under that a row of filters; then the items as a grid of icons that scrolls,
// filling as many columns as fit. The window resizes from its edges and the grid reflows.
//
// An item's tile shows its add-on pack's badge in the top-right corner and its theme's filter picture in
// the top-left one.
//
// Resting the pointer on an item tells its name, how it sits on the grid or what building it starts, and
// its price. Items dearer than the cash the owner hands the window are shaded red. Items of one set, such as
// the pieces of a building, follow a heading that opens to show them; headings start closed. Items are in
// the order of their names.
//
// - The search box keeps only the items whose names hold what was typed, ignoring case and accents; a
//   heading stays, open, while any of its items match. Escape empties the box, then closes the window.
// - Object filters, one for each kind of item (steel coasters, lamps, roofs) when there are more than one:
//   a kind's items show while its filter is on and hide while it is off. Items of no kind always show.
// - Theme filters, one for each theme the owner hands the window, in its order, when it hands more than one:
//   a theme's items show while its filter is on (in colour) and hide while it is off (grey), whether the
//   window holds any or not. Items of no theme always show.
// - Pack filters, one for each add-on pack the items come from: while any is on, only the items of the packs
//   that are on show.
//
// A button left of the title bar's close button collapses the items to a line each, their picture small
// beside their name, and expands them back to tiles.
//
// Picking an item marks it; the owner asks for it with take_picked(). The window knows nothing of the items:
// the owner hands it rows (rows.hpp makes them) and gets back the number it gave the row picked.
//
// The window's first size, its search box and its list are the layout file's part "build.picker"
// (build_picker_window); the filters and the tiles are laid out here, from what the window shows.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/scroll_area.hpp"
#include "ui/widgets/window.hpp"
#include "units/units.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui::screens::build
{

    namespace build_picker
    {
        /// The filters between the search box and the grid.
        inline constexpr f32 kGap = 4;
        inline constexpr f32 kFilter = 30;  ///< Width and height of a filter: the kinds' icons are this big
        inline constexpr f32 kGroupGap = 8; ///< Between the object, theme and pack filters
        inline constexpr f32 kNote = 16;    ///< Under the grid, while there is a note

        /// The grid.
        inline constexpr f32 kTile = 72;
        inline constexpr f32 kTileIcon = 64;
        inline constexpr f32 kBadge = 16; ///< In a tile's top corners

        /// The list while collapsed: a line for each item, its picture small at its start, as the game's list has them.
        inline constexpr f32 kLine = 16;
        inline constexpr f32 kLineIcon = 14;

        /// The button that collapses and expands the items, left of the title bar's buttons. Chosen by eye.
        inline constexpr f32 kCollapseSize = 20;
        inline constexpr f32 kCollapseGap = 6;
    } // namespace build_picker

    /// One item, or a heading over a set of them, as the window shows it.
    struct PickerRow
    {
        std::u16string name;
        std::string key;                 ///< Its widget's name: the item's symbol, or a heading's text or icon
        std::string icon;                ///< Skin
        std::u16string size;             ///< Second line of the help, under the name
        std::u16string price;            ///< Third line; empty when the item has no price
        units::Money cost { };           ///< The price
        std::string badge;               ///< Skin in the right-hand corner, if any
        std::string style;               ///< The theme's name; empty for items of no theme
        u32 addon = 0;                   ///< 0 for the base game, else its add-on pack
        std::string kind;                ///< Its object filter's name ("Coaster_Steel"); empty for none
        usize item = 0;                  ///< The owner's number for the item
        bool locked = false;             ///< Shown, but not to be picked until it is invented
        std::optional<f32> progress;     ///< How far research has got with it, 0 to 1, while it is under way
        i32 rank = 0;                    ///< Rows sort by this first, then by name
        std::vector<PickerRow> children; ///< A heading's rows; a row with any is a heading
    };

    /// A theme the window offers a filter for.
    struct PickerTheme
    {
        std::string name;     ///< As rows name it, and its filter's skins
        std::u16string title; ///< As the player reads it
    };

    struct BuildPickerStyle
    {
        widgets::WindowStyle window;
        std::string collapse_icon; ///< On the button that collapses the items, while they are expanded
        std::string expand_icon;   ///< ... and that expands them, while collapsed
        std::string open_heading;  ///< On an open heading
        std::string closed_heading;
        std::string object_filter;     ///< + an object filter's name: its skin while on
        std::string object_filter_off; ///< ... and while off
        std::string object_help;       ///< + an object filter's name: the string key of its help
        std::string style_filter;      ///< + the theme's name: the skin of its filter while on
        std::string style_filter_off;  ///< ... and while off
        std::string pack_filter;       ///< + the pack's number from 0: the picture of its filter
        f32 pack_icon_scale = 0.5f;    ///< The pictures are badges drawn larger elsewhere
        std::string pack_name;         ///< + the pack's number from 0: the string key of its name
        std::string style_help;        ///< String key of the theme filters' help, under the theme's name
        Color text_colour { };
        Color hint_colour { };
        Color hover_colour { };
        Color picked_colour { };
        Color pack_on_colour { };             ///< Behind a pack filter that is on
        Color dear_colour = hex("#d0101070"); ///< Over items the park cannot pay for
        Color locked_colour { };              ///< Over items not invented yet
        Color progress_back { };              ///< Under the bar of the item under research
        Color progress_colour { };
    };

    class BuildPickerRow;

    inline constexpr std::string_view kPickerPart = "build.picker";

    /// The layout's part "build.picker", built: an error when it has no size, no text_input named search or no
    /// scroll named list with a bar down only.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_picker_window(const InterfaceLayout* layout, const Palette* palette);

    class BuildPicker : public widgets::Window
    {
    public:
        /// `held` is what build_picker_window gave. `icon`: the skin in the window's corner. `themes`: those to
        /// offer filters for.
        BuildPicker(std::string name, BuildPickerStyle style, std::unique_ptr<Widget> held, const StringTable* strings, std::u16string title, std::string icon, std::vector<PickerRow> rows, std::vector<PickerTheme> themes = { });

        /// The item of each row picked since the last call, the last one.
        [[nodiscard]] std::optional<usize> take_picked();
        [[nodiscard]] std::optional<usize> picked() const
        {
            return picked_;
        }
        /// Marks the row of `item` (the owner's number for it), opening its heading, without picking it.
        // shortcut: the list is not scrolled to the row; scroll it once lists grow long enough to hide it.
        void show_item(usize item);
        /// What the park can pay; items dearer are shaded. None: money never runs out.
        std::optional<units::Money> cash;
        /// A line under the grid, e.g. to say what the window leaves out.
        std::u16string note;
        /// The kinds and themes whose filters are off, by name, and the packs whose filters are on. The owner
        /// may set them before the first update to restore them.
        std::set<std::string, std::less<>> kinds_off;
        std::set<std::string, std::less<>> styles_off;
        std::set<u32> packs_only;
        /// The items shown as lines; the owner may set it before the first update, as the filters.
        bool collapsed = false;

        // For tests and owners that drive the window.
        [[nodiscard]] std::span<BuildPickerRow* const> rows() const
        {
            return rows_;
        }
        [[nodiscard]] widgets::EditBox& search_box() const
        {
            return *search_;
        }
        /// The object filters, the theme filters, then the pack filters; named after the kind, the theme, and
        /// "pack" + the pack's number.
        [[nodiscard]] std::span<widgets::Button* const> filters() const
        {
            return filters_;
        }

        bool on_key(const KeyPress& key) override;
        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        void add_rows(const std::vector<PickerRow>* rows, BuildPickerRow* heading);
        void add_filters(const std::vector<PickerTheme>* themes);
        /// Lays the filters out in rows `width` units wide, a little apart between groups, and the grid below.
        void wrap_filters(f32 width);
        /// Whether the filters and the search let `row` show; a heading while any of its rows do.
        [[nodiscard]] bool shows(const PickerRow* row) const;
        void lay_out();

        BuildPickerStyle style_;
        const StringTable& strings_;
        std::vector<PickerRow> data_;
        std::vector<BuildPickerRow*> rows_;
        struct FilterKey
        {
            enum class Group : u8
            {
                Object,
                Theme,
                Pack,
            };
            Group group = Group::Object;
            std::string name; ///< Of the kind or the theme
            u32 pack = 0;
        };
        std::vector<widgets::Button*> filters_;
        std::vector<FilterKey> keys_; ///< Of each filter
        widgets::EditBox* search_ = nullptr;
        widgets::Button* collapse_ = nullptr;
        bool laid_collapsed_ = false;
        widgets::ScrollArea* list_ = nullptr;
        std::u16string query_; ///< Folded, as the layout last filtered by
        bool dirty_ = true;
        f32 filters_top_ = 0;       ///< Of the first row of filters, and of the list with none: the part's list's top
        f32 list_foot_ = 0;         ///< From the content's bottom edge to the list's, without a note
        f32 laid_width_ = 0;        ///< Of the grid when it was laid out
        f32 laid_filter_width_ = 0; ///< Of the window's content when the filters were wrapped
        bool laid_note_ = false;
        std::optional<usize> picked_;
        std::optional<usize> picked_out_;
    };

    /// An item of the grid, or a heading.
    class BuildPickerRow : public Widget
    {
    public:
        BuildPickerRow(std::string name, const BuildPickerStyle* style, const PickerRow* row, BuildPickerRow* heading);

        [[nodiscard]] const PickerRow& row() const
        {
            return row_;
        }
        [[nodiscard]] std::optional<BuildPickerRow&> heading() const
        {
            return core::maybe(heading_);
        }
        [[nodiscard]] bool is_heading() const
        {
            return !row_.children.empty();
        }
        bool open = false;   ///< Headings: their rows show
        bool picked = false; ///< Drawn marked
        bool line = false;   ///< Drawn as a line of the collapsed list, not a tile
        bool dear = false;   ///< Costs more than the park can pay

        /// True once for each click since the last call.
        [[nodiscard]] bool take_click()
        {
            return std::exchange(clicked_, false);
        }

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool clicks() const override
        {
            return true;
        }
        void on_release(Point p, bool inside) override;
        void draw(DrawContext& context) const override;

    private:
        const BuildPickerStyle& style_;
        const PickerRow& row_;
        BuildPickerRow* heading_ = nullptr;
        bool clicked_ = false;
    };

} // namespace rct3::ui::screens::build
