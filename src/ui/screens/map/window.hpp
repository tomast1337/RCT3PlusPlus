// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park map window: the map on the left (canvas.hpp) and a legend down the right. Each legend row
// names a layer next to a swatch of its colour; clicking the row shows or hides the layer, and a hidden
// layer's row is faded with an empty swatch. The window can be moved and resized; the map takes whatever
// room the legend leaves and keeps its shape inside it.
//
// The window knows nothing of the park: the owner names the rows, reads which are on and fills the map. How
// large the window is at first and where the map lies in it is the layout file's part "map.window"
// (build_map_window); the legend's rows come from the owner, so they are placed in code.
#pragma once

#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/screens/map/canvas.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/window.hpp"

#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::map
{

    struct MapPanelStyle
    {
        widgets::WindowStyle window;
        MapCanvasStyle canvas;
        Point min_size { 460, 420 }; ///< Room for the whole legend
        f32 gap = 8;                 ///< Between the map and the legend
        f32 row_height = 20;
        f32 group_gap = 8; ///< Above a row that starts a group
        f32 swatch = 12;
        f32 swatch_gap = 8;
        font::FontRole font = font::FontRole::Small;
        Color text { };
        Color text_off { };
        Color hover { };
        Color swatch_line { };
    };

    struct MapLegendEntry
    {
        std::u16string text;
        Color colour;
        bool shown = true;
        bool starts_group = false;
        bool round = false;     ///< A round swatch, for things the map shows as dots
        std::string name = { }; ///< Its row's name: the text's string key, to find where it is made by
    };

    /// Where the legend's rows go, from the top of the legend: each row's top.
    [[nodiscard]] std::vector<f32> legend_tops(const MapPanelStyle* style, const std::vector<MapLegendEntry>* entries);

    class MapLegendRow;

    inline constexpr std::string_view kMapWindowPart = "map.window";

    /// The layout's map window part as widgets, for MapPanel; an error when it cannot be built, has no size or
    /// lacks the widget named map, which must leave room on its right for the legend.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_map_window(const InterfaceLayout* layout);

    class MapPanel : public widgets::Window
    {
    public:
        /// `held` is what build_map_window gave.
        MapPanel(std::string name, const MapPanelStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::vector<MapLegendEntry> entries);

        [[nodiscard]] MapCanvas& canvas()
        {
            return *canvas_;
        }
        /// Whether the layer of row `index` is shown.
        [[nodiscard]] bool shown(usize index) const;
        [[nodiscard]] usize size() const
        {
            return rows_.size();
        }
        /// True once for each time rows were turned on or off since the last call.
        [[nodiscard]] bool take_change();

        void update(const UpdateContext& context) override;

    private:
        MapPanelStyle style_;
        MapCanvas* canvas_ = nullptr;
        std::vector<MapLegendRow*> rows_;
        std::vector<widgets::Label*> labels_;
    };

} // namespace rct3::ui::screens::map
