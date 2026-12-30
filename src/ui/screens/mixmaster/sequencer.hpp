// SPDX-License-Identifier: GPL-3.0-or-later
//
// The MixMaster Sequencer: the window a firework display is made in. Along its top a row of buttons plays the
// display from where its marker stands, pauses it, stops it and takes the marker back to the start, zooms the time
// scale in and out, and shows or hides the music's waveform. Below them the timeline: a ruler of seconds, then
// lanes, each shot a bar on its lane from the moment it goes off, as long as it lasts, coloured by what it puts up.
//
// Clicking an empty part of a lane asks for an effect to go there: the owner opens the effect palette, a small window
// with a tab for each kind of effect (fireworks, lasers, water jets) and a list of them; double clicking one, or
// picking it and pressing OK, puts it on the timeline where the lane was clicked. Pressing a bar picks it; dragging
// it moves it along the timeline and to other lanes; Delete takes the picked one off. Pressing the ruler moves the
// marker there. The wheel scrolls along the timeline.
//
// The Displays window lists the park's displays, adds and removes them, picks the music each plays to and opens
// one in the sequencer.
//
// None of the windows knows the displays: the owner gives the timeline its shots and the marker each frame and takes the
// player's requests from it.
//
// What each window holds and where is the layout file's parts "mixmaster.sequencer", "mixmaster.effects" and
// "mixmaster.displays" (build_mixmaster_window); the timeline draws itself, and the lists are filled by the owner.
#pragma once

