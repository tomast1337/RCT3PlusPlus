// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/park_view/messages.hpp"

#include "core/types.hpp"
#include "save/model/rides.hpp"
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
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/challenges.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/ascii.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/park_view/tool_menus.hpp"
#include "ui/screens/park_view/tool_row.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        constexpr f32 kFocusZoomOut = 2;  ///< A message's camera looks from this many times the round view's distance (ours)
        constexpr f32 kFocusClosest = 20; ///< But no closer, so a small stall shows with what is round it (ours)

    } // namespace

    std::optional<rct3::park::AttractionRef> attraction_with(const save::model::RideModel* rides, u64 id)
    {
        using Kind = rct3::park::AttractionRef::Kind;
        if (const auto ride = std::ranges::find(rides->rides, id, [](const save::model::Ride& r) { return r.base.id; }); ride != rides->rides.end())
            return rct3::park::AttractionRef { Kind::Ride, static_cast<usize>(ride - rides->rides.begin()) };
        if (const auto stall = std::ranges::find(rides->stalls, id, [](const save::model::Stall& s) { return s.base.id; }); stall != rides->stalls.end())
            return rct3::park::AttractionRef { Kind::Stall, static_cast<usize>(stall - rides->stalls.begin()) };
        return std::nullopt;
    }

    void follow_message_drawer(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options, std::optional<ui::screens::info::InfoPanel&> info)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (auto messages = desktop.root().find_as<ui::screens::park_view::MessageDrawer>(kMessagesName))
        {
            const auto items = loaded_items(&scene->build);
            // The list changes only as messages come and go, attractions are built or removed, the items are read or a
            // display starts or ends; the language cannot change in a park.
            const auto made_from = std::tuple { scene->park.messages.list.size(), scene->park.messages.last_serial, scene->rides.rides.size(), scene->rides.stalls.size(), items.size(), scene->fireworks.playing.empty() };
            if (made_from != scene->drawer_made_from)
            {
                scene->drawer_made_from = made_from;
                // shortcut: only rides and stalls can be gone to, not people or path items; add them when a message names one.
                // Saved parks keep messages without their subject's name, so it is filled in from the attraction.
                ui::screens::park_view::name_subjects(&scene->park.messages, scene->rides.rides, scene->rides.stalls, &*assets->strings);
                std::vector<ui::screens::park_view::DrawerMessage> shown = ui::screens::park_view::drawer_messages(&scene->park.messages, &*assets->strings, &messages->style());
                // A message about an attraction shows the attraction's own icon, the one it has in the build lists, and
                // the camera when it has none.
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
                    const auto ref = subject ? attraction_with(&scene->rides, *subject) : std::nullopt;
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
            }
            scene->message_alert = scene->message_alert || messages->take_alert();
            const auto serial = messages->take_clicked();
            const auto message = serial ? std::ranges::find(scene->park.messages.list, *serial, &simulation::park::ParkMessage::serial) : scene->park.messages.list.end();
            // An award's icon opens the park's awards, as the game does.
            if (const auto show = message != scene->park.messages.list.end() && message->text_key == kDisplayMessage ? park_display_view(scene, scene->camera.yaw) : std::nullopt)
                scene->camera = *show;
            else if (message != scene->park.messages.list.end() && message->award)
            {
                const ui::screens::management::ManagementFacts facts = management_facts(scene);
                const ui::screens::info::InfoUnits units = info_units(assets, options);
                open_management_window(&desktop, scene->layout, ui::screens::management::ManagementTopic::ParkOperations, ui::screens::management::kAwardsTab, &facts, &*assets->strings, &assets->palette, &units);
            }
            // An invention's opens its build list with it marked, from the menu item that opens that list.
            else if (const auto tools = desktop.root().find_as<ui::screens::park_view::ToolRow>(kToolsName); message != scene->park.messages.list.end() && message->build_item && *message->build_item < items.size() && tools)
            {
                const ui::Currency currency = ui::currency(&*assets->strings, options->choice(config::game::GameOption::Currency));
                for (auto t = std::to_underlying(ui::screens::park_view::ToolItem::DeleteOne); t <= std::to_underlying(ui::screens::park_view::ToolItem::GuestPayments); ++t)
                {
                    const auto item = static_cast<ui::screens::park_view::ToolItem>(t);
                    if (ui::screens::build::build_list(item) == items[*message->build_item].list && open_build_list(&scene->build, &desktop.root(), item, &tools->item(item), &*tools, &*assets->strings, &assets->palette, scene->layout, &currency, message->build_item))
                        break;
                }
            }
            // One that points out a spot takes the view there.
            else if (message != scene->park.messages.list.end() && message->place)
            {
                scene->camera.target = *message->place;
                scene->camera.distance = std::min(scene->camera.distance, kFocusClosest * kFocusZoomOut);
                scene->camera = rct3::park::on_ground(scene->camera, &scene->grid);
            }
            // An attraction's takes the view to it and opens the info panel on it.
            else if (const auto ref = message != scene->park.messages.list.end() && message->subject ? attraction_with(&scene->rides, *message->subject) : std::nullopt; ref && info)
            {
                // At the tab the message names; one the attraction lacks opens its view.
                open_info(scene, &*info, *ref, assets, options, ui::screens::info::message_tab(message->panel.value_or(-1)));
                // The middle of the whole attraction, the same on every click, as in the game.
                const glm::vec3 at = scene->view_camera.target;
                // Close enough to make it out, never further out than the player was.
                scene->camera.target = { at.x, scene->camera.target.y, at.z };
                scene->camera.distance = std::min(scene->camera.distance, std::max(scene->view_camera.distance * kFocusZoomOut, kFocusClosest));
                scene->camera = rct3::park::on_ground(scene->camera, &scene->grid);
                // It shows in the middle of what the drawer leaves of the screen, not behind the drawer: the view
                // slides on along the ground until it does, found by the secant method from no slide.
                const ui::Rect screen = desktop.root().rect();
                const f32 want = (messages->rect().y1 + screen.y1) / 2;
                const auto off = [&](f32 slide) {
                    const auto park_camera = rct3::park::panned(scene->camera, 0, slide);
                    const glm::vec4 clip = rct3::park::view_projection(&park_camera, screen.width() / screen.height()) * glm::vec4(at, 1.0f);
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
                scene->camera = rct3::park::on_ground(rct3::park::panned(scene->camera, 0, slide), &scene->grid);
            }
        }
    }

} // namespace rct3::scene::park::frame
