// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that tells about the game, opened from the park's Files menu. Two picture tabs in its top-right
// corner pick a page, whose name shows in blue on the left of them:
//
// - Program info: the game's name, then its copyright lines, numbered from 1 in the string table and read
//   until the first number that is missing. The window is as tall as they are.
// - Credits: the people who made the game, rolling slowly upwards and starting again from the top once the
//   last name has gone by. Holding the pointer down on them rolls them faster. Each installed add-on pack
//   comes first under its own name, the base game last. Each credit is one string, its parts split by '|':
//   the first part names the role and shows in blue, the others are the people, one per line. Credits sit
//   alternately towards the right and the left edge, each moved in from it by a random amount, so the roll
//   reads as a loose zig-zag.
//
// All text comes from the string table at run time. The copyright lines and credits are the game's own words,
// so our language files leave them out and they are copied from the game's installed text (add_game_credits).
// The layout is ours, after the game's: what the window holds and where is the layout file's part
// "dialogs.about" (build_about_window).
#pragma once

#include "core/types.hpp"
#include "random/generator.hpp"
#include "ui/layout.hpp"
#include "ui/palette.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/window.hpp"
#include "units/units.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::dialogs
{

    /// One line of the rolling credits.
    struct CreditLine
    {
        enum class Kind : u8
        {
            Heading, ///< A pack's name, or the game's, over its credits
            Role,
            Name,
        };
        std::u16string text;
        Kind kind = Kind::Name;
        Align align = Align::Start; ///< Which edge the line is moved in from; Centre for headings
        f32 inset = 0;              ///< From that edge, as a fraction of the roll's width
        i32 gaps = 0;               ///< Credit gaps above the line
        i32 row = 0;                ///< Lines above the line
    };

    /// Which add-on packs are installed, by the game's numbering (0 and 1).
    using AddOnPacks = std::vector<i32>;

    /// The game's name and the copyright lines, as the info page shows them.
    [[nodiscard]] std::vector<std::u16string> about_info_lines(const StringTable* strings);

    /// Copies the copyright lines and every credit from `game`, the installed game's strings, into `to`.
    void add_game_credits(StringTable* to, const StringTable* game);

    /// Every credit line in order: the packs in `packs` that have credits, newest first, then the base game.
    /// The insets come from `random`.
    [[nodiscard]] std::vector<CreditLine> credit_lines(const StringTable* strings, std::span<const i32> packs, random::RandomState* random);

    struct AboutWindowStyle
    {
        widgets::WindowStyle window;
        std::string icon;                                   ///< In the window's corner
        font::FontRole title_font = font::FontRole::Medium; ///< Of the game's name on the info page
        font::FontRole font = font::FontRole::Small;
        Color text_colour { };
        Color role_colour { };
        f32 line_gap = 5;    ///< Between the info page's lines
        f32 credit_gap = 25; ///< Above each credit
        units::PixelPace roll_speed { 40 };
        f32 fast_factor = 3;    ///< While the pointer holds the roll down
        f32 most_inset = 0.35f; ///< Of the width: the furthest a credit is moved in from its edge
    };

    enum class AboutPage : u8
    {
        Info,
        Credits,
        Count_,
    };
    inline constexpr usize kAboutPageCount = static_cast<usize>(AboutPage::Count_);

    /// The credits, rolling within their rectangle.
    class CreditsScroller : public Widget
    {
    public:
        CreditsScroller(std::string name, std::vector<CreditLine> lines, const AboutWindowStyle* style);

        /// How far the roll has moved up, in units.
        [[nodiscard]] f32 offset() const
        {
            return offset_;
        }
        /// Back to the top, as when the page opens.
        void restart()
        {
            offset_ = 0;
        }
        /// From the top of the first line to the bottom of the last, in units; 0 before the first update.
        [[nodiscard]] f32 length() const
        {
            return length_;
        }
        [[nodiscard]] const std::vector<CreditLine>& lines() const
        {
            return lines_;
        }

        /// Pressing holds it down, which rolls it faster.
        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        void update(const UpdateContext& context) override;
        void draw(DrawContext& context) const override;

    private:
        [[nodiscard]] f32 line_y(const CreditLine* line, f32 line_height) const;

        std::vector<CreditLine> lines_;
        AboutWindowStyle style_;
        f32 offset_ = 0;
        f32 length_ = 0;
    };

    inline constexpr std::string_view kAboutPart = "dialogs.about";

    /// The layout's about window part as widgets, for GameInfoBox; an error when it cannot be built, has no size
    /// or lacks a widget the window finds by name. Without `strings` no tab has a caption.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_about_window(const InterfaceLayout* layout, const Palette* palette, const StringTable* strings);

    class GameInfoBox : public widgets::Window
    {
    public:
        /// `held` is what build_about_window gave.
        GameInfoBox(std::string name, const AboutWindowStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, const AddOnPacks* packs, random::Seed seed);

        [[nodiscard]] AboutPage page() const
        {
            return page_;
        }
        void show_page(AboutPage page);

        [[nodiscard]] widgets::Button& tab(AboutPage page) const
        {
            return *tabs_.at(static_cast<usize>(page));
        }
        [[nodiscard]] const widgets::Label& caption() const
        {
            return *caption_;
        }
        [[nodiscard]] const std::vector<widgets::Label*>& info_lines() const
        {
            return info_;
        }
        [[nodiscard]] CreditsScroller& credits() const
        {
            return *credits_;
        }

        void update(const UpdateContext& context) override;

    private:
        void place_info();
        /// Makes the window as tall as the open page.
        void fit_page();

        AboutWindowStyle style_;
        std::array<Widget*, kAboutPageCount> pages_ { };
        std::array<Rect, kAboutPageCount> page_home_ { }; ///< Where the layout placed each page
        std::array<widgets::Button*, kAboutPageCount> tabs_ { };
        std::array<std::u16string, kAboutPageCount> captions_;
        widgets::Label* caption_ = nullptr;
        std::vector<widgets::Label*> info_;
        CreditsScroller* credits_ = nullptr;
        f32 info_height_ = 0; // Of the info page's lines, as of the last update
        AboutPage page_ = AboutPage::Info;
    };

} // namespace rct3::ui::screens::dialogs