#include "core/types.hpp"
#include "particles/display.hpp"
#include "ui/layout.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/scroll_bar.hpp"
#include "ui/widgets/tabs.hpp"
#include "ui/widgets/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rct3::ui::screens::mixmaster
{

    struct SequencerStyle
    {
        widgets::WindowStyle window;
        Point min_size { 420, 220 };
        f32 ruler = 16; ///< Of the ruler of seconds over the lanes
        f32 lane_height = 18;
        usize least_lanes = 8; ///< Shown even while the display uses fewer
        f32 bar_shortest = 6;  ///< Of a shot's bar, so a short one can still be picked
        f32 label_room = 30;   ///< A bar narrower than this goes without its name
        Color back { };
        Color stripe { }; ///< Behind every other lane
        Color rule { };   ///< The ruler's marks
        Color rule_text { };
        Color wave { };
        Color marker { };
        std::array<Color, 3> kinds { hex("#e8743b"), hex("#3bd16f"), hex("#3b9ee8") }; ///< Of the bars, by particles::ShotKind
        Color untied = hex("#8a8a8a");                                                 ///< A shot tied to no base placed in the park, which fires nothing
        Color picked { };                                                              ///< Round the picked bar
        Color label { };
        font::FontRole font = font::FontRole::Small;
    };

    /// The MixMaster's windows, by the layout's part that says what each holds.
    enum class MixMasterWindow : u8
    {
        Sequencer,
        Effects,
        Displays,
    };
    inline constexpr std::array<std::string_view, 3> kMixMasterParts = { "mixmaster.sequencer", "mixmaster.effects", "mixmaster.displays" };

    /// The layout's part of `window` as widgets, for the window's class; an error when it cannot be built, has no
    /// size or lacks a widget the window finds by name. Without `strings` nothing has help and no tab a name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_mixmaster_window(const InterfaceLayout* layout, MixMasterWindow window, const StringTable* strings);

    /// A shot as the timeline shows it.
    struct TimelineShot
    {
        f32 seconds = 0;
        f32 length = 0; ///< How long it lasts, seconds
        i32 lane = 0;
        particles::ShotKind kind = particles::ShotKind::Firework;
        std::u16string label { };
        bool tied = true; ///< To a base placed in the park
    };

    namespace timeline
    {
        /// Each zoom button press shows this many times more, or less, of the show.
        inline constexpr f32 kZoomStep = 2;
        inline constexpr f32 kMostSecondsPerUnit = 0.8f; ///< Zoomed out, about ten minutes across the window
        inline constexpr f32 kLeastSecondsPerUnit = 0.0125f;
        inline constexpr f32 kScrollUnits = 60; ///< Along the timeline for a notch of the wheel

        /// What part of the show the lanes take in.
        struct View
        {
            f32 seconds_per_unit = 0.1f;
            f32 first = 0; ///< At the lanes' left edge, seconds
        };

        [[nodiscard]] f32 x_at(Rect lanes, View view, f32 seconds);
        [[nodiscard]] f32 seconds_at(Rect lanes, View view, f32 x);
        /// The lane at `y` in lanes `lane_height` high from the top of `lanes`; none past the last of `count`.
        [[nodiscard]] std::optional<i32> lane_at(Rect lanes, f32 lane_height, usize count, f32 y);
        /// `view` showing `factor` times as much of the show, within the zoom's limits, from the same first second.
        [[nodiscard]] View zoomed(View view, f32 factor);
        /// How many lanes to show for `shots`: one free below the lowest used, and no fewer than `least`.
        [[nodiscard]] usize lanes_for(std::span<const TimelineShot> shots, usize least);
    } // namespace timeline

    /// Where the player asked a shot to go: a new one or one moved.
    struct TimelinePlace
    {
        usize shot = 0; ///< The shot moved; unused for a new one
        f32 seconds = 0;
        i32 lane = 0;
    };

    class Timeline : public Widget
    {
    public:
        Timeline(std::string name, const SequencerStyle* style);

        std::vector<TimelineShot> shots;
        std::optional<usize> picked;
        f32 marker = 0;        ///< Seconds into the show
        std::vector<f32> wave; ///< The music's peaks, 0 to 1
        f32 wave_step = 0.05f; ///< Seconds to each peak
        bool show_wave = true;
        timeline::View view;

        [[nodiscard]] std::optional<TimelinePlace> take_add()
        {
            return std::exchange(add_, std::nullopt);
        }
        [[nodiscard]] std::optional<TimelinePlace> take_move()
        {
            return std::exchange(move_, std::nullopt);
        }
        [[nodiscard]] std::optional<f32> take_seek()
        {
            return std::exchange(seek_, std::nullopt);
        }
        /// True once for each Delete pressed while a shot was picked.
        [[nodiscard]] bool take_remove()
        {
            return std::exchange(remove_, false);
        }
        /// True once each time the player picked a shot, or nothing, by pressing.
        [[nodiscard]] bool take_pick_change()
        {
            return std::exchange(pick_changed_, false);
        }
        /// The lanes' rectangle, under the ruler.
        [[nodiscard]] Rect lanes() const;

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool takes_focus() const override
        {
            return true;
        }
        void on_press(Point p) override;
        void on_drag(Point p) override;
        void on_release(Point p, bool inside) override;
        bool on_wheel(Point notches) override;
        bool on_key(const KeyPress& key) override;
        void draw(DrawContext& context) const override;

    private:
        /// The bar of shot `i`, where it is being dragged to when it is.
        [[nodiscard]] Rect bar(usize i) const;

        const SequencerStyle& style_;
        std::optional<TimelinePlace> add_;
        std::optional<TimelinePlace> move_;
        std::optional<f32> seek_;
        bool remove_ = false;
        bool pick_changed_ = false;
        bool seeking_ = false;
        std::optional<TimelinePlace> dragging_; ///< Where the picked bar is being dragged to
        f32 grab_ = 0;                          ///< Seconds from the bar's start to where it was pressed
    };

    class SequencerWindow : public widgets::Window
    {
    public:
        enum class Command : u8
        {
            Play,
            Pause,
            Stop,
        };

        /// `held` is what build_mixmaster_window gave for the sequencer.
        SequencerWindow(std::string name, const SequencerStyle* style, std::unique_ptr<Widget> held, std::u16string title);

        [[nodiscard]] Timeline& timeline()
        {
            return *timeline_;
        }
        /// What the player asked of the show since the last call.
        [[nodiscard]] std::optional<Command> take_command();
        void set_playing(bool playing);

        void update(const UpdateContext& context) override;

    private:
        SequencerStyle style_;
        Timeline* timeline_ = nullptr;
        widgets::Button* play_ = nullptr;
        widgets::Button* pause_ = nullptr;
        widgets::Button* stop_ = nullptr;
        widgets::Button* zoom_in_ = nullptr;
        widgets::Button* zoom_out_ = nullptr;
        widgets::Button* wave_ = nullptr;
    };

    /// The effects to pick from: a tab of each kind, by particles::ShotKind, with its effects' names.
    class EffectPalette : public widgets::Window
    {
    public:
        /// `held` is what build_mixmaster_window gave for the effects; `ok` the word on the button.
        EffectPalette(std::string name, const SequencerStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::array<std::vector<std::u16string>, 3> effects, std::u16string ok);

        struct Pick
        {
            particles::ShotKind kind = particles::ShotKind::Firework;
            usize effect = 0;
        };

        /// The effect picked to go on the timeline, once.
        [[nodiscard]] std::optional<Pick> take_pick()
        {
            return std::exchange(pick_, std::nullopt);
        }

        void update(const UpdateContext& context) override;

    private:
        widgets::Tabs* tabs_ = nullptr;
        std::array<widgets::ListBox*, 3> lists_ { };
        widgets::Button* ok_ = nullptr;
        std::optional<Pick> pick_;
    };

    /// The park's displays: a list of them by name, and beside it the music the one picked plays to. Under them, a
    /// button that adds a display, one that removes the one picked, and one that opens it in the sequencer, as
    /// double clicking it does.
    class DisplaysWindow : public widgets::Window
    {
    public:
        /// `held` is what build_mixmaster_window gave for the displays.
        DisplaysWindow(std::string name, const SequencerStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::vector<std::u16string> tunes);

        enum class Command : u8
        {
            Add,
            Remove,
            Edit,
        };

        /// Lists `names`, keeping the one picked while it is still there.
        void set_displays(std::vector<std::u16string> names);
        /// Marks the music of the display picked, by its place in the tunes; none for none.
        void set_music(std::optional<usize> tune);
        [[nodiscard]] std::optional<usize> picked() const
        {
            return displays_->selected();
        }
        [[nodiscard]] std::optional<Command> take_command();
        /// The tune the player picked for the display picked, once.
        [[nodiscard]] std::optional<usize> take_music();

        void update(const UpdateContext& context) override;

    private:
        widgets::ListBox* displays_ = nullptr;
        widgets::ListBox* music_ = nullptr;
        widgets::Button* add_ = nullptr;
        widgets::Button* remove_ = nullptr;
        widgets::Button* edit_ = nullptr;
    };

} // namespace rct3::ui::screens::mixmaster
