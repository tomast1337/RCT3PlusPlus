// SPDX-License-Identifier: GPL-3.0-or-later
//
// The round panel in the bottom-left corner of the park view that builds animal enclosures, opened by the rides
// menu's enclosures button. It has the pool panel's shape: a disc in the corner with tabs on a ring round it, and a
// strip running out to the right of the disc that shows the page of the tab out.
//
// Tabs, going round the ring: fences, animal houses, viewing galleries and animal toys, as in the game. The fences
// page holds the kinds of fence in a row, weakest first, and the delete tool at its end; it opens with the first
// fence picked. The houses' and toys' pages show their pictures on round buttons in two rows. Picking one puts it
// out instead of what was out before; opening the fences' tab puts the fence last picked out again. Before the
// tabs, the fences page has a switch that shows the tiles animals may walk on, and the houses page a button that
// turns the house being placed. An arrow at the right end of the band puts the strip away, leaving the disc and the
// tabs. The disc shows the picture of what is picked; the band tells what the button under the pointer is, else the
// tab's help.
//
// Tabs whose feature is not built are greyed. The panel keeps no park state; the owner hears through take_change()
// what the player picked.
#pragma once

#include "core/types.hpp"
#include "ui/screens/build/paths.hpp"
#include "ui/screens/info/panel.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/label.hpp"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui::screens::build
{

    inline constexpr std::string_view kEnclosurePanelPart = "build.enclosures";

    struct EnclosurePanelStyle
    {
        info::CodedInfoPanel coded;
        std::string tab_face;   ///< Behind each tab's icon
        std::string close_icon; ///< On the close button
        std::string hide_icon;  ///< On the button at the band's right end that puts the strip away
        std::string walk_icon;  ///< The switch showing the tiles animals walk on, off and on
        std::string walk_on_icon;
        std::string turn_icon;                                                         ///< The button turning the house being placed
        Point margin { info::info_panel::kDiscMargin, info::info_panel::kDiscMargin }; ///< From the screen's left and bottom edges to the disc
        f32 raise = 0;                                                                 ///< Of the disc and its close button, clear of the tool row and its open menu
        Color text_colour { };
        Color chosen { }; ///< The ring round the button picked
    };

    /// The panel's tabs, in their order round the ring.
    enum class EnclosurePage : u8
    {
        Fences,
        Houses,
        Galleries,
        Toys,
    };

    /// A fence, delete tool, house or toy the player can pick.
    struct EnclosureChoice
    {
        std::string icon;
        std::u16string help;
    };

    /// What is picked: a choice of a page, by its place among the page's choices.
    struct EnclosurePick
    {
        EnclosurePage page = EnclosurePage::Fences;
        usize choice = 0;
        friend bool operator==(const EnclosurePick&, const EnclosurePick&) = default;
    };

    namespace enclosure_panel
    {
        inline constexpr f32 kCell = 42;     ///< A picture to pick, with the room round it
        inline constexpr usize kRows = 2;    ///< Of the houses' and toys' pages; the fences stand in one
        inline constexpr f32 kBodyLeft = 40; ///< From the strip's left edge to the page, past the ring's tabs
        inline constexpr f32 kBodyRight = 16;
        inline constexpr f32 kBodyTop = 30;
        inline constexpr f32 kStatusGap = 8;
        inline constexpr f32 kDiscIcon = 56; ///< The picture of what is picked, on the disc
        inline constexpr f32 kCloseLeft = 9;
        inline constexpr f32 kCloseBottom = 9;
        /// Of the ring's slots (footpath_tab_offset): the walking tiles' switch or the turn button, then each tab's in
        /// the order of EnclosurePage.
        inline constexpr i32 kToolSlot = 0;
        inline constexpr std::array<i32, 4> kTabSlots { 1, 2, 3, 4 };
    } // namespace enclosure_panel

    class EnclosurePanel : public Widget
    {
    public:
        EnclosurePanel(std::string name, EnclosurePanelStyle style, const StringTable* strings);

        /// Opens the panel on the fences page with the first fence picked, offering `fences` (the delete tool last),
        /// `houses` and `toys`.
        void show(std::vector<EnclosureChoice> fences, std::vector<EnclosureChoice> houses, std::vector<EnclosureChoice> toys);
        void hide();
        [[nodiscard]] bool showing() const
        {
            return visible;
        }

        [[nodiscard]] std::optional<EnclosurePick> picked() const
        {
            return picked_;
        }
        [[nodiscard]] std::optional<EnclosurePage> page() const
        {
            return page_;
        }
        /// Lights the walking tiles' switch as the view shows them.
        void set_walking_tiles(bool shown)
        {
            walk_->on = shown;
        }

        /// True once after the player picked something else.
        [[nodiscard]] bool take_change()
        {
            return std::exchange(changed_, false);
        }
        /// True once after the player closed the panel.
        [[nodiscard]] bool take_closed()
        {
            return std::exchange(closed_, false);
        }
        /// True once after each press of the turn button.
        [[nodiscard]] bool take_turn()
        {
            return turn_->take_click();
        }
        /// True once after each press of the walking tiles' switch.
        [[nodiscard]] bool take_walking_tiles()
        {
            return walk_->take_click();
        }

        [[nodiscard]] Rect disc() const;
        [[nodiscard]] Rect strip() const;

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool covers(Point p) const override;
        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        void open(std::optional<EnclosurePage> page);
        void place();
        [[nodiscard]] Point body_size() const;
        [[nodiscard]] const std::vector<EnclosureChoice>& choices_of(std::optional<EnclosurePage> page) const;

        EnclosurePanelStyle style_;
        const StringTable& strings_;
        widgets::Button* close_ = nullptr;
        widgets::Button* hide_ = nullptr;
        widgets::Button* walk_ = nullptr;
        widgets::Button* turn_ = nullptr;
        Widget* body_ = nullptr;
        widgets::Label* status_ = nullptr;
        std::array<widgets::Button*, 4> tabs_ { };
        std::vector<widgets::Button*> choices_;
        std::vector<EnclosureChoice> fences_;
        std::vector<EnclosureChoice> houses_;
        std::vector<EnclosureChoice> toys_;
        std::optional<EnclosurePage> page_ = EnclosurePage::Fences;
        std::optional<EnclosurePick> picked_;
        usize fence_ = 0; ///< The fence last picked, put out again by the fences' tab
        bool changed_ = false;
        bool closed_ = false;
    };

} // namespace rct3::ui::screens::build
