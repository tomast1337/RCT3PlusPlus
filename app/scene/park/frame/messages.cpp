// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/messages.hpp"

#include "career/career_file.hpp"
#include "config/game/saves.hpp"
#include "core/hash.hpp"
#include "core/maybe.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "ovl/overlay.hpp"
#include "park/animal_walk.hpp"
#include "park/chain_lifts.hpp"
#include "park/daylight.hpp"
#include "park/edge_walls.hpp"
#include "park/enclosures.hpp"
#include "park/item_category.hpp"
#include "park/object/models.hpp"
#include "park/object/pick.hpp"
#include "park/object/placement.hpp"
#include "park/person/motions.hpp"
#include "park/ride/placement.hpp"
#include "park/sky/look.hpp"
#include "park/tile_shaping.hpp"
#include "parkfile/park_file.hpp"
#include "parkfile/saved_park.hpp"
#include "profiling/profiler.hpp"
#include "save/model/park.hpp"
#include "save/model/people.hpp"
#include "save/model/rides.hpp"
#include "save/model/world.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/camera_controls.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/deleting.hpp"
#include "scene/park/footpaths.hpp"
#include "scene/park/frame/steps.hpp"
#include "scene/park/ground.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/management.hpp"
#include "scene/park/map_view.hpp"
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/park/water.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/laying.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/animals.hpp"
#include "simulation/awards.hpp"
#include "simulation/boat.hpp"
#include "simulation/challenges.hpp"
#include "simulation/components.hpp"
#include "simulation/enjoyment.hpp"
#include "simulation/fence_wear.hpp"
#include "simulation/fireworks.hpp"
#include "simulation/galleries.hpp"
#include "simulation/guests.hpp"
#include "simulation/holding.hpp"
#include "simulation/import_park.hpp"
#include "simulation/opinion.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/parties.hpp"
#include "simulation/rides.hpp"
#include "simulation/staff/care.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/stalls.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/animal_names.hpp"
#include "ui/extra_skins.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/screens/build/delete_area.hpp"
#include "ui/screens/build/pools.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/park_view/ride_camera.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/string_format.hpp"
#include "ui/thought_text.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/question_box.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr f32 kFocusZoomOut = 2;  ///< A message's camera looks from this many times the round view's distance (ours)
        constexpr f32 kFocusClosest = 20; ///< But no closer, so a small stall shows with what is round it (ours)

    } // namespace

    void follow_message_drawer(ParkScene* scene, ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (auto messages = desktop.root().find_as<ui::screens::park_view::MessageDrawer>(kMessagesName))
        {
            // shortcut: only rides and stalls can be gone to, not people or path items; add them when a message names one.
            // Saved parks keep messages without their subject's name, so it is filled in from the attraction.
            ui::screens::park_view::name_subjects(scene->park.messages, scene->rides.rides, scene->rides.stalls, *assets->strings);
            std::vector<ui::screens::park_view::DrawerMessage> shown = ui::screens::park_view::drawer_messages(scene->park.messages, *assets->strings, messages->style());
            // A message about an attraction shows the attraction's own icon, the one it has in the build lists, and
            // the camera when it has none.
            const auto items = loaded_items(&scene->build);
            for (usize i = 0; i < shown.size(); ++i)
            {
                // An invention shows the item's icon and leads to it in its build list.
                if (const auto& b = scene->park.messages.list[i].build_item; b && *b < items.size())
                {
                    if (!items[*b].icon.empty())
                        shown[i].icon = items[*b].icon;
                    shown[i].clickable = true;
                    continue;
                }
                // A display's shows the fireworks, while they last.
                if (scene->park.messages.list[i].text_key == kDisplayMessage)
                {
                    shown[i].icon = "Firework_Icon";
                    shown[i].clickable = !scene->fireworks.playing.empty();
                    continue;
                }
                const auto& subject = scene->park.messages.list[i].subject;
                const auto ref = subject ? attraction_with(scene, *subject) : std::nullopt;
                if (!ref)
                    continue;
                std::string overlay = ref->kind == rct3::park::AttractionRef::Kind::Stall ? scene->rides.stalls[ref->index].base.overlay_path : scene->rides.rides[ref->index].base.overlay_path;
                std::ranges::replace(overlay, '\\', '/');
                const auto item = std::ranges::find_if(items, [&](const rct3::park::BuildItem& it) { return !it.icon.empty() && strings::equals_ignoring_case(it.overlay, overlay); });
                if (item != items.end())
                    shown[i].icon = item->icon;
                shown[i].clickable = true;
            }
            messages->show(shown);
            scene->message_alert = scene->message_alert || messages->take_alert();
            const auto serial = messages->take_clicked();
            const auto message = serial ? std::ranges::find(scene->park.messages.list, *serial, &simulation::park::ParkMessage::serial) : scene->park.messages.list.end();
            // An award's icon opens the park's awards, as the game does.
            if (const auto show = message != scene->park.messages.list.end() && message->text_key == kDisplayMessage ? park_display_view(*scene, scene->camera.yaw) : std::nullopt)
                scene->camera = *show;
            else if (message != scene->park.messages.list.end() && message->award)
                open_management_window(desktop, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kAwardsTab, management_facts(scene), *assets->strings, assets->palette, info_units(*assets, *options));
            // An invention's opens its build list with it marked, from the menu item that opens that list.
            else if (const auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); message != scene->park.messages.list.end() && message->build_item && *message->build_item < items.size() && tools)
            {
                for (auto t = std::to_underlying(ui::screens::park_view::ToolItem::DeleteOne); t <= std::to_underlying(ui::screens::park_view::ToolItem::GuestPayments); ++t)
                {
                    const auto item = static_cast<ui::screens::park_view::ToolItem>(t);
                    if (ui::screens::build::build_list(item) == items[*message->build_item].list && open_build_list(scene->build, desktop.root(), item, tools->item(item), *tools, *assets->strings, assets->palette, ui::currency(*assets->strings, options->choice(config::game::GameOption::Currency)), message->build_item))
                        break;
                }
            }
            // One that points out a spot takes the view there.
            else if (message != scene->park.messages.list.end() && message->place)
            {
                scene->camera.target = *message->place;
                scene->camera.distance = std::min(scene->camera.distance, kFocusClosest * kFocusZoomOut);
                scene->camera = rct3::park::on_ground(scene->camera, scene->grid);
            }
            // An attraction's takes the view to it and opens the info panel on it.
            else if (const auto ref = message != scene->park.messages.list.end() && message->subject ? attraction_with(scene, *message->subject) : std::nullopt; ref && info)
            {
                // At the tab the message names; one the attraction lacks opens its view.
                open_info(*scene, *info, *ref, *assets, *options, ui::screens::info::message_tab(message->panel.value_or(-1)));
                // The middle of the whole attraction, the same on every click, as in the game.
                const glm::vec3 at = scene->view_camera.target;
                // Close enough to make it out, never further out than the player was.
                scene->camera.target = { at.x, scene->camera.target.y, at.z };
                scene->camera.distance = std::min(scene->camera.distance, std::max(scene->view_camera.distance * kFocusZoomOut, kFocusClosest));
                scene->camera = rct3::park::on_ground(scene->camera, scene->grid);
                // It shows in the middle of what the drawer leaves of the screen, not behind the drawer: the view
                // slides on along the ground until it does, found by the secant method from no slide.
                const ui::Rect screen = desktop.root().rect();
                const f32 want = (messages->rect().y1 + screen.y1) / 2;
                const auto off = [&](f32 slide) {
                    const glm::vec4 clip = rct3::park::view_projection(rct3::park::panned(scene->camera, 0, slide), screen.width() / screen.height()) * glm::vec4(at, 1.0f);
                    return clip.w > 0 ? (1 - clip.y / clip.w) / 2 * screen.height() - want : 0.0f;
                };
                f32 before = 0;
                f32 slide = 1;
                for (i32 i = 0; i < 4 && screen.height() > 0; ++i)
                {
                    const f32 a = off(before);
                    const f32 b = off(slide);
                    if (std::abs(b - a) < 1e-3f)
                        break;
                    before = std::exchange(slide, slide - b * (slide - before) / (b - a));
                }
                scene->camera = rct3::park::on_ground(rct3::park::panned(scene->camera, 0, slide), scene->grid);
            }
        }
    }

} // namespace rct3::scene::park::frame
