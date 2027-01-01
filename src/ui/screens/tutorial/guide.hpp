// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window that leads the player through a tutorial, one step at a time. It is a large framed window with
// the tutorial's guide in the frame's corner circle, the tutorial's name as its title and the step's title on
// a line under the title rule. Below that is the step's text, wrapped, with Quit in the bottom-left corner and
// Continue in the bottom-right; Continue is missing on the last step. There is no close button.
//
// Each step stores how wide its page is and where on screen its window goes: the middle, or the top-right or
// bottom-right corner. The window is as tall as the step's text needs, with a floor, and goes to the step's
// place whenever a new step starts. Within a step the player may drag it; a change of size keeps its top-left
// corner, so it does not jump while the text is measured or the language changes.
//
// The text is the language's where the strings have it, under keys built from the tutorial's name and the
// step's number, else the English stored in the park. Quit and Escape only ask: the owner confirms and leaves
// the tutorial.
//
// While a step shows, the guide leads (lead()): it limits the desktop to the controls the step names, marks
// them, makes the one it names flash, and moves on by itself once the step's trigger fired as often as the
// step asks. A step waiting on a control our interface does not have yet offers Continue instead, and one
// naming a usable control we lack does not limit the desktop; such controls are logged once. A step may keep
// the window above the others, and ask the owner to put the camera back to its usual view as it starts.
//
// The page's text and its two buttons are the layout file's part "tutorial.guide" (build_tutorial_guide). The
// window's size and place follow each step's text, so they are worked out in code.
#pragma once

#include "core/types.hpp"
#include "save/model/tutorial.hpp"
#include "ui/desktop.hpp"
#include "ui/layout.hpp"
#include "ui/screens/tutorial/controls.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/window.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::tutorial
{

    /// The title and text of step `index` (from 0) of `script`, in the language where the strings have it.
    struct TutorialStepText
    {
        std::u16string title;
        std::u16string text;
    };
    [[nodiscard]] TutorialStepText tutorial_step_text(const StringTable* strings, const save::model::TutorialScript* script, usize index);

    /// The tutorial's own name, in the language where the strings have it.
    [[nodiscard]] std::u16string tutorial_title(const StringTable* strings, const save::model::TutorialScript* script);

    /// The skins and measurements of the guide window. Lengths in logical units.
    struct TutorialGuideStyle
    {
        widgets::WindowStyle window; ///< Its content inset leaves room for the step line; the content is the page
        std::string portrait;
        std::string button; ///< Skin family of Quit and Continue
        Rect button_inset;  ///< See Button::text_inset
        font::FontRole font = font::FontRole::Small;
        Color text_colour { };
        Rect step_line { 67, 46, 13, 21 }; ///< Left inset, top from the window's top, right inset, height
        f32 min_width = 282;               ///< Of the window
        f32 min_page_width = 281;          ///< A step may ask for a wider page, not a narrower one
        f32 min_page_height = 220;
        f32 text_top = 5;       ///< From the page's top to its text
        f32 text_side = 3;      ///< Each side of the text inside the page
        f32 text_gap = 15;      ///< Between the text's last line and the buttons
        f32 screen_margin = 24; ///< From the desktop's edges, for steps that go in a corner
    };

    /// Where a step's window goes on the desktop.
    enum class TutorialGuidePlace : u8
    {
        Centre,
        TopRight,
        BottomRight,
    };

    /// The place a step stores as a number; numbers without a meaning go in the middle.
    [[nodiscard]] TutorialGuidePlace tutorial_guide_place(i32 stored);

    /// Sizes of the window for one step: the page holds the text and the buttons.
    struct TutorialGuideSize
    {
        Point page;
        Point window;
    };
    /// For a step that asks for a page `stored_width` wide (0 or less when it does not say) whose text is
    /// `text_height` tall when wrapped at the page's text width, over buttons `buttons_height` tall.
    [[nodiscard]] TutorialGuideSize tutorial_guide_size(const TutorialGuideStyle* style, f32 stored_width, f32 text_height, f32 buttons_height);
    /// Where the text of a page `page_width` wide wraps.
    [[nodiscard]] f32 tutorial_guide_text_width(const TutorialGuideStyle* style, f32 page_width);

    /// A window of `size` at `place` on the desktop.
    [[nodiscard]] Placement tutorial_guide_placement(const TutorialGuideStyle* style, TutorialGuidePlace place, Point size);

    inline constexpr std::string_view kTutorialGuidePart = "tutorial.guide";

    /// The layout's tutorial guide part as widgets, for TutorialGuide; an error when it cannot be built or lacks
    /// a widget the window finds by name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_tutorial_guide(const InterfaceLayout* layout, const Palette* palette);

    class TutorialGuide : public widgets::Window
    {
    public:
        /// Shows step one of `script`.
        TutorialGuide(std::string name, const TutorialGuideStyle* style, std::unique_ptr<Widget> held, const StringTable* strings, save::model::TutorialScript script);

        [[nodiscard]] usize step() const
        {
            return step_;
        }
        [[nodiscard]] usize steps() const
        {
            return script_.steps.size();
        }
        [[nodiscard]] const save::model::TutorialScript& script() const
        {
            return script_;
        }
        [[nodiscard]] widgets::Label& step_line() const
        {
            return *step_line_;
        }
        [[nodiscard]] widgets::Label& text() const
        {
            return *text_;
        }
        [[nodiscard]] widgets::Button& continue_button() const
        {
            return *continue_;
        }
        [[nodiscard]] widgets::Button& quit_button() const
        {
            return *quit_;
        }

        /// True once each time the player asks to leave.
        [[nodiscard]] bool take_quit();

        /// True once as a step starts that puts the camera back to its usual view.
        [[nodiscard]] bool take_normal_camera();

        /// Each frame after the desktop's update: moves on when the step's trigger fired often enough, then
        /// sets on the desktop's widgets what the step leaves usable, marks and flashes, and the desktop's limit.
        /// `placed` counts what the player has built so far, objects and track pieces, for a step that waits for
        /// anything placed or marks where to build.
        void lead(Desktop* desktop, usize placed);

        void update(const UpdateContext& context) override;

    private:
        // A trigger of the step shown, with what it watches.
        struct Watched
        {
            save::model::TutorialTriggerKind kind = save::model::TutorialTriggerKind::Unknown;
            std::string_view key;             ///< Of the widget it watches; empty for anything placed
            std::vector<const Widget*> shown; ///< The widgets the key names that were shown last frame
        };

        void show(usize index);
        void fit(f32 text_height, bool measured);

        TutorialGuideStyle style_;
        const StringTable& strings_;
        save::model::TutorialScript script_;
        widgets::Label* step_line_ = nullptr;
        widgets::Label* text_ = nullptr;
        widgets::Button* continue_ = nullptr;
        widgets::Button* quit_ = nullptr;
        usize step_ = 0;
        std::vector<Watched> watched_; // Empty when the step waits for Continue
        u32 fired_ = 0;
        usize placed_seen_ = 0;
        bool starting_ = true; // The step's first lead() is still to come
        bool normal_camera_out_ = false;
        Point size_;                                            // Of the window as last fitted
        bool to_place_ = false;                                 // A new step goes to its place once its text has been measured
        TutorialGuidePlace place_ = TutorialGuidePlace::Centre; // The step's, unless that hid what it leaves usable
        bool quit_out_ = false;
    };

} // namespace rct3::ui::screens::tutorial
