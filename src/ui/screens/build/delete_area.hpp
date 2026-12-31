// SPDX-License-Identifier: GPL-3.0-or-later
//
// The small panel shown while the area delete tool is out, over the tool row: a button that clears the tiles
// marked so far and one that deletes what stands on them. The owner takes what was asked with take_action().
// The structure tools use it too, with their own pictures and help: picking out a structure (clear the marks,
// save them, move or copy what stands on them), and placing one (a lone turn button).
//
// What each of the three holds is a part of the layout files (build_delete_area_panel): the panel's size, its
// back and its buttons, which ask in turn, as many as there are, to clear, delete, move and copy.
#pragma once

#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/string_table.hpp"
#include "ui/widgets/button.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::ui::screens::build
{

    inline constexpr std::string_view kDeleteAreaPart = "build.delete_area";
    inline constexpr std::string_view kStructureGrabPart = "build.structure_grab";
    inline constexpr std::string_view kStructurePlacePart = "build.structure_place";

    /// The layout's `part`, one of the three above, built: an error when it has no size or holds no button.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_delete_area_panel(const InterfaceLayout* layout, std::string_view part, const StringTable* strings);

    enum class DeleteAreaAction : u8
    {
        Clear,
        Delete,
        Move,
        Copy,
    };

    class DeleteAreaPanel : public Widget
    {
    public:
        /// `held` is what build_delete_area_panel gave. `bottom`: of its bottom edge, up from the screen's.
        DeleteAreaPanel(std::string name, std::unique_ptr<Widget> held, f32 bottom);

        /// What a button asked for since the last call.
        [[nodiscard]] std::optional<DeleteAreaAction> take_action()
        {
            return std::exchange(asked_, std::nullopt);
        }
        /// Whether there are tiles marked to clear and delete; the buttons grey out without.
        void set_marked(bool marked);

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        void update(const UpdateContext& context) override;

    private:
        std::array<widgets::Button*, 4> buttons_ { }; ///< In the order of DeleteAreaAction
        std::optional<DeleteAreaAction> asked_;
    };

} // namespace rct3::ui::screens::build
