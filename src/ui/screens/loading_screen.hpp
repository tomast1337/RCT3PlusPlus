// SPDX-License-Identifier: GPL-3.0-or-later
//
// The screen shown while the game starts and while a park loads. Its backdrop is drawn in code, flat as the
// game's own: two plain blues, dark above the middle of the game's logo and light below, a white band across the
// screen behind the logo (its picture is on white) with a thin pale line just above it. Over that stands one
// column in the middle of the screen, built from the "loading" part of the layout file (ui/layout.hpp): built
// in, the logo (the one picture taken from the game), and under it a heading with the share done, a bar with
// round ends, the stages of the load each marked done, under way or waiting, and a line of detail: the last
// thing loading reported, and how many warnings it gave, which the log holds in full.
//
// The column's measures grow with the screen's height, so it reads the same on every window; text keeps its
// font's size, as the rest of the interface does. What has no content (no logo, no text, no stages, no
// progress) is left out and the rest closes up. Nothing moves; the owner draws the screen again whenever
// something changes.
#pragma once

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list.hpp"
#include "ui/font/set.hpp"
#include "ui/palette.hpp"
#include "ui/values.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/stack.hpp"

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rct3::ui
{
    struct InterfaceLayout;
} // namespace rct3::ui

namespace rct3::ui::screens::loading_screen
{

    /// The game's logo, in the startup logos' overlay.
    inline constexpr std::string_view kLogoFile = "gui/Banner/Banner.common.ovl";
    inline constexpr std::string_view kLogo = "RCT3Logo";
    inline constexpr std::string_view kHeadingText = "LoadingScreen_NowLoading";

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

    // ── The widgets the layout file's kinds "image", "progress_bar" and "stage_list" make ──

    /// A picture, as large as fits its slot without changing shape. The owner gives the picture named `image`.
    class Image : public Widget
    {
    public:
        Image(std::string name, std::string image);

        std::string image;
        std::optional<Picture> picture;

        [[nodiscard]] Point fitted(Point room) const override;
        void draw(DrawContext& context) const override;
    };

    /// A bar with round ends, filled from the left by the share (0..1) its table holds at `slot`; below 0, and
    /// without a table, there is no bar.
    class ProgressBar : public Widget
    {
    public:
        explicit ProgressBar(std::string name);

        const ValueTable* values = nullptr;
        usize slot = 0;

        [[nodiscard]] std::optional<f32> progress() const;
        [[nodiscard]] Point fitted(Point room) const override;
        void draw(DrawContext& context) const override;
    };

    /// A row for each stage, as tall as the slot: a disc that tells its state, then its name.
    class StageList : public Widget
    {
    public:
        explicit StageList(std::string name);

        font::FontRole font = font::FontRole::Medium;
        f32 marker = 10;               ///< Across each disc, before the scale
        f32 scale = 1;                 ///< Of the disc and its ring
        std::span<const Stage> stages; ///< The owner's, for as long as it draws

        [[nodiscard]] Point fitted(Point room) const override;
        void draw(DrawContext& context) const override;
    };

    // ── The screen ──

    /// What the code writes for the column to show, by the names the layout file binds.
    inline constexpr std::string_view kHeadingValue = "loading.heading";
    inline constexpr std::string_view kPercentValue = "loading.percent";   ///< "25%"
    inline constexpr std::string_view kProgressValue = "loading.progress"; ///< 0..1; below 0 there is none
    inline constexpr std::string_view kDetailValue = "loading.detail";
    inline constexpr std::string_view kWarningValue = "loading.warning";

    struct Content
    {
        std::u16string_view heading;
        std::span<const Stage> stages;
        std::u16string_view detail;
        std::u16string_view warning;
        std::optional<f32> progress; ///< 0..1; without it there is no bar and no share
    };

    /// The column as built, with the values it shows.
    struct View
    {
        std::unique_ptr<Desktop> desktop;
        std::unique_ptr<ValueTable> values;
        widgets::Stack* column = nullptr;
        Image* logo = nullptr;       ///< The column's child named "logo", when it is a picture: give it one
        StageList* stages = nullptr; ///< The column's child named "stages", when it is a stage list
        usize heading = 0;           ///< The values' slots
        usize percent = 0;
        usize progress = 0;
        usize detail = 0;
        usize warning = 0;
    };

    /// Builds the layout's "loading" part; an error when it cannot be built or is not a stack. Text takes its
    /// colours from `palette`.
    [[nodiscard]] std::expected<View, std::string> build_view(const InterfaceLayout* layout, const Palette* palette);

    /// The bar's filled part for `progress`: from its left end, never narrower than it is tall, so both ends
    /// stay round; empty at 0.
    [[nodiscard]] Rect bar_fill(Rect bar, f32 progress);

    /// How far a load made of `total` stages of about equal size has got once `done` of them are done.
    [[nodiscard]] f32 stage_progress(usize done, usize total);

    /// The progress in whole percent, as in "25%".
    [[nodiscard]] std::u16string percent_text(f32 progress);

    /// Draws the whole screen over `screen`, which starts at the list's origin, in the list's units. Text in a
    /// role `fonts` lacks is not drawn.
    void draw(DrawList* list, Rect screen, View* view, const Palette* palette, const font::FontSet* fonts, const Content* content);

} // namespace rct3::ui::screens::loading_screen
