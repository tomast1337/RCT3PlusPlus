// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/actions.hpp"

#include "scene/enclosure_tools.hpp"
#include "scene/land_tools.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/setup.hpp"
#include "scene/pool_tools.hpp"
#include "scene/ride_placing.hpp"
#include "scene/structure_tools.hpp"
#include "scene/track/building.hpp"
#include "ui/screens/park_view/tool_row.hpp"

namespace rct3::scene::park
{

    void add_park_actions(ui::ActionTable* table)
    {
        table->add("park.leave", [](ui::ActionCall* call) {
            const auto* context = static_cast<ActionContext*>(call->context);
            ask_leave(context->scene, &*context->assets->strings, &context->assets->palette);
        });
        table->add("park.toggle_map", [](ui::ActionCall* call) {
            const auto* context = static_cast<ActionContext*>(call->context);
            frame::put_tools_away(context->scene);
            frame::hide_info(context->scene);
            toggle_park_map(&context->scene->map, &*context->scene->desktop, &*context->assets->strings, &context->assets->palette);
        });
        table->add("park.toggle_paths", [](ui::ActionCall* call) {
            const auto* context = static_cast<ActionContext*>(call->context);
            ParkScene* scene = context->scene;
            if (auto tools = scene->desktop->root().find_as<ui::screens::park_view::ToolRow>(kToolsName))
                tools->close_menu();
            track::close_track_building(scene); // One tool panel at the bottom left at a time
            stop_ride_placing(scene);
            stop_land_tools(scene);
            stop_deleting(scene);
            stop_structure_tools(scene);
            stop_pooling(scene);
            stop_enclosing(scene);
            toggle_footpath_panel(context->device, scene, context->assets, context->options);
        });
    }

} // namespace rct3::scene::park
