// SPDX-License-Identifier: GPL-3.0-or-later
//
// rct3++ viewer: a window, the interface drawn through the render device and a Dear ImGui overlay. With
// the game installed it first plays the startup logos and the loading screen, then shows the front screen
// built from real skins, with the menu music and the buttons' clicks.
//
//   rct3pp [--renderer NAME] [--headless] [--no-vsync] [--no-intro] [--scale auto|N] [--language NAME] [--widget-demo] [--layout-inspector] [--find-game] [--no-audio] [--audio] [--park FILE] [--no-simulate] [--script FILE] [--left-out-box] [--seed N] [--frames N] [--seconds N] [--max-fps N] [--record FILE] [--record-seconds N] [--record-fps N] [--record-playback-fps N] [--profile FILE] [--write-settings] [--version] [--help]
//
//   --renderer NAME   render backend: vulkan (default), opengl, software (on the CPU) or null; kept by
//                     --write-settings
//   --headless        no window and no display needed: drawn off screen (with --renderer null, not at all), no
//                     vsync, no logos, 60 fps, and no sound unless --audio asks for it (mixed, but not played)
//   --no-vsync        present as fast as possible
//   --no-intro        skip the startup logos
//   --scale auto|N    interface scale, instead of the one in the settings file
//   --language NAME   interface language as the game names it, e.g. German or SChinese
//   --widget-demo     a window of every kind of control instead of the front screen
//   --layout-inspector  the interface's parts one at a time, each built alone from the layout files with its
//                     widgets outlined, instead of the front screen (scene/layout_inspector.hpp)
//   --find-game       the screen for choosing the game's folder first, even when it is found; without this it
//                     shows only when the game is not found, outside headless runs, scripts and --no-intro
//   --no-audio        no sound at all; kept by --write-settings
//   --audio           sound for this run, even when the settings turn it off
//   --park FILE       load this park save straight away
//   --no-simulate     show parks as saved, standing still, without running the simulation
//   --script FILE     run the JavaScript FILE, which plays the game through its pointer (scene/script_host.hpp);
//                     the game exits when it ends, with 1 when it failed
//   --script-report DIR  put the script's screenshots and log in DIR for review
//   --left-out-box    with --script, still tell in a box what an original park's save holds that is not brought
//                     over; scripts otherwise go without it, as it would stand over the park they play
//   -- ARGS...        the rest are the script's own arguments, as its args() gives them
//   --seed N          the seed of every park's random numbers, decimal or 0x hex, so a run repeats; by
//                     default each park gets a fresh one (random/entropy.hpp), shown in the log
//   --frames N        exit after N frames (smoke test)
//   --seconds N       exit after N seconds of real time
//   --max-fps N       wait between frames so no more than N are drawn a second; 0 for no limit
//   --record FILE     record a video with sound into FILE (.mp4) from when the park shows, or from the start
//                     without --park, until the game ends (video/recording.hpp)
//   --record-seconds N  stop recording after N seconds of game time, and end the game
//   --record-fps N    frames taken a second of game time (30); the game runs in step with them
//   --record-playback-fps N  frames the file shows a second (as --record-fps); fewer is slow motion, with the
//                     sound slowed along
//   --write-settings  write the settings file, with any settings given here, and exit
//   --version         the build's version (core/version.hpp)
//   --help            this text, the user's data folder (config/user_data.hpp), the settings
//                     (config/settings.hpp) and the environment variables read (config/environment.hpp)
#include "audio/ride_sounds.hpp"
#include "config/environment.hpp"
#include "config/game/install.hpp"
#include "config/game/options.hpp"
#include "config/game/saves.hpp"
#include "config/settings.hpp"
#include "config/text_file.hpp"
#include "config/user_data.hpp"
#include "core/types.hpp"
#include "core/version.hpp"
#include "discord/ipc.hpp"
#include "discord/presence.hpp"
#include "image/png_encoder.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "logging/crash.hpp"
#include "logging/log.hpp"
#include "math/hex_colour.hpp"
#include "platform/window.hpp"
#include "profiling/profiler.hpp"
#include "random/entropy.hpp"
#include "random/generator.hpp"
#include "render/backend.hpp"
#include "scene/find_game.hpp"
#include "scene/front_end_scene.hpp"
#include "scene/layout_inspector.hpp"
#include "scene/menu_audio.hpp"
#include "scene/park/actions.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/files_menu.hpp"
#include "scene/park/loading.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/sounds.hpp"
#include "scene/peep_designer_view.hpp"
#include "scene/script_host.hpp"
#include "scene/startup_screen.hpp"
#include "scene/ui_demo.hpp"
#include "scene/widget_demo.hpp"
#include "simulation/balloons.hpp"
#include "simulation/game_speed.hpp"
#include "simulation/guest_moods.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/parties.hpp"
#include "simulation/ratings.hpp"
#include "simulation/slide_tuning.hpp"
#include "simulation/systems.hpp"
#include "simulation/weather_cycle.hpp"
#include "strings/unicode.hpp"
#include "ui/inspect.hpp"
#include "ui/key_map.hpp"
#include "ui/language.hpp"
#include "ui/layout.hpp"
#include "ui/palette.hpp"
#include "ui/scale.hpp"
#include "ui/screens/management/pages.hpp"
#include "ui/screens/park_view/tool_row.hpp"
#include "units/units.hpp"
#include "video/recording.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <random>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

    // Command-line help, not log messages.
    void print_usage(std::FILE* out)
    {
        std::fprintf(out, "usage: rct3pp [--renderer vulkan|opengl|software|null] [--headless] [--no-vsync] [--no-intro] [--scale auto|N] [--language NAME] [--widget-demo] [--layout-inspector] [--find-game] [--no-audio] [--audio] [--park FILE] [--no-simulate] [--script FILE] [--left-out-box] [--seed N] [--frames N] [--seconds N] [--max-fps N] [--record FILE] [--record-seconds N] [--record-fps N] [--record-playback-fps N] [--profile FILE] [--write-settings] [--version] [--help] [-- SCRIPT ARGS...]\n");
    }

    void print_help(const std::optional<rct3::config::UserData>* data)
    {
        print_usage(stdout);
        std::printf("\nthe user's data (%s):\n", *data ? (*data)->root().string().c_str() : "no folder known");
        for (const auto& folder : rct3::config::user_folders_table())
            std::printf("  %-20s %.*s\n", std::format("{}/", folder.name).c_str(), static_cast<int>(folder.description.size()), folder.description.data()); // c-api
        std::printf("\nsettings (%s):\n", *data ? (*data)->file(rct3::config::UserFile::Settings).string().c_str() : "not kept");
        for (const auto& setting : rct3::config::settings_table())
            std::printf("  %-20.*s %.*s\n", static_cast<int>(setting.name.size()), setting.name.data(), static_cast<int>(setting.description.size()), setting.description.data()); // c-api
        std::printf("\nenvironment:\n");
        for (const auto& var : rct3::config::env_vars())
            std::printf("  %-20.*s %.*s\n", static_cast<int>(var.name.size()), var.name.data(), static_cast<int>(var.description.size()), var.description.data()); // c-api
    }

    // Set by SIGINT and SIGTERM, so a long run ends through the normal shutdown.
    volatile std::sig_atomic_t g_stop_requested = 0;

    extern "C" void request_stop(int) // c-api
    {
        g_stop_requested = 1;
    }

    // Any key or click the developer windows did not take skips the logos.
    bool skip_requested()
    {
        const ImGuiIO& io = ImGui::GetIO();
        const bool click = !io.WantCaptureMouse && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right));
        const bool key = !io.WantCaptureKeyboard && (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Space) || ImGui::IsKeyPressed(ImGuiKey_Enter));
        return click || key;
    }

    void draw_profiler(const rct3::render::Device* device)
    {
        const rct3::render::FrameStats stats = device->stats();
        ImGui::Text("%.1f fps", static_cast<f64>(ImGui::GetIO().Framerate));
        ImGui::Text("%s on %s: %u passes, %u draws, %llu primitives", std::string(rct3::render::backend_name(device->backend())).c_str(), std::string(device->device_name()).c_str(), stats.passes, stats.draws, static_cast<unsigned long long>(stats.primitives)); // c-api
        ImGui::Text("%llu bytes of per-frame vertex data", static_cast<unsigned long long>(stats.transient_bytes));                                                                                                                                                  // c-api
        // The graph shows the picked scope's recent frames; clicking a row picks another.
        static std::string graphed = "[Main] Frame";
        const std::vector<rct3::profiling::ScopeStats> scopes = rct3::profiling::stats();
        if (const auto it = std::ranges::find(scopes, graphed, &rct3::profiling::ScopeStats::name); it != scopes.end() && !it->history.empty())
        {
            const auto history = it->history | std::ranges::to<std::vector<f32>>();
            const std::string label = std::format("{}: {:.2f} ms, peak {:.2f}", graphed, it->last, it->period_max);
            ImGui::PlotLines("##graph", history.data(), static_cast<int>(history.size()), 0, label.c_str(), 0.0f, static_cast<float>(it->period_max * 1.2), { ImGui::GetContentRegionAvail().x, 80 }); // c-api
        }
        // Scopes as a tree: "[Thread] A/B" goes under "[Thread] A". Sibling rows sort by the picked column.
        std::vector<std::vector<usize>> children(scopes.size() + 1); // The last list holds the roots
        for (usize i = 0; i < scopes.size(); ++i)
        {
            const std::string& name = scopes[i].name;
            const usize slash = name.rfind('/');
            const auto parent = slash == std::string::npos ? scopes.end() : std::ranges::find(scopes, std::string_view(name).substr(0, slash), &rct3::profiling::ScopeStats::name);
            children[parent == scopes.end() ? scopes.size() : static_cast<usize>(parent - scopes.begin())].push_back(i);
        }
        constexpr ImGuiTableFlags kTable = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
        if (ImGui::BeginTable("scopes", 6, kTable))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("scope", ImGuiTableColumnFlags_NoHide, 3.0f);
            ImGui::TableSetupColumn("last ms");
            ImGui::TableSetupColumn("avg ms", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending);
            ImGui::TableSetupColumn("p95 ms", ImGuiTableColumnFlags_PreferSortDescending);
            ImGui::TableSetupColumn("peak ms", ImGuiTableColumnFlags_PreferSortDescending);
            ImGui::TableSetupColumn("% parent", ImGuiTableColumnFlags_PreferSortDescending);
            ImGui::TableHeadersRow();

            const ImGuiTableSortSpecs* sort = ImGui::TableGetSortSpecs();
            const i32 column = sort != nullptr && sort->SpecsCount > 0 ? sort->Specs[0].ColumnIndex : -1;
            const bool descending = column >= 0 && sort->Specs[0].SortDirection == ImGuiSortDirection_Descending;
            const auto value = [&](usize i) {
                const auto& s = scopes[i];
                switch (column)
                {
                    case 1:
                        return s.last;
                    case 2:
                        return s.average;
                    case 3:
                        return s.p95;
                    case 4:
                        return s.period_max;
                    default:
                        return s.average; // "% parent" orders siblings like the average
                }
            };
            const auto draw = [&](this const auto& self, usize i, f64 parent_ms) -> void {
                const auto& s = scopes[i];
                std::vector<usize> kids = children[i];
                if (column == 0)
                    std::ranges::sort(kids, [&](usize x, usize y) { return descending ? scopes[y].name < scopes[x].name : scopes[x].name < scopes[y].name; });
                else if (column > 0)
                    std::ranges::sort(kids, [&](usize x, usize y) { return descending ? value(y) < value(x) : value(x) < value(y); });
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_DefaultOpen;
                if (kids.empty())
                    flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
                if (s.name == graphed)
                    flags |= ImGuiTreeNodeFlags_Selected;
                const usize slash = s.name.rfind('/');
                const char* label = slash == std::string::npos ? s.name.c_str() : s.name.c_str() + slash + 1;
                const bool open = ImGui::TreeNodeEx(s.name.c_str(), flags, "%s", label);
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
                    graphed = s.name;
                for (const f64 ms : { s.last, s.average, s.p95, s.period_max })
                {
                    ImGui::TableNextColumn();
                    ImGui::Text("%.3f", ms);
                }
                ImGui::TableNextColumn();
                // Over 100%, the scope ran in only some frames (loading, say) and the averages do not compare.
                if (parent_ms > 0 && s.average <= parent_ms)
                    ImGui::Text("%.0f%%", 100 * s.average / parent_ms);
                if (open && !kids.empty())
                {
                    for (const usize k : kids)
                        self(k, s.average);
                    ImGui::TreePop();
                }
            };
            std::vector<usize> roots = children[scopes.size()];
            if (column > 0)
                std::ranges::sort(roots, [&](usize x, usize y) { return descending ? value(y) < value(x) : value(x) < value(y); });
            else if (column == 0 && descending)
                std::ranges::reverse(roots);
            for (const usize r : roots)
                draw(r, 0);
            ImGui::EndTable();
        }
    }

    // Switches for looking into the park while it runs.
    void draw_park_debug(rct3::scene::park::ParkScene* park)
    {
        ImGui::Checkbox("Wireframe", &park->wireframe);
        ImGui::Checkbox("Free camera", &park->free_camera);
        ImGui::SetItemTooltip("No tilt, zoom or map limits, and the camera leaves the ground");
        ImGui::SliderFloat("Haze", &park->haze_rate, 0.0f, 0.003f, "%.5f");
        if (ImGui::Checkbox("Show level blending", &park->tint_crossing))
        {
            park->levels = { }; // The crossing objects are built again with or without the tint
            park->since_rebuild = rct3::scene::park::kObjectRebuildInterval;
        }
        ImGui::SetItemTooltip("Objects blending between two levels of detail show the finer level blue, the coarser red");
        if (ImGui::Checkbox("Simulate guests", &park->simulate))
        {
            park->people_levels.clear(); // The still people are built again without or with the simulated ones
            park->since_people_levels = rct3::scene::park::kObjectRebuildInterval;
        }
        ImGui::SetItemTooltip("Guests walk the paths and visit shops; the park as saved is left as it was");
        ImGui::Text("Simulation tick %llu", static_cast<unsigned long long>(park->sim.tick)); // c-api
        const rct3::park::ParkCamera& c = park->camera;
        ImGui::Text("Target %.1f %.1f %.1f", static_cast<f64>(c.target.x), static_cast<f64>(c.target.y), static_cast<f64>(c.target.z));
        ImGui::Text("Yaw %.2f, pitch %.2f, distance %.1f", static_cast<f64>(c.yaw), static_cast<f64>(c.pitch), static_cast<f64>(c.distance));
    }

    // Recent log entries, coloured like the console. The ring is polled with a sequence cursor, so each frame
    // only copies what is new.
    /// An ImGui colour from hex text; see math/hex_colour.hpp.
    consteval ImVec4 im_hex(std::string_view text)
    {
        const glm::vec4 c = rct3::math::unit<glm::vec4>(rct3::math::hex(text));
        return { c.x, c.y, c.z, c.w };
    }

    void draw_log()
    {
        namespace logging = rct3::logging;
        static std::vector<logging::Entry> shown;
        static u64 cursor = 0;
        static int minimum = static_cast<int>(logging::Level::Info); // c-api
        static bool follow = true;

        for (auto& e : logging::global().entries_since(cursor))
        {
            cursor = e.sequence;
            shown.push_back(std::move(e));
        }
        constexpr usize kKeep = 2000;
        if (shown.size() > kKeep)
            shown.erase(shown.begin(), shown.begin() + static_cast<std::ptrdiff_t>(shown.size() - kKeep));

        static constexpr std::array<const char*, 5> kLevels = { "Debug", "Info", "Warning", "Error", "Critical" };
        ImGui::SetNextItemWidth(110);
        ImGui::Combo("Minimum", &minimum, kLevels.data(), static_cast<int>(kLevels.size())); // c-api
        ImGui::SameLine();
        ImGui::Checkbox("Follow", &follow);
        ImGui::SameLine();
        if (ImGui::Button("Clear"))
        {
            shown.clear();
            logging::global().clear();
        }
        ImGui::Separator();

        static constexpr std::array<ImVec4, 5> kColors = {
            im_hex("#8c8c8c"), im_hex("#66d966"), im_hex("#f2cc40"), im_hex("#f25959"), im_hex("#ff8c8c"),
        };
        ImGui::BeginChild("lines", { 0, 0 }, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
        for (const auto& e : shown)
        {
            const i32 level = static_cast<i32>(e.level);
            if (level < minimum)
                continue;
            ImGui::PushStyleColor(ImGuiCol_Text, kColors[static_cast<usize>(level)]);
            ImGui::Text("[%s]", std::string(logging::level_tag(e.level)).c_str());
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextDisabled("%s:", e.category.c_str());
            ImGui::SameLine();
            ImGui::TextUnformatted(e.message.c_str());
        }
        if (follow && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f)
            ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }

    // Looking into the interface: the widget under the pointer, kept while the pointer is off the game (or
    // Control is held), and the one a developer window points at, outlined over the game.
    struct WidgetInspector
    {
        const rct3::ui::Widget* picked = nullptr;
        const rct3::ui::Widget* outlined = nullptr;
        bool newly_picked = false; ///< The tree opens down to it
        f32 scale = 1;             ///< Framebuffer pixels per interface unit
    };
    WidgetInspector g_inspector;

    std::string widget_flags(const rct3::ui::Widget* w)
    {
        std::string flags;
        for (const auto& [on, tag] : { std::pair { !w->visible, " hidden" }, { !w->enabled, " disabled" }, { w->takes_pointer(), " pointer" }, { w->hovered(), " hovered" }, { w->pressed(), " pressed" }, { w->focused(), " focused" }, { w->modal, " modal" }, { w->popup, " popup" } })
        {
            if (on)
                flags += tag;
        }
        return flags;
    }

    std::string widget_label(const rct3::ui::Widget* w)
    {
        const rct3::ui::Rect r = rct3::ui::covered_bounds(w);
        return std::format("{} \"{}\"  {:.0f},{:.0f}  {:.0f}x{:.0f}{}", rct3::ui::type_name(w), w->name(), r.x0, r.y0, r.width(), r.height(), widget_flags(w));
    }

    void pick_widget(const rct3::ui::Desktop* desktop, const rct3::render::ScreenView* view, rct3::platform::Window::Pointer p)
    {
        WidgetInspector& in = g_inspector;
        const rct3::ui::Rect root = desktop->root().rect();
        in.scale = root.width() > 0 ? static_cast<f32>(view->size.width) / root.width() : 1;
        const f32 x = p.x - static_cast<f32>(view->x);
        const f32 y = p.y - static_cast<f32>(view->y);
        const rct3::ui::Widget* before = in.picked;
        if (!ImGui::GetIO().KeyCtrl && p.inside && x >= 0 && y >= 0 && x < static_cast<f32>(view->size.width) && y < static_cast<f32>(view->size.height))
            in.picked = rct3::core::as_pointer(rct3::ui::widget_at(&desktop->root(), { x / in.scale, y / in.scale }));
        if (!rct3::ui::in_tree(&desktop->root(), in.picked)) // Gone since: a window closed, or another screen
            in.picked = nullptr;
        in.newly_picked = in.picked != before;
        in.outlined = in.picked;
    }

    void draw_ui_inspector()
    {
        namespace ui = rct3::ui;
        WidgetInspector& in = g_inspector;
        ImGui::TextDisabled("Point at the game; hold Ctrl to keep the widget while moving here");
        if (in.picked == nullptr)
        {
            ImGui::TextUnformatted("No widget");
            return;
        }
        const std::string path = ui::widget_path(in.picked);
        ImGui::Text("Path: %s", path.empty() ? "(the desktop)" : path.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy"))
            ImGui::SetClipboardText(path.c_str());
        if (!in.picked->tooltip.empty())
            ImGui::TextWrapped("Tooltip: %s", rct3::strings::to_utf8(in.picked->tooltip).c_str());
        ImGui::Separator();
        // The desktop down to the widget; the line under the pointer is outlined instead.
        std::vector<const ui::Widget*> chain;
        for (const ui::Widget* w = in.picked; w != nullptr; w = w->parent())
            chain.insert(chain.begin(), w);
        for (usize depth = 0; depth < chain.size(); ++depth)
        {
            ImGui::Text("%*s%s", static_cast<int>(depth * 2), "", widget_label(chain[depth]).c_str()); // c-api
            if (ImGui::IsItemHovered())
                in.outlined = chain[depth];
        }
    }

    void draw_widget_node(const rct3::ui::Widget* w)
    {
        WidgetInspector& in = g_inspector;
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (w->children().empty())
            flags |= ImGuiTreeNodeFlags_Leaf;
        if (w == in.picked)
            flags |= ImGuiTreeNodeFlags_Selected;
        if (in.newly_picked && in.picked != nullptr && w != in.picked && rct3::ui::in_tree(w, in.picked))
            ImGui::SetNextItemOpen(true);
        if (!w->visible)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const bool open = ImGui::TreeNodeEx(w, flags, "%s", widget_label(w).c_str());
        if (!w->visible)
            ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            in.outlined = w;
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            in.picked = w;
        if (in.newly_picked && w == in.picked)
            ImGui::SetScrollHereY();
        if (!open)
            return;
        for (const auto& c : w->children())
            draw_widget_node(&*c);
        ImGui::TreePop();
    }

    // Every widget of the interface; a click picks one for the inspector.
    void draw_widget_tree(const rct3::ui::Desktop* desktop)
    {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        draw_widget_node(&desktop->root());
    }

    void draw_widget_outline(const rct3::render::ScreenView* view)
    {
        const WidgetInspector& in = g_inspector;
        if (in.outlined == nullptr)
            return;
        const ImVec2 to_ui = ImGui::GetIO().DisplayFramebufferScale;
        const f32 scale = in.scale;
        const auto corner = [&](f32 cx, f32 cy) { return ImVec2 { (static_cast<f32>(view->x) + cx * scale) / to_ui.x, (static_cast<f32>(view->y) + cy * scale) / to_ui.y }; };
        ImDrawList& draw = *ImGui::GetForegroundDrawList();
        // The nearest holder smaller than the screen; full-screen frames and the desktop would only outline the game.
        // The widget itself is outlined where it stops the pointer, so panels spanning the screen show their parts.
        const rct3::ui::Widget* holder = in.outlined->parent();
        while (holder != nullptr && holder->parent() != nullptr && holder->rect().width() >= holder->parent()->rect().width() && holder->rect().height() >= holder->parent()->rect().height())
            holder = holder->parent();
        if (holder != nullptr && holder->parent() != nullptr)
            draw.AddRect(corner(holder->rect().x0, holder->rect().y0), corner(holder->rect().x1, holder->rect().y1), IM_COL32(255, 200, 60, 160));
        const rct3::ui::Rect r = rct3::ui::covered_bounds(in.outlined);
        draw.AddRectFilled(corner(r.x0, r.y0), corner(r.x1, r.y1), IM_COL32(64, 150, 255, 40));
        draw.AddRect(corner(r.x0, r.y0), corner(r.x1, r.y1), IM_COL32(64, 150, 255, 255), 0.0f, 2.0f);
        const std::string label = std::format("{} {}", rct3::ui::type_name(in.outlined), in.outlined->name());
        const ImVec2 at = corner(r.x0, r.y0);
        const ImVec2 size = ImGui::CalcTextSize(label.c_str());
        const ImVec2 chip { at.x, at.y >= size.y + 4 ? at.y - size.y - 4 : at.y };
        draw.AddRectFilled(chip, { chip.x + size.x + 8, chip.y + size.y + 4 }, IM_COL32(20, 20, 20, 230), 3);
        draw.AddText({ chip.x + 4, chip.y + 2 }, IM_COL32(140, 200, 255, 255), label.c_str());
    }

    /// A developer window; docked where the layout puts it, or wherever the user drags it since.
    template<typename F> void developer_window(const char* title, F&& draw)
    {
        if (ImGui::Begin(title))
            draw();
        ImGui::End();
    }

    /// The dock space over the whole screen, laid out the first time (later the user's layout, kept in
    /// imgui.ini), and where the game draws: the empty node in the middle, in framebuffer pixels.
    rct3::render::ScreenView dock_developer_windows()
    {
        const ImGuiID space = ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
        const ImGuiDockNode* node = ImGui::DockBuilderGetNode(space);
        // Once a run, and only when imgui.ini kept no split of its own; windows the user floats later stay so.
        static bool checked = false;
        if (!std::exchange(checked, true) && node != nullptr && node->IsLeafNode())
        {
            // Proportions: the profiler on the left, the log below, the interface and the park on the right.
            ImGuiID middle = space;
            const ImGuiID left = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.22f, nullptr, &middle);
            const ImGuiID right = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.3f, nullptr, &middle);
            const ImGuiID bottom = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, 0.3f, nullptr, &middle);
            ImGuiID right_bottom = right;
            const ImGuiID right_top = ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.45f, nullptr, &right_bottom);
            ImGui::DockBuilderDockWindow("Profiler", left);
            ImGui::DockBuilderDockWindow("Log", bottom);
            ImGui::DockBuilderDockWindow("Interface", right_top);
            ImGui::DockBuilderDockWindow("Park", right_top);
            ImGui::DockBuilderDockWindow("Editor", right_top);
            ImGui::DockBuilderDockWindow("Debug", right_top);
            ImGui::DockBuilderDockWindow("Widgets", right_bottom);
            // The layout inspector's own (scene/layout_inspector.hpp).
            ImGui::DockBuilderDockWindow("Parts", left);
            ImGui::DockBuilderDockWindow("Inspector", right_top);
            ImGui::DockBuilderDockWindow("Layout problem", bottom);
            ImGui::DockBuilderFinish(space);
        }
        const ImVec2 to_px = ImGui::GetIO().DisplayFramebufferScale;
        const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(space);
        const ImVec2 pos = central != nullptr ? central->Pos : ImVec2 { };
        const ImVec2 size = central != nullptr ? central->Size : ImGui::GetMainViewport()->Size;
        return { static_cast<u32>(std::max(0.0f, pos.x * to_px.x)), static_cast<u32>(std::max(0.0f, pos.y * to_px.y)), { static_cast<u32>(std::max(1.0f, size.x * to_px.x)), static_cast<u32>(std::max(1.0f, size.y * to_px.y)) } };
    }

} // namespace

