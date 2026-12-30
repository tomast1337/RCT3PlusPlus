// SPDX-License-Identifier: GPL-3.0-or-later
//
// The layout inspector, for whoever edits the layout files (ui/layout.hpp): the part picked is built alone by the
// game's builder with the game's skins, in a frame of 1280 by 720 units fitted to the space its own windows leave.
// Those are developer windows (Dear ImGui), moved, sized and docked like the others: "Parts" lists every part the
// files hold, "Inspector" tells the part's widgets as a tree, and the one under the pointer and the one picked (by
// a click on it or on its line in the tree) by path, kind and rectangle, and "Layout problem" tells of a file
// turned away, over the last arrangement that built. Every widget of the part is outlined. A part is built again
// as soon as its file changes.
//
// A part shows what its file gives it: what the game fills in (rows, texts, values) stays empty, and actions
// and bound values are stood in for by ones that do nothing. A part its screen reads rather than builds as one
// tree is listed, with a note in place of the build.
//
// shortcut: it only looks. An editor works on what is kept here already, the part shown, the widget picked and
// the part's tree in the layout (InterfaceLayout::parts), and writes the tree back to its file.
#pragma once

#include "config/game/install.hpp"
#include "core/types.hpp"
#include "render/device.hpp"
#include "ui/actions.hpp"
#include "ui/desktop.hpp"
#include "ui/draw_list.hpp"
#include "ui/interface_assets.hpp"
#include "ui/keyboard.hpp"
#include "ui/layout.hpp"
#include "ui/palette.hpp"
#include "ui/values.hpp"
#include "ui/widgets/label.hpp"
#include "units/units.hpp"

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::scene
{

    struct LayoutInspector
    {
        ui::InterfaceAssets assets;
        const ui::font::FontSet* current_fonts = nullptr; ///< The set for the width of the last update
        ui::Desktop desktop;
        ui::DrawList list;

        const ui::InterfaceLayout* layout = nullptr; ///< The last one read whole; the caller's
        usize part = 0;                              ///< The one shown, in ui::layout_parts()
        /// Of the widget clicked, the names below the part's root (none for the root itself); nothing when none is.
        /// Kept so a part built again keeps its pick.
        std::optional<std::string> picked_path;
        // What the part shown names and nothing here does. On the heap: the widgets keep pointers, and the inspector moves.
        std::unique_ptr<ui::ActionTable> actions = std::make_unique<ui::ActionTable>();
        std::unique_ptr<ui::ValueTable> values = std::make_unique<ui::ValueTable>();

        std::vector<bool> builds_alone; ///< By part: whether it builds as one tree, or its screen reads it piece by piece
        std::string problem;            ///< What was wrong with the files last read, their folder left out; empty when they were taken
        std::string hovered_told;       ///< Path, kind and rectangle of the widget under the pointer, as shown
        std::string picked_told;

        // In the desktop's tree, which lives as long as the inspector.
        ui::widgets::Label* note = nullptr;  ///< In place of a part that is not built here
        ui::Widget* stage = nullptr;         ///< The frame the part is built in
        ui::Widget* built = nullptr;         ///< The part, in the stage; nullptr when it is not built here
        const ui::Widget* hovered = nullptr; ///< In `built`
        const ui::Widget* picked = nullptr;
        bool told_stale = true; ///< The texts tell of widgets since built again
        bool was_down = false;
    };

    /// Loads skins and strings as the widget demo does (widget_demo.hpp) and shows the first part of `layout`,
    /// which must outlive the inspector. `problem` as inspect_layout takes it.
    [[nodiscard]] std::expected<LayoutInspector, std::string> create_layout_inspector(render::Device* device, const config::game::GameInstall* install, const std::string* language, const std::filesystem::path* fallback_font, const ui::Palette* palette, const ui::InterfaceLayout* layout, std::string_view problem);

    /// The layout files were read again. Without a `problem`, `layout` is what they hold now: the part shown is
    /// built again from it. With one, the files were turned away and `layout` is as before: the problem is told
    /// over what was built last.
    void inspect_layout(LayoutInspector* inspector, const ui::InterfaceLayout* layout, std::string_view problem);

    /// The inspector's developer windows, between ImGui::NewFrame() and the frame's end, before the update: a
    /// part or a widget picked in them is taken there.
    void draw_layout_inspector_windows(LayoutInspector* inspector);

    /// Pixels to a unit of the inspector's desktop, so the frame fits the device's view.
    [[nodiscard]] f32 layout_inspector_scale(const render::Device* device);

    /// Lays out for the device's view and takes the pointer, given in its pixels, and the keys the developer
    /// windows left: Up, Down, Home and End move through the parts.
    void update_layout_inspector(render::Device* device, LayoutInspector* inspector, const ui::PointerState* pointer_pixels, const ui::KeyboardState* keyboard, units::Seconds elapsed);

    /// Records the inspector into the current pass.
    void draw_layout_inspector(render::Device* device, LayoutInspector* inspector);

    void destroy_layout_inspector(render::Device* device, LayoutInspector* inspector);

} // namespace rct3::scene
