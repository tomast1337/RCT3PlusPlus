// SPDX-License-Identifier: GPL-3.0-or-later
//
// The screen shown while the game starts and while a park loads. Drawn in code, flat as the game's own: two
// plain blues, dark above the middle of the game's logo and light below, a white band across the screen behind
// the logo (its picture is on white) with a thin pale line just above it; the logo (the one picture taken from the game), and under it a heading with the share
// done, a bar with round ends, the stages of the load each marked done, under way or waiting, and a line of
// detail: the last thing loading reported, and how many warnings it gave, which the log holds in full.
//
// Everything stands in one column in the middle of the screen, sized from the screen so it reads the same on
// every window; text keeps its font's size, as the rest of the interface does. What has no content (no logo,
// no fonts, no stages, no progress) is left out and the rest closes up. Nothing moves; the owner draws the
// screen again whenever something changes.
#pragma once

#include "core/types.hpp"
#include "ui/draw_list.hpp"
#include "ui/font/font.hpp"
#include "ui/palette.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rct3::ui::screens::loading_screen
{

    /// The game's logo, in the startup logos' overlay.
    inline constexpr std::string_view kLogoFile = "gui/Banner/Banner.common.ovl";
    inline constexpr std::string_view kLogo = "RCT3Logo";
    inline constexpr std::string_view kHeadingText = "LoadingScreen_NowLoading";

    /// The screen's measures, in screen units at a scale of 1 (a 1280 by 720 screen). They are data: the
    /// "loading" part of the layout file (ui/layout.hpp) holds the built-in ones.
    struct Measures
    {
        f32 column { };      ///< The column's width, at most
        f32 margin { };      ///< Kept clear round the column
        f32 logo_height { }; ///< The logo's height, at most
        f32 heading_height { };
        f32 bar_height { };
        f32 row_height { }; ///< A stage's row
        f32 marker { };     ///< A stage's disc
        f32 detail_height { };
        f32 gap { }; ///< Between the parts
        f32 line_height { };
        f32 line_above { }; ///< From the line's bottom to the band
    };

    /// Calls `visit(name, measure)` for every measure of `measures`, by its name in the layout file.
    template<typename M, typename Visit> void each_measure(M* measures, Visit visit)
    {
        visit("column", &measures->column);
        visit("margin", &measures->margin);
        visit("logo_height", &measures->logo_height);
        visit("heading_height", &measures->heading_height);
        visit("bar_height", &measures->bar_height);
        visit("row_height", &measures->row_height);
        visit("marker", &measures->marker);
        visit("detail_height", &measures->detail_height);
        visit("gap", &measures->gap);
        visit("line_height", &measures->line_height);
        visit("line_above", &measures->line_above);
    }

    enum class StageState : u8
    {
        Waiting,
        Current,
        Done,
    };

    struct Stage
    {
        std::u16string_view name;
        StageState state = StageState::Waiting;
    };

    struct Picture
    {
        TextureId texture = 0;
        f32 width = 0;
        f32 height = 0;
    };

    struct Look
    {
        /// Flat colours, as the game's screen has: the backdrop above the split and the line below it, paper
        /// behind the logo, the line's colour again just above it, and the progress bar's.
        const Palette* palette = nullptr;
        std::optional<Picture> logo;
        const font::Font* heading_font = nullptr; ///< Without a font, its text is left out
        const font::Font* stage_font = nullptr;
        const font::Font* detail_font = nullptr;
        const Measures* measures = nullptr;
    };

    struct Content
    {
        std::u16string_view heading;
        std::span<const Stage> stages;
        std::u16string_view detail;
        std::u16string_view warning; ///< Shown under the detail, in its own colour
        std::optional<f32> progress; ///< 0..1; without it there is no bar and no share
    };

    /// Where everything goes on one screen, in the screen's units. Parts that are left out are empty.
    struct Layout
    {
        f32 scale = 1; ///< Of the measures
        Rect dark;     ///< The backdrop above the split
        Rect light;    ///< And below
        Rect band;     ///< Across the screen behind the logo; empty without one
        Rect line;
        Rect logo;
        Rect heading;
        Rect bar;
        Rect stages; ///< All the rows
        f32 row = 0;
        Rect detail; ///< The detail and the warning, one over the other
    };

    /// The layout for `screen` and what is shown: a logo `logo_width` by `logo_height` (0 for none), whether
    /// there is text, a bar, how many stages and detail lines.
    struct Parts
    {
        f32 logo_width = 0;
        f32 logo_height = 0;
        bool heading = false;
        bool bar = false;
        usize stages = 0;
        usize detail_lines = 0;
    };
    [[nodiscard]] Layout layout_for(Rect screen, const Parts* parts, const Measures* measures);

    /// The bar's filled part for `progress`: from its left end, never narrower than it is tall, so both ends
    /// stay round; empty at 0.
    [[nodiscard]] Rect bar_fill(Rect bar, f32 progress);

    /// How far a load made of `total` stages of about equal size has got once `done` of them are done.
    [[nodiscard]] f32 stage_progress(usize done, usize total);

    /// The progress in whole percent, as in "25%".
    [[nodiscard]] std::u16string percent_text(f32 progress);

    /// Draws the whole screen over `screen`, in the list's units.
    void draw(DrawList* list, Rect screen, const Look* look, const Content* content);

} // namespace rct3::ui::screens::loading_screen