int main(int argc, char** argv)
{
    rct3::logging::install_crash_report();
    namespace prof = rct3::profiling;
    namespace render = rct3::render;
    namespace config = rct3::config;
    const auto log = rct3::logging::logger("app");
    const auto env = config::Environment::from_process();

    // Everything kept for the user lives in one folder.
    const auto data = config::UserData::locate(&env);
    if (!data)
        log.warning("no folder for the user's data known; set {}: settings, options and keys are not kept", config::env_name(config::EnvVar::DataFolder));
    // Each run's log is kept; a crash appends its report there.
    if (data)
    {
        const auto logs_folder = data->folder(config::UserFolder::Logs);
        if (auto opened = rct3::logging::global().open_file(&logs_folder))
        {
            rct3::logging::install_crash_report(*opened);
            log.info("log: {}", opened->string());
        }
        else
            log.warning("{}", opened.error());
    }
    log.info("rct3++ {}", rct3::core::version());
    const auto user_file = [&](config::UserFile file) { return data ? std::optional(data->file(file)) : std::nullopt; };
    // Reads one of the user's files; what cannot be read is logged, and the defaults stand in for it.
    const auto load_user_file = [&]<typename T>(config::UserFile file, T& into) {
        const auto path = user_file(file);
        if (!path)
            return;
        std::vector<config::FileProblem> problems;
        if (auto loaded = T::load(&*path, problems))
            into = std::move(*loaded);
        else
            log.warning("{}", loaded.error());
        for (const auto& problem : problems)
            log.warning("{}: {}", path->string(), problem.message);
    };

    const auto settings_file = user_file(config::UserFile::Settings);
    config::Settings settings;
    load_user_file(config::UserFile::Settings, settings);

    // Command-line options that are also settings go into `settings`, so --write-settings keeps them.
    std::optional<i32> max_frames;
    bool vsync = true;
    bool write_settings = false;
    bool widget_demo = false;
    bool layout_inspector = false;
    bool find_game_asked = false;
    bool no_intro_asked = false; ///< On the command line, not in the settings file
    bool headless = false;
    std::optional<bool> sound_this_run;
    std::optional<f64> max_seconds;
    std::optional<f64> max_fps;
    std::optional<std::filesystem::path> park_file;
    std::optional<std::filesystem::path> script_file;
    std::optional<std::filesystem::path> script_report;
    std::vector<std::string> script_args;
    bool left_out_box = false; ///< A script still gets the box telling what loading an original park left out
    std::optional<rct3::random::Seed> seed;
    bool simulate = true;                                               ///< The park starts with the simulation running
    std::optional<std::filesystem::path> profile;                       ///< Where to write the profiler's table on the way out
    std::optional<rct3::scene::ScriptHost::RecordRequest> record_asked; ///< Started once the park shows and the window has its size
    std::optional<f64> record_seconds;                                  ///< Of game time, after which the game ends
    std::optional<u32> record_fps;
    std::optional<u32> record_playback_fps;
    for (i32 i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
        {
            max_frames = std::atoi(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc)
        {
            max_seconds = std::atof(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--max-fps") == 0 && i + 1 < argc)
        {
            max_fps = std::atof(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--record") == 0 && i + 1 < argc)
        {
            record_asked.emplace().settings.path = std::filesystem::absolute(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--record-seconds") == 0 && i + 1 < argc)
        {
            record_seconds = std::atof(argv[++i]);
        }
        else if ((std::strcmp(argv[i], "--record-fps") == 0 || std::strcmp(argv[i], "--record-playback-fps") == 0) && i + 1 < argc)
        {
            const bool playback = std::strcmp(argv[i], "--record-playback-fps") == 0;
            const i32 fps = std::atoi(argv[++i]);
            if (fps < 1 || fps > static_cast<i32>(rct3::video::kMaxCaptureFps))
            {
                std::fprintf(stderr, "frame rates go from 1 to %u\n", rct3::video::kMaxCaptureFps);
                return 2;
            }
            (playback ? record_playback_fps : record_fps) = static_cast<u32>(fps);
        }
        else if (std::strcmp(argv[i], "--headless") == 0)
        {
            headless = true;
        }
        else if (std::strcmp(argv[i], "--park") == 0 && i + 1 < argc)
        {
            park_file = argv[++i];
        }
        else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc)
        {
            script_file = argv[++i];
        }
        else if (std::strcmp(argv[i], "--script-report") == 0 && i + 1 < argc)
        {
            script_report = argv[++i];
        }
        else if (std::strcmp(argv[i], "--left-out-box") == 0)
        {
            left_out_box = true;
        }
        else if (std::strcmp(argv[i], "--") == 0)
        {
            script_args.assign(argv + i + 1, argv + argc);
            break;
        }
        else if (std::strcmp(argv[i], "--no-simulate") == 0)
        {
            simulate = false;
        }
        else if (std::strcmp(argv[i], "--profile") == 0 && i + 1 < argc)
        {
            profile = argv[++i];
        }
        else if (std::strcmp(argv[i], "--audio") == 0)
        {
            sound_this_run = true;
        }
        else if (std::strcmp(argv[i], "--renderer") == 0 && i + 1 < argc)
        {
            if (!render::parse_backend(argv[++i]))
            {
                print_usage(stderr);
                return 2;
            }
            settings.set(config::Setting::Renderer, argv[i]);
        }
        else if (std::strcmp(argv[i], "--no-vsync") == 0)
        {
            vsync = false;
        }
        else if (std::strcmp(argv[i], "--no-intro") == 0)
        {
            settings.set(config::Setting::SkipIntro, "yes");
            no_intro_asked = true;
        }
        else if (std::strcmp(argv[i], "--scale") == 0 && i + 1 < argc)
        {
            const char* value = argv[++i];
            if (const auto parsed = config::parse_interface_scale(value); !parsed)
            {
                std::fprintf(stderr, "%s\n", parsed.error().c_str());
                return 2;
            }
            settings.set(config::Setting::InterfaceScale, value);
        }
        else if (std::strcmp(argv[i], "--language") == 0 && i + 1 < argc)
        {
            settings.set(config::Setting::Language, argv[++i]);
        }
        else if (std::strcmp(argv[i], "--widget-demo") == 0)
        {
            widget_demo = true;
        }
        else if (std::strcmp(argv[i], "--layout-inspector") == 0)
        {
            layout_inspector = true;
        }
        else if (std::strcmp(argv[i], "--find-game") == 0)
        {
            find_game_asked = true;
        }
        else if (std::strcmp(argv[i], "--no-audio") == 0)
        {
            settings.set(config::Setting::NoAudio, "yes");
        }
        else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
        {
            const auto parsed = rct3::random::parse_seed(argv[++i]);
            if (!parsed)
            {
                std::fprintf(stderr, "%s\n", parsed.error().c_str());
                return 2;
            }
            seed = *parsed;
        }
        else if (std::strcmp(argv[i], "--write-settings") == 0)
        {
            write_settings = true;
        }
        else if (std::strcmp(argv[i], "--version") == 0)
        {
            std::printf("rct3++ %.*s\n", static_cast<int>(rct3::core::version().size()), rct3::core::version().data()); // c-api
            return 0;
        }
        else if (std::strcmp(argv[i], "--help") == 0)
        {
            print_help(&data);
            return 0;
        }
        else
        {
            print_usage(stderr);
            return 2;
        }
    }

    if (write_settings)
    {
        if (!settings_file)
        {
            std::fprintf(stderr, "no folder for the user's data known; set %.*s\n", static_cast<int>(config::env_name(config::EnvVar::DataFolder).size()), config::env_name(config::EnvVar::DataFolder).data()); // c-api
            return 1;
        }
        if (auto saved = settings.save(&*settings_file); !saved)
        {
            std::fprintf(stderr, "%s\n", saved.error().c_str());
            return 1;
        }
        std::printf("wrote %s\n", settings_file->string().c_str());
        return 0;
    }

    if (headless)
        vsync = false;
    // Without vsync or a window to show, a headless run would otherwise keep a core busy.
    const f64 frame_limit = max_fps.value_or(headless ? 60.0 : 0.0);
    const bool sound = headless ? sound_this_run.value_or(false) : sound_this_run.value_or(!settings.flag(config::Setting::NoAudio));
    if (record_asked)
    {
        rct3::video::RecordSettings& r = record_asked->settings;
        r.fps = record_fps.value_or(r.fps);
        r.playback_fps = record_playback_fps.value_or(r.fps);
        // Slow motion keeps its sound only when asked for it.
        r.sound = r.playback_fps == r.fps || sound_this_run.value_or(false);
    }
    const bool intro = !headless && !settings.flag(config::Setting::SkipIntro);
    std::optional<f32> scale;
    if (const auto parsed = config::parse_interface_scale(settings.get(config::Setting::InterfaceScale).value_or(std::string_view { })))
        scale = *parsed;
    else
        log.warning("settings: {}", parsed.error());

    // The keys the user set for the interface's commands.
    const auto keys_file = user_file(config::UserFile::Keys);
    rct3::ui::KeyMap key_map;
    load_user_file(config::UserFile::Keys, key_map);
    // How rides are rated: the user's own model when they keep one, else the one built in.
    rct3::simulation::RatingModel ride_ratings = rct3::simulation::builtin_rating_model();
    if (const auto path = user_file(config::UserFile::RideRatings))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::simulation::parse_rating_model(**text))
                ride_ratings = std::move(*parsed);
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // How the park's wild birds live: the user's own numbers when they keep a file of them, else the built-in ones.
    rct3::simulation::BirdRates bird_rates = rct3::simulation::builtin_bird_rates();
    if (const auto path = user_file(config::UserFile::WildLife))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::simulation::parse_bird_rates(**text))
                bird_rates = *parsed;
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // How crashed trains fly and hurt people: the numbers built in, with those the user's own file sets.
    rct3::simulation::CrashTuning crash_tuning = rct3::simulation::builtin_crash_tuning();
    if (const auto path = user_file(config::UserFile::CoasterCrashes))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::simulation::parse_crash_tuning(**text, &crash_tuning))
                crash_tuning = *parsed;
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // How pool slides' cars ride: the user's own numbers where they set them, else those built in.
    if (const auto path = user_file(config::UserFile::PoolSlides))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (const auto parsed = rct3::simulation::parse_slide_tuning(**text, &rct3::simulation::slide_tuning()))
                rct3::simulation::use_slide_tuning(&*parsed);
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // The interface's colours: the user's own over the built-in ones, when they keep a file of them.
    rct3::ui::Palette palette = rct3::ui::builtin_palette();
    if (const auto path = user_file(config::UserFile::Palette))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::ui::parse_palette(**text, palette))
                palette = *parsed;
            else
                log.warning("{}: {}; the interface keeps its own colours", path->string(), parsed.error());
        }
    }
    // Where the interface's parts lie: the user's own arrangement over the built-in one, when they keep a file of it.
    rct3::ui::ActionTable interface_actions;
    rct3::scene::park::add_park_actions(&interface_actions);
    rct3::ui::InterfaceLayout layout = rct3::ui::builtin_layout();
    std::vector<std::filesystem::path> layout_folders; ///< Read over one another in this order, and watched for changes
    bool layout_from_sources = false;
#ifndef NDEBUG
    // A developer's build run in the source tree reads the built-in files there, so an edit shows without a build.
    if (std::error_code missing; std::filesystem::is_directory("assets/ui/layout", missing))
    {
        layout_folders.emplace_back("assets/ui/layout");
        layout_from_sources = true;
    }
#endif
    if (const auto folder = user_file(config::UserFile::Layout))
        layout_folders.push_back(*folder);
    const auto read_layout = [&]() -> std::expected<rct3::ui::InterfaceLayout, std::string> {
        rct3::ui::InterfaceLayout read;
        if (!layout_from_sources)
            read = rct3::ui::builtin_layout();
        for (const std::filesystem::path& folder : layout_folders)
        {
            auto over = rct3::ui::read_layout_folder(&folder, std::move(read));
            if (!over)
                return std::unexpected(over.error());
            read = std::move(*over);
        }
        if (const auto built = rct3::ui::check_layout(&read, &interface_actions); !built)
            return std::unexpected(std::format("layout: {}", built.error()));
        return read;
    };
    rct3::ui::LayoutStamp layout_seen = rct3::ui::layout_stamp(layout_folders);
    f64 layout_check_at = 0;
    std::string layout_problem; ///< What was wrong with the files last read; empty when they were taken
    if (auto read = read_layout())
        layout = std::move(*read);
    else
    {
        layout_problem = read.error();
        log.warning("{}; the interface keeps its own arrangement", read.error());
    }
    auto loading_view = rct3::ui::screens::loading_screen::build_view(&layout, &palette);
    if (!loading_view)
    {
        log.error("layout: {}", loading_view.error());
        return 1;
    }
    // How balloons float off: the user's own values over those built in, when they keep a file of them.
    rct3::simulation::BalloonTuning balloons = rct3::simulation::builtin_balloon_tuning();
    if (const auto path = user_file(config::UserFile::Balloons))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::simulation::parse_balloon_tuning(**text, &balloons))
                balloons = *parsed;
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // How guests' happiness moves and when they go home: the same, over the built-in values.
    rct3::simulation::MoodTuning moods = rct3::simulation::builtin_mood_tuning();
    if (const auto path = user_file(config::UserFile::GuestMoods))
    {
        const auto text = config::read_text_file(&*path);
        if (!text)
            log.warning("{}", text.error());
        else if (*text)
        {
            if (auto parsed = rct3::simulation::parse_mood_tuning(**text, &moods))
                moods = *parsed;
            else
                log.warning("{}: {}", path->string(), parsed.error());
        }
    }
    // The developer windows start hidden; a command shows and hides them.
    bool developer_windows = false;

    // Only the startup screens and widget demo use the game so far, so a missing install is not fatal for now.
    auto install = config::game::find_game_install(&env, settings);
    if (install)
        log.info("game install: {} (from {})", install->root().string(), install->source());
    else
        log.warning("{}", config::game::describe(&install.error()));

    const std::string_view renderer = settings.get(config::Setting::Renderer).value_or(std::string_view { });
    render::Backend backend = render::parse_backend(renderer).value_or(render::Backend::Vulkan);
    if (!render::parse_backend(renderer))
        log.warning("settings: no renderer named '{}'; using {}", renderer, render::backend_name(backend));
    // OpenGL falls back to Vulkan when its window or device cannot be made; the window goes first, as it holds
    // the OpenGL context.
    const std::string title = std::format("rct3++ {}", rct3::core::version());
    const rct3::platform::WindowConfig window_config { .title = title.c_str(), .headless = headless };
    auto window = rct3::platform::Window::open(&window_config, backend);
    std::unique_ptr<render::Device> device;
    for (;;)
    {
        std::string failure;
        if (window)
        {
            device = render::make_device(backend);
            auto ready = device->init({ .window = window->handle(), .vsync = vsync, .validation = env.flag(config::EnvVar::Validation) });
            if (ready)
                break;
            failure = std::format("{} renderer: {}", render::backend_name(backend), ready.error());
            device.reset();
            window = std::unexpected(failure); // Closes the window
        }
        else
        {
            failure = window.error();
        }
        if (backend != render::Backend::OpenGl)
        {
            log.critical("{}", failure);
            return 1;
        }
        backend = render::Backend::Vulkan;
        log.warning("{}; falling back to {}", failure, render::backend_name(backend));
        if (auto opened = rct3::platform::Window::open(&window_config, backend))
            window.emplace(std::move(*opened));
        else
            window = std::unexpected(opened.error());
    }
    // Behind everything that does not cover the window.
    constexpr render::Color kBackground = render::hex("#0d0f14");
    log.info("rendering with {} on {}", render::backend_name(backend), device->device_name());
    const std::vector<u32> sample_levels = device->sample_levels();

    auto ui_demo = rct3::scene::create_ui_demo(&*device);
    if (!ui_demo)
    {
        log.critical("ui demo: {}", ui_demo.error());
        return 1;
    }
    // With the game installed: logos, then the loading screen while the skins load, then the front screen
    // (or the widget demo) in place of the generated demo.
    enum class Phase : u8
    {
        Intro,
        Loading,
        Running,
    };
    Phase phase = Phase::Running;
    std::optional<rct3::scene::StartupScreen> startup;
    std::optional<rct3::scene::WidgetDemo> widgets;
    std::optional<rct3::scene::LayoutInspector> inspector;
    std::optional<rct3::scene::FrontEndScene> front;
    std::optional<rct3::scene::park::ParkScene> park; ///< Played over the front end, which lends it the interface
    std::optional<std::filesystem::path> park_to_load = park_file;
    rct3::scene::ParkGame park_game; ///< What that park is played as
    std::optional<i64> park_opened;  ///< Unix seconds the park shown was opened at, for Discord's elapsed time
    // The player's Discord activity, once the project has a Discord application or one is given to test with;
    // headless, only with one given.
    std::optional<rct3::discord::Presence> presence;
    if (!rct3::discord::application_id(&env).empty() && (!headless || env.get(config::EnvVar::DiscordAppId)))
        presence.emplace(rct3::discord::PresenceSetup { .application_id = std::string(rct3::discord::application_id(&env)), .paths = rct3::discord::ipc_paths(&env), .process_id = rct3::discord::process_id() });
    f64 presence_at = 0;   ///< Window time the activity is looked at next
    u64 park_log_from = 0; ///< The log's last entry before the park loading now began; 0 before ///< Asked for this frame; its loading screen shows first
    bool quit = false;
    bool screenshot = false;           ///< Asked for this frame; read from the screen as the frame ends. The player's show the park without its interface
    std::filesystem::path script_shot; ///< Where the screenshot a script asked for goes; empty for the user's folder
    // Writes a screenshot or photo to the user's folder for it, and tells the player where it went.
    const auto save_picture = [&](rct3::render::ScreenPixels pixels, config::UserFolder into, std::string_view prefix, std::string_view told) {
        if (!data)
        {
            log.warning("picture: no folder for the user's data known; set {}", config::env_name(config::EnvVar::DataFolder));
            return;
        }
        const rct3::ovl::texture::RgbaImage shot { pixels.size.width, pixels.size.height, std::move(pixels.rgba) };
        auto saved = data->make_folder(into).and_then([&](const std::filesystem::path& folder) { return rct3::image::save_numbered_png(&folder, prefix, &shot); });
        if (!saved)
        {
            log.warning("picture: {}", saved.error());
            return;
        }
        log.info("picture: {}", saved->string());
        if (park)
            rct3::simulation::park::post(&park->park.messages, { .text_key = std::string { told }, .subject_name = saved->filename().string() });
    };
    // The menus' sound starts with the first front screen and goes on through language changes. The options it
    // reads are the front end's once there is one; until then, those in the file.
    std::optional<rct3::audio::AudioEngine> audio;
    std::optional<rct3::scene::MenuAudio> menu_audio;
    std::optional<rct3::scene::park::ParkSounds> park_sounds; ///< While a park is open
    config::game::GameOptions audio_options;
    // The engine starts before the menus' sound where the startup logos have sound of their own.
    const auto create_audio = [&] {
        if (audio)
            return;
        // Headless, the mix is made but no device plays it.
        auto engine = rct3::audio::AudioEngine::create({ .backend = headless ? rct3::audio::Backend::Null : rct3::audio::Backend::Default });
        if (!engine)
        {
            log.warning("audio: {}", rct3::audio::to_string(engine.error()));
            return;
        }
        audio.emplace(std::move(*engine));
    };
    const auto start_audio = [&] {
        create_audio();
        if (!audio)
            return;
        const auto options_file = user_file(config::UserFile::GameOptions);
        bool keep = options_file.has_value();
        if (options_file)
        {
            if (auto loaded = config::game::GameOptions::load(&*options_file))
                audio_options = std::move(*loaded);
            else
                keep = false; // The front end reports it; not written over
        }
        menu_audio = rct3::scene::start_menu_audio(&*audio, &*install, &audio_options, std::random_device { }());
        // The menu music's cycle moved on.
        if (keep)
        {
            if (auto saved = audio_options.save(&*options_file); !saved)
                log.warning("options: {}", saved.error());
        }
    };
    const auto load_widgets = [&](bool reload) {
        if (sound && !reload && !menu_audio)
            start_audio();
        // The language set, else the locale's, of those installed.
        const auto gui = install->find("gui");
        const auto installed = gui ? rct3::ui::installed_languages(&*gui) : std::vector<std::string> { };
        std::string_view locale;
        for (const config::EnvVar var : { config::EnvVar::LcAll, config::EnvVar::LcMessages, config::EnvVar::Lang })
        {
            if (const auto value = env.get(var); value && locale.empty())
                locale = *value;
        }
        const std::string_view wanted = settings.get(config::Setting::Language).value_or(std::string_view { });
        const std::string language = rct3::ui::choose_language(installed, wanted, locale);
        if (!wanted.empty() && !rct3::ui::find_language(wanted))
            log.warning("language {}: not a language the game knows", wanted);
        log.info("language {}", language);
        const auto fallback_font = env.path(config::EnvVar::FallbackFont).value_or(rct3::scene::kDefaultFallbackFont);
        if (widget_demo)
        {
            auto loaded = rct3::scene::create_widget_demo(&*device, &*install, &language, &fallback_font, &palette);
            if (loaded)
            {
                widgets = std::move(*loaded);
                widgets->scale = scale;
            }
            else
                log.warning("skins: {}", loaded.error());
            return;
        }
        if (layout_inspector)
        {
            auto loaded = rct3::scene::create_layout_inspector(&*device, &*install, &language, &fallback_font, &palette, &layout, layout_problem);
            if (loaded)
                inspector = std::move(*loaded);
            else
                log.warning("skins: {}", loaded.error());
            return;
        }
        rct3::scene::FrontEndSceneSetup setup;
        setup.languages = installed;
        setup.language = language;
        setup.fallback_font = fallback_font;
        setup.palette = palette;
        setup.options_file = user_file(config::UserFile::GameOptions);
        setup.data = data;
        if (install)
            setup.game_saves = config::game::find_game_saves(&env, &install->root());
        const auto current = window->size();
        for (const auto& s : window->screen_sizes())
        {
            if (s == current)
                setup.screen_size = setup.screen_sizes.size();
            setup.screen_sizes.push_back({ s.width, s.height });
        }
        for (const u32 n : sample_levels)
            setup.anti_aliasing_levels.push_back(static_cast<i32>(n));
        setup.keys = key_map;
        // The game's pictures, then the user's screenshots, shuffled together.
        if (const auto pictures = install->find("Slideshow/Default"))
            setup.picture_folders.push_back(*pictures);
        if (data)
            setup.picture_folders.push_back(data->folder(config::UserFolder::Screenshots));
        setup.picture_seed = std::random_device { }();
        setup.reload = reload;
        setup.layout = &layout;
        auto loaded = rct3::scene::create_front_end_scene(&*device, &*install, std::move(setup));
        if (loaded)
        {
            front = std::move(*loaded);
            front->scale = scale;
        }
        else
            log.warning("front end: {}", loaded.error());
    };
    const auto save_settings = [&] {
        if (!settings_file)
            return;
        if (auto saved = settings.save(&*settings_file); !saved)
            log.warning("settings: {}", saved.error());
    };
    // What the front end asks of the window, and a new language, which loads it again with its options open.
    // What the options window asks of the window and the keys, from the front end or over a park.
    const auto apply_requests = [&](const rct3::scene::FrontEndRequests& requests) {
        quit = quit || requests.quit;
        if (requests.fullscreen)
            window->set_fullscreen(*requests.fullscreen);
        if (requests.screen_size)
        {
            const auto sizes = window->screen_sizes();
            if (*requests.screen_size < sizes.size())
                window->set_size(sizes[*requests.screen_size]);
        }
        if (requests.keys)
        {
            key_map = *requests.keys;
            if (keys_file)
            {
                if (auto saved = key_map.save(&*keys_file); !saved)
                    log.warning("keys: {}", saved.error());
            }
        }
    };
    const auto follow_front_end = [&] {
        const auto requests = rct3::scene::take_front_end_requests(&*front);
        apply_requests(requests);
        if (requests.park)
        {
            park_to_load = requests.park;
            park_game = requests.game;
        }
        if (requests.language)
        {
            settings.set(config::Setting::Language, *requests.language);
            save_settings();
            rct3::scene::destroy_front_end_scene(&*device, &*front);
            front.reset();
            load_widgets(true);
        }
    };
    // Loads a park while its loading screen shows, as the game does: on this thread, the screen drawn again
    // as each stage begins. The music fades out meanwhile.
    // The log says how long each stage took, and where a load that failed stopped.
    const auto load_park = [&](const std::filesystem::path& path) {
        const prof::Scope zone("LoadingScreen");
        auto shown = rct3::scene::park::ParkLoadStage::ReadFile; // The frame before loading began drew it
        const u64 log_from = park_log_from != 0 ? park_log_from : rct3::logging::global().latest_sequence();
        const f64 started = window->time();
        f64 stage_started = started;
        log.info("loading park {}", path.string());
        const auto report = [&](rct3::scene::park::ParkLoadStage stage) {
            window->poll_events();
            if (audio && menu_audio)
                rct3::scene::update_menu_audio(&*audio, &*menu_audio, &front->live->options, { }, false, 0);
            if (stage == shown)
                return;
            const f64 now = window->time();
            log.info("park loading: {} took {:.2f} s", rct3::scene::park::park_load_name(shown), now - stage_started);
            stage_started = now;
            shown = stage;
            device->begin_frame();
            device->begin_pass({ .clear_color = kBackground });
            rct3::scene::park::draw_park_loading(&*device, &front->assets, &front->list, &*loading_view, stage, log_from);
            device->end_pass();
            device->end_frame();
        };
        auto loaded = rct3::scene::park::create_park_scene(&*device, &*install, &*front->assets.strings, &front->assets.palette, &layout, &interface_actions, &front->live->options, &path, seed.value_or(rct3::random::fresh_seed()), &ride_ratings, &bird_rates, &crash_tuning, &balloons, &moods, report);
        const f64 now = window->time();
        if (loaded)
        {
            log.info("park loading: {} took {:.2f} s; loaded in {:.2f} s", rct3::scene::park::park_load_name(shown), now - stage_started, now - started);
            park = std::move(*loaded);
            park_opened = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            // With Import My Music on, the player's own tunes follow the game's in the music lists, as a group.
            // shortcut: looked for as the park loads, so a change of the option or the folder shows in the next park.
            if (front->live->options.flag(config::game::GameOption::ImportMyMusic))
                if (const auto folder = config::game::find_my_music(&env))
                    for (std::u16string& tune : rct3::audio::player_tunes(&*folder))
                    {
                        park->tune_labels.push_back(std::u16string(front->assets.strings->get("Rct3pp_MyMusic")) + u" - " + tune);
                        park->tunes.push_back(std::move(tune));
                    }
            if (audio)
                park_sounds = rct3::scene::park::load_park_sounds(&*install, std::random_device { }());
            park->simulate = simulate;
            park->scale = scale;
            if (script_file && !left_out_box)
                park->left_out.clear();
            if (front)
            {
                park->saves.data = front->saves.data;
                park->saves.game_saves = front->saves.game_saves;
            }
            // The player's own groups of guests come to every park, read as it loads.
            // shortcut: a group saved in the designer while a park is open comes from the next park loaded.
            rct3::simulation::DesignedParties designed;
            for (rct3::ui::screens::front::DesignerGroup& g : rct3::scene::read_designer_groups(&park->saves.data, &park->saves.game_saves))
                designed.groups.push_back(std::move(g.file));
            park->sim.registry.ctx().insert_or_assign(std::move(designed));
            park->game = park_game;
            // A sandbox offers everything, whatever its file says.
            if (park_game.sandbox)
            {
                for (rct3::save::model::AssetRequirement& e : park->park_model.content.entries)
                    e.available = e.invented = e.unlocked = true;
                park->build.offer = rct3::park::BuildOffer(&park->park_model.content);
                park->research_items.reset();
            }
            if (park_game.designer)
                park->build.offer.offer_rides_of(rct3::park::BuildList::Coasters);
            // A career scenario's weather follows its setting.
            if (!park_game.career.empty())
                park->park.climate = rct3::simulation::career_climate(park_game.scenario).value_or(park->park.climate);
            // Outside a sandbox the day keeps the park's hours, whatever mode the file asks for.
            if (!park_game.sandbox && park->day_clock.mode != rct3::simulation::DayMode::ParkHours)
            {
                rct3::simulation::change_mode(&park->day_clock, rct3::simulation::DayMode::ParkHours);
                park->day_clock.shown = park->day_clock.time; // no fade at load
                park->day_clock.fade = 0;
            }
            // In a career, leaving goes back to the career's map, under the park.
            if (auto tools = park->desktop->root().find_as<rct3::ui::screens::park_view::ToolRow>(rct3::scene::park::kToolsName))
                tools->set_career(!park_game.career.empty());
        }
        else
            log.error("park loading failed during {} after {:.2f} s: {}: {}", rct3::scene::park::park_load_name(shown), now - started, path.string(), loaded.error());
    };
    // With the game found: its logos and loading screen, then its menus.
    const auto start_game = [&] {
        if (install)
        {
            auto created = rct3::scene::create_startup_screen(&*device, &*install, { });
            if (created)
            {
                startup = std::move(*created);
                startup->scale = scale;
                phase = intro ? Phase::Intro : Phase::Loading;
                if (sound && intro && !startup->movies.empty())
                    create_audio();
            }
            else
            {
                log.warning("startup screen: {}", created.error());
            }
        }
        if (install && !startup)
            load_widgets(false);
    };
    // Without it, the player is asked for its folder; runs nobody watches keep the error in the log.
    std::optional<rct3::scene::FindGameScene> find_game;
    std::optional<config::game::GameInstall> game_chosen; ///< On the first-run screen this frame
    if (find_game_asked || (!install && !headless && !script_file && !no_intro_asked && !env.path(config::EnvVar::GamePath) && backend != render::Backend::Null))
    {
        const auto places = config::game::usual_install_places(&env);
        const std::filesystem::path folder = install ? install->root() : settings.path(config::Setting::GamePath).value_or(std::filesystem::path { });
        const std::string_view language = settings.get(config::Setting::Language).value_or(rct3::ui::kDefaultLanguage);
        auto created = rct3::scene::create_find_game_scene(&*device, &places, install ? std::nullopt : std::optional(install.error()), &folder, language, scale, &palette);
        if (!created)
        {
            log.critical("first-run screen: {}", created.error());
            return 1;
        }
        find_game = std::move(*created);
    }
    else
        start_game();

    i32 status = 0;
    std::unique_ptr<rct3::scene::ScriptHost> script;
    if (script_file)
    {
        script = rct3::scene::ScriptHost::start(&*script_file, script_report, std::move(script_args), &*window);
        if (!script)
            return 1;
    }
    // A recording: each frame drawn while it runs is read from the screen and goes to it with a frame's sound.
    std::optional<rct3::video::Recorder> recorder;
    std::optional<u64> record_frames_left; ///< Ends the game when it runs out
    u32 record_resize_frames = 0;          ///< Waited so far for the window to take the size a recording asked for
    bool record_developer_windows = false; ///< Whether the recording running keeps the developer windows in
    bool record_hides_interface = false;   ///< Whether the recording running leaves the park's interface out
    render::ScreenPixels streamed;         ///< A frame read back, kept between frames
    std::vector<f32> recorded_sound;       ///< Kept between frames
    const auto start_recording = [&](rct3::video::RecordSettings wanted) {
        if (recorder)
            return;
        wanted.ffmpeg = settings.get(config::Setting::Ffmpeg).value_or("ffmpeg");
        if (!rct3::video::ffmpeg_runs(&wanted.ffmpeg))
        {
            log.warning("recording: {} does not run; set the ffmpeg setting to where it is", wanted.ffmpeg.string());
            wanted.ffmpeg.clear();
        }
        wanted.sound = wanted.sound && audio.has_value();
        if (wanted.path.is_relative())
        {
            std::expected<std::filesystem::path, std::string> folder = std::unexpected(std::string("no folder for the user's data known"));
            if (data)
                folder = data->make_folder(config::UserFolder::Screenshots);
            if (!folder)
            {
                log.warning("recording: {}", folder.error());
                return;
            }
            wanted.path = *folder / wanted.path;
        }
        auto started = rct3::video::Recorder::start(std::move(wanted), audio ? audio->sample_rate() : rct3::audio::EngineConfig { }.sample_rate, audio ? audio->channels() : rct3::audio::EngineConfig { }.channels);
        if (!started)
        {
            log.warning("{}", started.error());
            return;
        }
        recorder = std::move(*started);
        if (audio)
            audio->set_captured(true);
        // Raw frames are what the encoder has to keep up with; a long, fast or big recording takes a while.
        const auto size = window->size();
        const f64 raw_per_second = static_cast<f64>(recorder->settings().fps) * size.width * size.height * 4;
        constexpr f64 kBigRecording = 64.0 * (1u << 30); ///< Raw bytes, past which the size is worth a warning
        if (record_frames_left && raw_per_second * static_cast<f64>(*record_frames_left) / recorder->settings().fps > kBigRecording)
            log.warning("recording: {:.0f} GB of raw frames to encode", raw_per_second * static_cast<f64>(*record_frames_left) / recorder->settings().fps / (1u << 30));
    };
    const auto stop_recording = [&](std::optional<std::string> problem) {
        if (!recorder)
            return;
        // The frames still on their way from the GPU.
        while (!problem && device->take_streamed(streamed, render::StreamWait::Always))
        {
            if (auto added = recorder->add_frame(streamed.size.width, streamed.size.height, streamed.rgba); !added)
                problem = added.error();
        }
        const rct3::video::RecordResult result = recorder->finish(std::move(problem));
        recorder.reset();
        if (audio)
            audio->set_captured(false);
        if (park)
            rct3::simulation::park::post(&park->park.messages, { .text_key = result.problem ? "Rct3pp_RecordingStopped" : "Rct3pp_RecordingSaved", .subject_name = result.problem ? *result.problem : result.path.filename().string() });
        if (script)
            script->recorded(&result);
    };
    try
    {
        prof::register_thread("Main");
        std::signal(SIGINT, request_stop);
        std::signal(SIGTERM, request_stop);
        const f64 start_time = window->time();
        // The pointer from the corner of where the game draws, which the developer panels may have moved.
        const auto game_pointer = [&] {
            auto p = window->pointer();
            // A script plays in place of the real pointer once it has moved its own.
            if (const auto held = script ? script->pointer(&*device) : std::nullopt)
            {
                p = { };
                p.x = held->x;
                p.y = held->y;
                p.left = held->down;
                p.right = held->right;
                p.middle = held->middle;
                p.shift = held->shift;
                p.control = held->control;
                p.wheel_y = held->wheel;
                p.inside = true;
                return p;
            }
            // From the window's pixels to the screen's, which the render scale makes fewer or more.
            p.x *= device->render_scale();
            p.y *= device->render_scale();
            if (const auto& v = device->view())
            {
                p.x -= static_cast<f32>(v->x);
                p.y -= static_cast<f32>(v->y);
                p.inside = p.inside && p.x >= 0 && p.y >= 0 && p.x < static_cast<f32>(v->size.width) && p.y < static_cast<f32>(v->size.height);
            }
            return p;
        };
        f64 last_time = start_time;
        i32 frame = 0;
        for (; !window->should_close() && !quit && frame != max_frames && g_stop_requested == 0; ++frame)
        {
            if (max_seconds && window->time() - start_time >= *max_seconds)
                break;
            // A recording's frames take what they take; the game time between them is fixed.
            if (frame_limit > 0 && !recorder)
            {
                const f64 wait = last_time + 1 / frame_limit - window->time();
                if (wait > 0)
                    std::this_thread::sleep_for(std::chrono::duration<f64>(wait));
            }
            window->poll_events();

            const f64 now = window->time();
            prof::update(now - last_time);
            const rct3::units::Seconds elapsed = rct3::video::frame_step(recorder ? std::optional(recorder->settings().fps) : std::nullopt, script ? rct3::video::FramePace::Script : rct3::video::FramePace::Wall, { static_cast<f32>(now - last_time) });
            last_time = now;
            // The layout files, looked at about once a second; read again only when one changed.
            if (const auto asked = script ? script->take_layout_reload() : std::nullopt; asked || now >= layout_check_at)
            {
                layout_check_at = now + 1;
                rct3::scripting::Json result { { "parts", rct3::scripting::Json::array() } };
                if (const auto folder = user_file(config::UserFile::Layout); asked && folder)
                {
                    for (const auto& [name, text] : asked->files)
                    {
                        const std::filesystem::path file = *folder / name;
                        std::error_code gone;
                        if (text.empty())
                            std::filesystem::remove(file, gone);
                        else if (const auto written = config::write_text_file(&file, text); !written)
                            log.warning("{}", written.error());
                    }
                }
                if (const rct3::ui::LayoutStamp stamp = rct3::ui::layout_stamp(layout_folders); stamp != layout_seen)
                {
                    layout_seen = stamp;
                    if (auto read = read_layout(); !read)
                    {
                        log.warning("{}; the interface keeps its arrangement", read.error());
                        result["problem"] = read.error();
                        layout_problem = read.error();
                        if (inspector)
                            rct3::scene::inspect_layout(&*inspector, &layout, layout_problem);
                    }
                    else
                    {
                        // shortcut: the front screen and open windows keep the widgets they have, and take the new
                        // arrangement when next built; build them again here when editing them live is wanted.
                        const std::vector<std::string_view> parts = rct3::ui::changed_parts(&layout, &*read);
                        layout = std::move(*read);
                        layout_problem.clear();
                        if (inspector)
                            rct3::scene::inspect_layout(&*inspector, &layout, layout_problem);
                        std::string problem;
                        if (std::ranges::contains(parts, rct3::ui::kLoadingPart))
                        {
                            if (auto view = rct3::ui::screens::loading_screen::build_view(&layout, &palette))
                                loading_view = std::move(view);
                            else
                                problem = view.error();
                        }
                        if (park && front && !parts.empty())
                        {
                            if (const auto built = rct3::scene::park::build_park_layout_parts(&*park, &front->assets.palette, &*front->assets.strings, &interface_actions, parts); !built)
                                problem = built.error();
                        }
                        if (!problem.empty())
                            log.warning("{}", problem);
                        log.info("layout: read again, {} parts changed", parts.size());
                        result["parts"] = parts;
                    }
                }
                if (asked)
                    script->set_layout_reloaded(std::move(result));
            }
            // The Discord activity, looked at every couple of seconds; it is sent only when it changed.
            if (constexpr f64 kPresenceEvery = 2; presence && front && now >= presence_at)
            {
                presence_at = now + kPresenceEvery;
                const config::game::GameOptions& options = front->live->options;
                if (!options.flag(config::game::GameOption::DiscordPresence))
                    presence->show(std::nullopt);
                else
                {
                    using rct3::discord::Doing;
                    rct3::discord::Situation situation;
                    if (park)
                    {
                        const rct3::simulation::park::ParkState& state = park->park;
                        situation = {
                            .mode = !park_game.career.empty() ? rct3::discord::PlayMode::Scenario
                                : park_game.sandbox           ? rct3::discord::PlayMode::Sandbox
                                                              : rct3::discord::PlayMode::Park,
                            .park_name = options.flag(config::game::GameOption::DiscordHidesParkName) ? std::u16string { } : rct3::ui::screens::management::park_name(&park->park_model.park, &*front->assets.strings),
                            .rating = state.rating ? std::optional(static_cast<i32>(std::lround(*state.rating * rct3::save::model::kMaxParkRating))) : std::nullopt,
                            .guests = state.guests,
                            .month = state.date.month,
                            .year = state.date.year + 1,
                            .doing = recorder          ? Doing::Recording
                                : park->riding_along() ? Doing::Riding
                                : park->building.ride  ? Doing::BuildingTrack
                                : state.speed.paused   ? Doing::Paused
                                                       : Doing::Playing,
                            .park_opened = park_opened,
                        };
                    }
                    presence->show(rct3::discord::describe(&situation, &*front->assets.strings));
                }
            }

            prof::section("Frame", [&] {
                prof::section("Ui", [&] {
                    // A script waits out the window taking the size its recording asked for, so the frames it counts are all recorded.
                    if (script && record_resize_frames == 0)
                    {
                        if (find_game)
                            script->show_first_run(&find_game->desktop, rct3::scene::find_game_scale(&*device, &*find_game));
                        else if (inspector)
                            script->show_first_run(&inspector->desktop, rct3::scene::layout_inspector_scale(&*device));
                        else
                            script->show_first_run(nullptr, 1);
                        script->show_layout_inspector(inspector ? &*inspector : nullptr);
                        script->tick(&*device, phase == Phase::Running && park ? &*park : nullptr, phase == Phase::Running && front ? &*front : nullptr);
                        // Asked for before the front end is up, it waits for it.
                        if (const auto wanted = phase == Phase::Running && front ? script->take_career() : std::nullopt)
                        {
                            if (!install || !rct3::scene::start_career_scenario(&front->careers, &*front->live->front, wanted->game, wanted->scenario, &*front->assets.strings, &*install))
                                script->fail(std::format("career.start: scenario {} of game {} cannot be started", wanted->scenario, wanted->game));
                        }
                        if (const auto wanted = script->take_park())
                        {
                            park_to_load = install ? install->find(wanted->path) : std::nullopt;
                            park_game = { .sandbox = wanted->sandbox || wanted->designer, .designer = wanted->designer };
                            if (!park_to_load)
                                script->fail(std::format("park.open: no {} in the game's folder", wanted->path));
                        }
                        if (const auto code = script->quit())
                        {
                            quit = true;
                            status = *code;
                        }
                        if (script->take_record_stop())
                            stop_recording(std::nullopt);
                        if (auto wanted = script->take_record_start())
                            record_asked = std::move(*wanted);
                    }
                    // Started once the window has the size asked for, as the first frame sets the video's.
                    if (record_asked && phase == Phase::Running && (park || !park_file) && !recorder)
                    {
                        const auto size = record_asked->size.transform([](render::Extent e) { return rct3::platform::Window::Size { static_cast<i32>(e.width), static_cast<i32>(e.height) }; });
                        constexpr u32 kMostResizeFrames = 60; ///< Frames to wait for the window to take the size asked for
                        if (size && window->size() != *size && record_resize_frames < kMostResizeFrames)
                        {
                            if (record_resize_frames++ == 0)
                                window->set_size(*size);
                        }
                        else
                        {
                            record_resize_frames = 0;
                            if (const auto seconds = std::exchange(record_seconds, std::nullopt))
                                record_frames_left = static_cast<u64>(std::max(1.0, std::round(*seconds * record_asked->settings.fps)));
                            record_developer_windows = record_asked->developer_windows;
                            record_hides_interface = record_asked->hide_interface;
                            start_recording(std::move(std::exchange(record_asked, std::nullopt)->settings));
                            if (script)
                                script->recording(recorder.has_value());
                        }
                    }
                    device->ui_new_frame();
                    window->ui_new_frame();
                    ImGui::NewFrame();
                    if (phase == Phase::Intro)
                    {
                        startup->sequence.update(elapsed, skip_requested());
                        if (startup->sequence.finished())
                        {
                            if (audio)
                                rct3::scene::stop_startup_sound(&*startup, &*audio);
                            phase = Phase::Loading;
                        }
                    }
                    // The keys as the commands they are bound to, unless the interface is waiting for keys
                    // to bind: it then gets them as pressed, and they do nothing else.
                    rct3::ui::KeyboardState keys = window->keyboard();
                    if (script)
                        std::ranges::move(script->take_keys(), std::back_inserter(keys.presses));
                    std::vector<rct3::ui::PlayCommand> play_commands;
                    const bool binding = (front && rct3::scene::front_end_waiting_for_keys(&*front)) || (park && rct3::scene::park::park_waiting_for_keys(&*park));
                    if (!binding)
                    {
                        auto translated = key_map.translate(&keys);
                        keys = std::move(translated.keyboard);
                        play_commands = std::move(translated.play);
                        screenshot = std::ranges::contains(play_commands, rct3::ui::PlayCommand::ScreenSnapshot);
                        // The movie key starts a recording into the screenshots folder, and stops it.
                        if (park && std::ranges::contains(play_commands, rct3::ui::PlayCommand::ScreenMovie))
                        {
                            if (recorder)
                                stop_recording(std::nullopt);
                            else if (!record_asked)
                                record_asked.emplace().settings.path = std::format("movie_{:%Y%m%d_%H%M%S}.mp4", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
                        }
                        if (const auto to = script ? script->take_screenshot() : std::nullopt)
                        {
                            screenshot = true;
                            script_shot = *to;
                        }
                        const auto toggles = std::ranges::count(translated.commands, rct3::ui::Command::DeveloperWindows);
                        developer_windows = developer_windows != (toggles % 2 == 1);
                        for (auto& k : keys.presses)
                        {
                            if (k.key == rct3::ui::Key::Paste)
                                k.text = window->clipboard();
                        }
                    }
                    // The developer windows dock around the game rather than cover it; the game draws in the
                    // space left in the middle.
                    device->set_view(std::nullopt);
                    if (park)
                        park->editor.shown = false;
                    // The layout inspector's windows are its interface, so they show without being asked for.
                    if (phase == Phase::Running && inspector && !developer_windows)
                    {
                        const render::ScreenView view = dock_developer_windows();
                        const auto scaled = [&](u32 n) { return static_cast<u32>(std::lround(static_cast<f32>(n) * device->render_scale())); };
                        const u32 left = scaled(view.x);
                        const u32 top = scaled(view.y);
                        device->set_view(render::ScreenView { left, top, { scaled(view.x + view.size.width) - left, scaled(view.y + view.size.height) - top } });
                        rct3::scene::draw_layout_inspector_windows(&*inspector);
                    }
                    if (phase == Phase::Running && developer_windows && (!recorder || record_developer_windows))
                    {
                        const prof::Scope zone("DeveloperWindows");
                        const render::ScreenView view = dock_developer_windows();
                        const auto scaled = [&](u32 n) { return static_cast<u32>(std::lround(static_cast<f32>(n) * device->render_scale())); };
                        // The edges are scaled, not corner and size: each rounded on its own, the far edge could land a
                        // pixel past the scaled screen.
                        const u32 left = scaled(view.x);
                        const u32 top = scaled(view.y);
                        device->set_view(render::ScreenView { left, top, { scaled(view.x + view.size.width) - left, scaled(view.y + view.size.height) - top } });
                        developer_window("Profiler", [&] { draw_profiler(&*device); });
                        developer_window("Log", draw_log);
                        if (inspector)
                            rct3::scene::draw_layout_inspector_windows(&*inspector);
                        if (park)
                            developer_window("Park", [&] { draw_park_debug(&*park); });
                        // The editor and the Debug tab change the park, so they are cheats: shut while the player has
                        // cheats off. The rest only look.
                        if (park && front && front->live->options.flag(config::game::GameOption::Cheats))
                        {
                            // A guest picked from elsewhere (a script) brings the editor in front of the windows docked with it.
                            if (std::exchange(park->editor.focus, false))
                                ImGui::SetNextWindowFocus();
                            developer_window("Editor", [&] { rct3::scene::park::draw_developer_editor(&*park, &*front->assets.strings); });
                            rct3::scene::park::mark_picked_guest(&*park, &view);
                            if (std::exchange(park->debug_tab_asked, false))
                                ImGui::SetNextWindowFocus();
                            developer_window("Debug", [&] { rct3::scene::park::draw_debug_tab(&*device, &*park, &front->assets); });
                        }
                        if (const rct3::ui::Desktop* desktop = park ? park->desktop.get() : widgets ? &widgets->desktop : inspector ? &inspector->desktop : front ? &front->live->desktop : find_game ? &find_game->desktop : nullptr)
                        {
                            pick_widget(desktop, &view, window->pointer());
                            developer_window("Interface", draw_ui_inspector);
                            developer_window("Widgets", [&] { draw_widget_tree(desktop); });
                            draw_widget_outline(&view);
                        }
                    }
                    // The frame rate name cheat shows it in the game's top left corner, white with a black outline so it
                    // reads over sky, snow and grass alike.
                    if (phase == Phase::Running && park && park->sim.cheats.frame_rate)
                    {
                        const std::string text = std::format("{:.0f} FPS", ImGui::GetIO().Framerate);
                        ImDrawList* draw = ImGui::GetForegroundDrawList();
                        for (const ImVec2 offset : { ImVec2 { -1, -1 }, ImVec2 { 0, -1 }, ImVec2 { 1, -1 }, ImVec2 { -1, 0 }, ImVec2 { 1, 0 }, ImVec2 { -1, 1 }, ImVec2 { 0, 1 }, ImVec2 { 1, 1 } })
                            draw->AddText({ 8 + offset.x, 8 + offset.y }, IM_COL32(0, 0, 0, 255), text.c_str());
                        draw->AddText({ 8, 8 }, IM_COL32(255, 255, 255, 255), text.c_str());
                    }
                    if (phase == Phase::Running && park && front)
                    {
                        const auto p = game_pointer();
                        rct3::scene::park::ParkInput input;
                        // The wheel over a developer window scrolls it, not the park.
                        const bool ours = !ImGui::GetIO().WantCaptureMouse;
                        input.pointer = { { p.x, p.y }, p.left, ours, ours ? rct3::ui::Point { p.wheel_x, p.wheel_y } : rct3::ui::Point { } };
                        input.right = p.right && input.pointer.present;
                        input.in_window = p.inside && input.pointer.present;
                        input.middle = p.middle && input.pointer.present;
                        input.shift = p.shift;
                        input.control = p.control;
                        if (!ImGui::GetIO().WantCaptureKeyboard && !rct3::scene::park::typing(&*park))
                        {
                            // On the keys the player bound to the game's camera commands, unless they are being bound
                            // or typed into a box.
                            using P = rct3::ui::PlayCommand;
                            const auto held = [&](P a, std::optional<P> b = std::nullopt) {
                                const auto on = [&](P c) { return !binding && key_map.play_key(c) && (window->held(*key_map.play_key(c)) || (script && script->holding(*key_map.play_key(c)))); };
                                return on(a) || (b && on(*b));
                            };
                            input.left_key = held(P::MoveLeft, P::MoveLeft2);
                            input.right_key = held(P::MoveRight, P::MoveRight2);
                            input.up_key = held(P::MoveForwards, P::MoveForwards2);
                            input.down_key = held(P::MoveBackwards, P::MoveBackwards2);
                            input.zoom_in_key = held(P::ZoomIn);
                            input.zoom_out_key = held(P::ZoomOut);
                            input.turn_left_key = held(P::RotateLeft);
                            input.turn_right_key = held(P::RotateRight);
                            input.tilt_up_key = held(P::RotateUp);
                            input.tilt_down_key = held(P::RotateDown);
                            input.righting_key = window->held(rct3::ui::Key::Space) || (script && script->holding({ .key = rct3::ui::Key::Space }));
                            input.commands = play_commands;
                        }
                        else if (!ImGui::GetIO().WantCaptureKeyboard && !binding && std::ranges::any_of(keys.presses, [](const rct3::ui::KeyPress& k) { return k.key == rct3::ui::Key::Escape; }))
                        {
                            // Escape still closes what is on top while a box, list, slider or drop-down has the keys
                            // (a window typed in is left to close itself): the exit and close commands bound to it, no
                            // other game key.
                            const rct3::ui::KeyboardState escape { .presses = { rct3::ui::KeyPress { .key = rct3::ui::Key::Escape } } };
                            std::ranges::copy_if(key_map.translate(&escape).play, std::back_inserter(input.commands), [](rct3::ui::PlayCommand c) { return c == rct3::ui::PlayCommand::ExitGame || c == rct3::ui::PlayCommand::CloseTopmostWindow; });
                        }
                        const rct3::ui::KeyboardState no_keys;
                        // A script running the park on: a step of its simulation an update, each as a frame that is
                        // not drawn, with the pointer still and no keys.
                        if (const f32 ahead = script ? script->take_advance() : 0; ahead > 0)
                        {
                            rct3::scene::park::ParkInput still = input;
                            still.pointer.wheel = { };
                            still.commands.clear();
                            for (f32 left = ahead; left > 0 && rct3::simulation::time_factor(park->park.speed) > 0; left -= rct3::simulation::kTickSeconds)
                                rct3::scene::park::update_park_scene(&*device, &*park, &front->assets, &front->live->options, &still, &no_keys, rct3::units::Seconds { std::min(left, rct3::simulation::kTickSeconds) / rct3::simulation::time_factor(park->park.speed) });
                        }
                        prof::section("Park", [&] { rct3::scene::park::update_park_scene(&*device, &*park, &front->assets, &front->live->options, &input, ImGui::GetIO().WantCaptureKeyboard ? &no_keys : &keys, elapsed); });
                        rct3::scene::park::update_park_windows(&*device, &*park, &*front);
                        auto park_requests = rct3::scene::park::take_park_window_requests(&*park, &*front);
                        apply_requests(park_requests);
                        if (const auto copied = park->desktop->take_clipboard())
                            window->set_clipboard(*copied);
                        auto sounds = park->desktop->take_sounds();
                        if (rct3::scene::park::take_park_alert(&*park))
                            sounds.push_back(rct3::ui::InterfaceSound::Message);
                        const auto view = park->riding_along() ? rct3::audio::ParkView::Riding : rct3::audio::ParkView::Overhead;
                        const f32 music_level = rct3::audio::park_music_level(rct3::park::eye(&park->camera).y - park->camera.target.y, view);
                        if (audio && menu_audio)
                            prof::section("Audio", [&] { rct3::scene::update_menu_audio(&*audio, &*menu_audio, &front->live->options, sounds, true, music_level); });
                        if (audio && park_sounds)
                            prof::section("ParkSounds", [&] { rct3::scene::park::update_park_sounds(&*audio, &*park_sounds, &*park, elapsed); });
                        if (script && park_sounds)
                        {
                            std::vector<rct3::scene::ScriptHost::HeardMusic> heard;
                            for (const auto& [file, music] : park_sounds->ride_music)
                                heard.push_back({ .file = file, .volume = music.volume });
                            script->hear_ride_music(std::move(heard));
                            script->hear_park_sounds(&park_sounds->everyday_played);
                            script->hear_scenery_sounds({ park_sounds->scenery_played.begin(), park_sounds->scenery_played.end() });
                        }
                        // Leaving, or loading another park in its place (asked for here or by a script): its loading
                        // screen shows next.
                        const bool leave = rct3::scene::park::take_park_leave(&*park);
                        if (leave || park_requests.park || park_to_load)
                        {
                            const prof::Scope zone("LeavePark");
                            rct3::scene::park::close_park_windows(&*device, &*park, &*front);
                            rct3::scene::park::destroy_park_scene(&*device, &*park);
                            park.reset();
                            if (audio && park_sounds)
                                rct3::scene::park::stop_park_sounds(&*audio, &*park_sounds);
                            park_sounds.reset();
                            if (park_requests.park)
                            {
                                park_to_load = std::move(park_requests.park);
                                park_game = park_requests.game;
                            }
                        }
                    }
                    else if (find_game)
                    {
                        const auto p = game_pointer();
                        const rct3::ui::PointerState pointer { { p.x, p.y }, p.left, !ImGui::GetIO().WantCaptureMouse, { p.wheel_x, p.wheel_y } };
                        const rct3::ui::KeyboardState no_keys;
                        auto choice = rct3::scene::update_find_game_scene(&*device, &*find_game, &pointer, ImGui::GetIO().WantCaptureKeyboard ? &no_keys : &keys, elapsed);
                        if (const auto copied = find_game->desktop.take_clipboard())
                            window->set_clipboard(*copied);
                        game_chosen = std::move(choice.accepted);
                        quit = quit || choice.quit;
                    }
                    else if (phase == Phase::Running && (widgets || inspector || front))
                    {
                        // The developer windows come first: where they want the pointer, the game does not get it.
                        const auto p = game_pointer();
                        const rct3::ui::PointerState pointer { { p.x, p.y }, p.left, !ImGui::GetIO().WantCaptureMouse, { p.wheel_x, p.wheel_y } };
                        // Likewise keys, while a developer window has the keyboard.
                        const rct3::ui::KeyboardState no_keys;
                        const auto& keyboard = ImGui::GetIO().WantCaptureKeyboard ? no_keys : keys;
                        std::vector<rct3::ui::InterfaceSound> sounds;
                        if (widgets)
                        {
                            rct3::scene::update_widget_demo(&*device, &*widgets, &pointer, &keyboard, elapsed);
                            if (const auto copied = widgets->desktop.take_clipboard())
                                window->set_clipboard(*copied);
                            sounds = widgets->desktop.take_sounds();
                        }
                        else if (inspector)
                        {
                            rct3::scene::update_layout_inspector(&*device, &*inspector, &pointer, &keyboard, elapsed);
                            sounds = inspector->desktop.take_sounds();
                        }
                        else
                        {
                            prof::section("FrontEnd", [&] { rct3::scene::update_front_end_scene(&*device, &*front, &pointer, &keyboard, elapsed); });
                            if (const auto copied = front->live->desktop.take_clipboard())
                                window->set_clipboard(*copied);
                            sounds = front->live->desktop.take_sounds();
                            prof::section("FollowFrontEnd", [&] { follow_front_end(); });
                        }
                        if (audio && menu_audio)
                            prof::section("Audio", [&] { rct3::scene::update_menu_audio(&*audio, &*menu_audio, &(front ? front->live->options : audio_options), sounds); });
                    }
                    // The system's pointer for what it is over or doing: the developer windows' while they have
                    // it, else the park's or the interface's. The game draws none of its own.
                    auto cursor = rct3::ui::CursorKind::Arrow;
                    if (ImGui::GetIO().WantCaptureMouse)
                        cursor = rct3::platform::Window::developer_cursor();
                    else if (phase == Phase::Running && park && front)
                        cursor = rct3::scene::park::park_scene_cursor(&*park);
                    else if (find_game)
                        cursor = find_game->desktop.cursor().value_or(cursor);
                    else if (phase == Phase::Running && widgets)
                        cursor = widgets->desktop.cursor().value_or(cursor);
                    else if (phase == Phase::Running && inspector)
                        cursor = inspector->desktop.cursor().value_or(cursor);
                    else if (phase == Phase::Running && front)
                        cursor = front->live->desktop.cursor().value_or(cursor);
                    window->set_cursor(cursor);
                });
                prof::section("Draw", [&] {
                    // The anti-aliasing option picks among the levels the device offers, after none.
                    const rct3::ui::RenderScales scales = front ? rct3::ui::render_scales(static_cast<usize>(front->live->options.choice(config::game::GameOption::Upscaling)), front->live->options.get(config::game::GameOption::RenderScale) / 100) : rct3::ui::RenderScales { };
                    if (front)
                    {
                        const auto level = static_cast<usize>(front->live->options.choice(config::game::GameOption::AntiAliasing));
                        device->set_samples(level > 0 && level <= sample_levels.size() ? sample_levels[level - 1] : 1);
                        device->set_render_scale(scales.screen);
                        device->set_smooth_scaling(front->live->options.get(config::game::GameOption::SmoothScaling) != 0);
                        device->set_brightness(front->live->options.get(config::game::GameOption::Brightness));
                    }
                    prof::section("BeginFrame", [&] { device->begin_frame(); });
                    if (phase == Phase::Intro)
                        rct3::scene::update_startup_movie(&*device, &*startup, audio ? &*audio : nullptr);
                    device->begin_pass({ .clear_color = park ? rct3::scene::park::park_background(&*park) : kBackground });
                    if (phase == Phase::Intro)
                    {
                        rct3::scene::draw_startup_logo(&*device, &*startup);
                    }
                    else if (phase == Phase::Loading)
                    {
                        rct3::scene::draw_loading_screen(&*device, &*startup, &palette, &*loading_view);
                    }
                    else
                    {
                        const prof::Scope zone("Scene");
                        if (widgets)
                            rct3::scene::draw_widget_demo(&*device, &*widgets);
                        else if (inspector)
                            rct3::scene::draw_layout_inspector(&*device, &*inspector);
                        else if (park && front)
                            rct3::scene::park::draw_park_scene(&*device, &*park, &front->assets, (!screenshot || !script_shot.empty()) && !(recorder && record_hides_interface), scales.world);
                        else if (park_to_load && front)
                        {
                            // Warnings from here on are this load's.
                            if (park_log_from == 0)
                                park_log_from = rct3::logging::global().latest_sequence();
                            rct3::scene::park::draw_park_loading(&*device, &front->assets, &front->list, &*loading_view, rct3::scene::park::ParkLoadStage::ReadFile, park_log_from);
                        }
                        else if (front)
                            rct3::scene::draw_front_end_scene(&*device, &*front);
                        else if (find_game)
                            rct3::scene::draw_find_game_scene(&*device, &*find_game);
                        else
                            rct3::scene::draw_ui_demo(&*device, &*ui_demo, now);
                    }
                    prof::section("DeveloperUi", [&] { device->draw_ui(); });
                    // A photo drawn this frame takes the one read the device has; a screenshot waits a frame.
                    const bool photo = park && park->photo_reading;
                    bool streaming = false;
                    prof::section("Submit", [&] {
                        device->end_pass();
                        if (!photo && std::exchange(screenshot, false) && !device->read_screen())
                            log.warning("screenshot: the device cannot read the screen");
                        streaming = recorder && device->stream_screen();
                        device->end_frame();
                    });
                    if (recorder)
                    {
                        const prof::Scope zone("Record");
                        std::optional<std::string> problem;
                        if (!streaming)
                            problem = "recording: the device cannot read the screen";
                        // The sound of the game time this frame moved on by, pulled from the mixer.
                        recorded_sound.assign(recorder->take_sound_frames() * recorder->channels(), 0.0f);
                        if (audio)
                            audio->render(recorded_sound);
                        recorder->add_sound(recorded_sound);
                        while (!problem && device->take_streamed(streamed, render::StreamWait::IfDrawn))
                        {
                            if (auto added = recorder->add_frame(streamed.size.width, streamed.size.height, streamed.rgba); !added)
                                problem = added.error();
                        }
                        const bool done = record_frames_left && --*record_frames_left == 0;
                        if (problem || done)
                        {
                            stop_recording(std::move(problem));
                            quit = quit || done;
                        }
                    }
                    if (auto pixels = device->take_screen())
                    {
                        if (photo)
                            save_picture(std::move(*pixels), config::UserFolder::Photos, *park->photo_reading, "Rct3pp_PhotoSaved");
                        else if (!script_shot.empty())
                        {
                            const rct3::ovl::texture::RgbaImage shot { pixels->size.width, pixels->size.height, std::move(pixels->rgba) };
                            if (auto saved = rct3::image::save_png(&script_shot, &shot); !saved)
                                log.warning("picture: {}", saved.error());
                            script_shot.clear();
                        }
                        else
                            save_picture(std::move(*pixels), config::UserFolder::Screenshots, "screenshot_", "Rct3pp_ScreenshotSaved");
                    }
                    if (photo)
                        park->photo_reading.reset();
                    if (park_to_load && front)
                    {
                        load_park(*std::exchange(park_to_load, std::nullopt));
                        park_log_from = 0;
                        // The park's time starts when it shows, not when it was asked for.
                        last_time = window->time();
                    }
                    // Kept, so the screen shows once.
                    if (game_chosen)
                    {
                        install = std::move(*std::exchange(game_chosen, std::nullopt));
                        log.info("game install: {} (chosen)", install->root().string());
                        settings.set(config::Setting::GamePath, install->root().string());
                        save_settings();
                        rct3::scene::destroy_find_game_scene(&*device, &*find_game);
                        find_game.reset();
                        start_game();
                    }
                    // The loading screen is on screen now; load while it shows, as the game does.
                    if (phase == Phase::Loading)
                    {
                        load_widgets(false);
                        rct3::scene::destroy_startup_screen(&*device, &*startup);
                        startup.reset();
                        phase = Phase::Running;
                    }
                });
            });
            prof::capture_frame();
        }
        stop_recording(std::nullopt);
        const f64 ran = window->time() - start_time;
        log.info("ran {} frames in {:.1f} s, {:.2f} ms a frame{}", frame, ran, frame > 0 ? 1000 * ran / frame : 0.0, g_stop_requested != 0 ? ", stopped by a signal" : "");
        if (device)
        {
            const rct3::render::FrameStats stats = device->stats();
            log.info("last frame: {} passes, {} draws, {} primitives", stats.passes, stats.draws, stats.primitives);
        }
        if (profile)
        {
            std::ofstream out(*profile);
            out << prof::tsv_snapshot();
        }
    }
    catch (const std::exception& e)
    {
        // A failing graphics call after init means a lost device or a driver fault.
        log.critical("{}", e.what());
        status = 1;
    }

    if (audio && menu_audio)
        rct3::scene::stop_menu_audio(&*audio, &*menu_audio);
    if (startup)
    {
        if (audio)
            rct3::scene::stop_startup_sound(&*startup, &*audio);
        rct3::scene::destroy_startup_screen(&*device, &*startup);
    }
    if (widgets)
        rct3::scene::destroy_widget_demo(&*device, &*widgets);
    if (inspector)
        rct3::scene::destroy_layout_inspector(&*device, &*inspector);
    if (park)
    {
        if (front)
            rct3::scene::park::close_park_windows(&*device, &*park, &*front);
        rct3::scene::park::destroy_park_scene(&*device, &*park);
    }
    if (front)
        rct3::scene::destroy_front_end_scene(&*device, &*front);
    if (find_game)
        rct3::scene::destroy_find_game_scene(&*device, &*find_game);
    rct3::scene::destroy_ui_demo(&*device, &*ui_demo);
    device->shutdown();
    return status;
}
