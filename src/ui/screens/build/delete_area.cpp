// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/build/delete_area.hpp"

#include "core/types.hpp"
#include "ui/placement.hpp"

#include <algorithm>
#include <format>

namespace rct3::ui::screens::build
{

    std::expected<std::unique_ptr<Widget>, std::string> build_delete_area_panel(const InterfaceLayout* layout, std::string_view part, const StringTable* strings)
    {
        const BuildContext context { .strings = strings };
        auto held = build_part(layout, part, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", part));
        if (std::ranges::none_of((*held)->children(), [](const auto& child) { return dynamic_cast<const widgets::Button*>(child.get()) != nullptr; }))
            return std::unexpected(std::format("{} needs a button", part));
        return held;
    }

    DeleteAreaPanel::DeleteAreaPanel(std::string name, std::unique_ptr<Widget> held, f32 bottom)
        : Widget(std::move(name))
    {
        placement = bottom_left(0, bottom, held->placement.offsets.width(), held->placement.offsets.height());
        while (!held->children().empty())
        {
            Widget* child = held->children().front().get();
            adopt(held->remove(child));
            // The first button clears, the second deletes.
            if (auto* button = dynamic_cast<widgets::Button*>(child); button && clear_ == nullptr)
                clear_ = button;
            else if (button && delete_ == nullptr)
                delete_ = button;
        }
        set_marked(false);
    }

    void DeleteAreaPanel::set_marked(bool marked)
    {
        // A panel built straight from a tree may have no button; the layout check turns such files away.
        if (clear_)
            clear_->enabled = marked;
        if (delete_)
            delete_->enabled = marked;
    }

    void DeleteAreaPanel::update(const UpdateContext&)
    {
        if (clear_ && clear_->take_click())
            asked_ = DeleteAreaAction::Clear;
        if (delete_ && delete_->take_click())
            asked_ = DeleteAreaAction::Delete;
    }

} // namespace rct3::ui::screens::build
