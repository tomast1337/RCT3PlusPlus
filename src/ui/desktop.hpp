// SPDX-License-Identifier: GPL-3.0-or-later
//
// The root of the widget tree: lays it out for the window, routes the pointer to it and draws it. Its direct
// children are the screen's top-level widgets, usually windows; pressing on one raises it above the others,
// and the top-most one has focus.
//
// The pointer is read as a state each frame (where it is, whether the button is down), not as a stream of
// events. A widget that is pressed holds the pointer until release, so dragging works when the pointer
// leaves it, and gets a click only when released over it.
//
// Keys go to the widget with the keyboard focus, then up through its parents until one uses them; without a
// focused widget they start at the top-most window. Pressing gives the focus to the nearest widget under the
// pointer that takes it, or takes it away when none does, the 3D view included. Hiding or disabling the
// focused widget moves the focus to its nearest parent still in use. Tab and Shift+Tab that no widget uses
// move it within the window and show it with a mark (see keyboard_focus.hpp).
//
// Popups (Widget::popup), such as menus, are top-level widgets that close when a press misses them. The
// top-most one takes the keyboard focus, which goes back where it was when the popup closes.
//
// Pressing and releasing widgets that click, the pointer coming over widgets that click on hover, and closing
// popups by pressing elsewhere ask for interface sounds (interface_sound.hpp), which the owner takes with
// take_sounds().
//
// A modal top-level widget (Widget::modal), such as a question, shuts out everything below it: the pointer
// and the keys reach only it and what was put above it later, and pointer input never reaches the 3D view
// while it is shown. The rest is drawn under a shade.
//
// A limit (Desktop::limit), set while a tutorial step leads the player, shuts out every widget whose guidance
// does not leave it usable, with what it holds: a press there does nothing, and a press on the park view too
// unless the limit lets it through. Top-level widgets beyond limits, modal ones and popups stay usable, as does
// a window's own frame, so it can still be dragged. Keys reach only usable widgets. A press already held goes
// on as before, and the wheel is never limited, so the camera stays free. While limited, what is shut is drawn
// darker where it draws, the park never, what is usable over a light that rings round buttons, and a flashing
// widget pulses with a light that grows and shrinks.
#pragma once

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/interface_sound.hpp"
#include "ui/keyboard.hpp"
#include "ui/keyboard_focus.hpp"
#include "ui/tooltip.hpp"
#include "ui/widget.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::ui
{

    struct PointerState
    {
        Point position;      ///< Logical units
        bool down = false;   ///< The primary button
        bool present = true; ///< False when something else, such as a developer tool, has the pointer
        Point wheel { };     ///< Wheel notches turned since the last update; see Widget::on_wheel
    };

    class Desktop
    {
    public:
        [[nodiscard]] Widget& root()
        {
            return *root_;
        }
        [[nodiscard]] const Widget& root() const
        {
            return *root_;
        }

        /// Places the whole tree in `view`, the window in logical units. Call when the view changes or the
        /// tree was edited from outside; update() lays out again after its own changes.
        void layout(const Rect& view);

        /// Routes the pointer, runs every widget's update, detaches widgets that asked to close and lays the
        /// tree out again. Returns whether the pointer is over the interface; when false it belongs to the 3D
        /// view. The context's time drives tooltips and anything else that waits.
        bool update(const PointerState& pointer, const UpdateContext& context = { });
        /// The same, with the keys pressed since the last update, routed after the pointer.
        bool update(const PointerState& pointer, const KeyboardState& keyboard, const UpdateContext& context = { });

        /// The widget keys go to first; nothing when keys start at the top-most window, or when the focused
        /// widget was taken out of the tree since the last update.
        [[nodiscard]] std::optional<Widget&> keyboard_focus() const;
        /// Gives `w` the keyboard focus, or takes it away with nullptr. `show` draws the mark around it.
        void set_keyboard_focus(Widget* w, bool show = false)
        {
            focus_ = w;
            focus_shown_ = show && w != nullptr;
        }
        /// Whether the mark around the focused widget is drawn.
        [[nodiscard]] bool keyboard_focus_shown() const
        {
            return focus_shown_ && focus_ != nullptr;
        }
        FocusMarkStyle focus_mark_style;

        /// Text a widget copied or cut since the last call, for the platform to put on the system clipboard.
        [[nodiscard]] std::optional<std::u16string> take_clipboard()
        {
            return std::exchange(clipboard_, std::nullopt);
        }

        /// The pointer's look as of the last update: what the widget holding the pointer asks for, else the one
        /// under it ("not allowed" over a disabled widget that would act), else the arrow over what a modal
        /// widget shuts out. Nothing when the pointer belongs to the 3D view or is not present.
        [[nodiscard]] std::optional<CursorKind> cursor() const
        {
            return cursor_;
        }

        /// The sounds asked for since the last call, in order.
        [[nodiscard]] std::vector<InterfaceSound> take_sounds()
        {
            return std::exchange(sounds_, { });
        }

        /// Draws the tree, then the tooltip over everything.
        void draw(DrawContext& context) const;

        TooltipStyle tooltip_style;
        Color modal_shade = hex("#00000060"); ///< Over what a modal widget shuts out
        [[nodiscard]] const Tooltip& tooltip() const
        {
            return tooltip_;
        }

        /// What a tutorial step leaves the player while it leads (see the header).
        struct Limit
        {
            bool park_view = false; ///< Presses on the park get through
        };
        std::optional<Limit> limit;
        Color limit_shade = hex("#00000066");  ///< What a limit shuts takes it where it draws
        Color usable_light = hex("#ffffff66"); ///< Under what a limit leaves usable
        Color flash_light = hex("#ffffffa0");  ///< Round a flashing widget, at its brightest

        /// The widget a new press went to at the last update; nothing when there was none or it was shut out.
        [[nodiscard]] std::optional<Widget&> pressed_now() const;

        /// The widget under `p` that takes the pointer, if any. Below a modal widget, nothing does.
        [[nodiscard]] std::optional<Widget&> hit(Point p) const;
        /// The deepest visible widget under `p`, whether it takes the pointer or not; the root when nothing
        /// else is there.
        [[nodiscard]] std::optional<Widget&> deepest(Point p) const;

    private:
        void follow_popups();
        /// The index of the top-most modal top-level widget shown; input reaches it and those above.
        [[nodiscard]] std::optional<usize> top_modal() const;
        /// Takes the keyboard focus from a widget a modal one shuts out.
        void drop_shut_out_focus();
        [[nodiscard]] std::optional<CursorKind> pointer_cursor(const PointerState& pointer, const Widget* under) const;

        // The small ones first, packed after the public colours.
        bool focus_shown_ = false;
        bool was_down_ = false;
        bool shut_out_ = false; // The press held is one the limit shut out
        std::optional<CursorKind> cursor_;
        Rect view_;
        std::unique_ptr<Widget> root_ = std::make_unique<Widget>("desktop"); // On the heap so moving keeps parent links
        Widget* held_ = nullptr;
        const Widget* last_under_ = nullptr; // Under the pointer at the last update with nothing held
        Widget* focus_ = nullptr;
        Widget* before_popup_ = nullptr; // The focus before a popup took it; checked before use
        Widget* pressed_now_ = nullptr;  // Checked before use
        std::optional<std::u16string> clipboard_;
        std::vector<InterfaceSound> sounds_;
        units::Seconds clock_ { }; // Drives the flash
        Tooltip tooltip_;
    };

} // namespace rct3::ui
