// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/map/window.hpp"

#include "core/maybe.hpp"
#include "core/types.hpp"
#include "ui/shape.hpp"

#include <cstdint>
#include <format>
#include <utility>

namespace rct3::ui::screens::map
{

    /// A legend row: a swatch and a name; a click shows or hides its layer.
    class MapLegendRow : public Widget
    {
    public:
        MapLegendRow(std::string name, const MapPanelStyle* style)
            : Widget(std::move(name))
            , style_(*style)
        {
        }

        bool shown = true;
        Color colour { };
        bool round = false;
        i32 changes = 0;

        [[nodiscard]] bool takes_pointer() const override
        {
            return true;
        }
        [[nodiscard]] bool clicks() const override
        {
            return true;
        }
        void on_release(Point, bool inside) override
        {
            if (!inside)
                return;
            shown = !shown;
            ++changes;
        }

        void draw(DrawContext& context) const override
        {
            const Rect r = rect();
            if (hovered())
            {
                Shape back;
                back.rect = r;
                back.corners = round_corners(r.height() / 2);
                back.top = style_.hover;
                back.bottom = style_.hover;
                context.list.shape(&back);
            }
            // The swatch: filled when the layer shows, only its outline when it does not.
            const f32 s = style_.swatch;
            const f32 top = r.y0 + (r.height() - s) / 2;
            Shape swatch;
            swatch.rect = { r.x0 + style_.swatch_gap / 2, top, r.x0 + style_.swatch_gap / 2 + s, top + s };
            swatch.corners = round_corners(round ? s / 2 : s / 4);
            const Color fill = shown ? Color { colour.r, colour.g, colour.b, 255 } : Color { 0, 0, 0, 0 };
            swatch.top = fill;
            swatch.bottom = fill;
            swatch.outline = shown ? style_.swatch_line : Color { colour.r, colour.g, colour.b, 255 };
            swatch.outline_width = shown ? 1.0f : 2.0f;
            context.list.shape(&swatch);
        }

    private:
        const MapPanelStyle& style_;
    };

    std::expected<std::unique_ptr<Widget>, std::string> build_map_window(const InterfaceLayout* layout)
    {
        ValueTable values;
        values.add_list(std::string(kMapLegendRows), { "text", "starts_group" });
        const BuildContext context { .values = &values };
        auto held = build_part(layout, kMapWindowPart, &context);
        if (!held)
            return held;
        if ((*held)->placement.offsets.width() <= 0 || (*held)->placement.offsets.height() <= 0)
            return std::unexpected(std::format("{} needs a size", kMapWindowPart));
        const auto map = (*held)->find("map");
        if (!map || map->placement.anchors.x1 != 1 || map->placement.offsets.x1 >= 0)
            return std::unexpected(std::format("{} needs a widget named map, its right edge in from the window's for the legend", kMapWindowPart));
        auto* legend = dynamic_cast<widgets::Rows*>(core::as_pointer((*held)->find("legend")));
        if (legend == nullptr)
            return std::unexpected(std::format("{} needs a group named legend with rows bound to {}", kMapWindowPart, kMapLegendRows));
        const bool named = dynamic_cast<const widgets::Label*>(core::as_pointer(legend->add_row("row").find("text"))) != nullptr;
        legend->clear_rows();
        if (!named)
            return std::unexpected(std::format("{}/legend: each row needs a label named text", kMapWindowPart));
        return held;
    }

    MapPanel::MapPanel(std::string name, const MapPanelStyle* style, std::unique_ptr<Widget> held, std::u16string window_title, std::vector<MapLegendEntry> entries)
        : widgets::Window(std::move(name), style->window, held->placement.offsets.width() + style->window.content_inset.x0 + style->window.content_inset.x1, held->placement.offsets.height() + style->window.content_inset.y0 + style->window.content_inset.y1)
        , style_(*style)
    {
        title = std::move(window_title);
        resizable = true;
        min_size = style->min_size;

        // The part says where the map goes; the map itself draws the park, so it is made here in that widget's stead.
        Widget& body = content();
        while (!held->children().empty())
            body.adopt(held->remove(held->children().front().get()));
        const Placement place = body.find("map")->placement;
        (void)body.remove(core::as_pointer(body.find("map")));
        canvas_ = &body.add<MapCanvas>("map", style->canvas);
        canvas_->placement = place;

        legend_ = core::as_pointer(body.find_as<widgets::Rows>("legend"));
        legend_->make = [this](std::string row) { return std::make_unique<MapLegendRow>(std::move(row), &style_); };
        for (usize i = 0; i < entries.size(); ++i)
        {
            auto& row = static_cast<MapLegendRow&>(legend_->add_row(entries[i].name.empty() ? std::format("layer{}", i) : entries[i].name));
            row.shown = entries[i].shown;
            row.colour = entries[i].colour;
            row.round = entries[i].round;
            legend_->values(i).texts[0] = std::move(entries[i].text);
            legend_->values(i).numbers[1] = entries[i].starts_group ? 1.0f : 0.0f;
            rows_.push_back(&row);
            labels_.push_back(core::as_pointer(row.find_as<widgets::Label>("text")));
        }
        legend_->place(); // Now that the rows know which start a group
    }

    bool MapPanel::shown(usize index) const
    {
        return index < rows_.size() && rows_[index]->shown;
    }

    bool MapPanel::take_change()
    {
        bool changed = false;
        for (MapLegendRow* row : rows_)
        {
            changed = changed || row->changes != 0;
            row->changes = 0;
        }
        return changed;
    }

    void MapPanel::update(const UpdateContext& context)
    {
        widgets::Window::update(context);
        for (usize i = 0; i < rows_.size(); ++i)
            labels_[i]->style.colour = rows_[i]->shown ? style_.text : style_.text_off;
    }

} // namespace rct3::ui::screens::map
