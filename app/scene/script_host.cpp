// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/script_host.hpp"

#include "assets/embedded_files.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "park/boundary_fence.hpp"
#include "park/camera.hpp"
#include "park/camera_path.hpp"
#include "park/ride/placement.hpp"
#include "park/track/old_designs.hpp"
#include "park/water/fill.hpp"
#include "park/waterfall_mesh.hpp"
#include "physics/body.hpp"
#include "platform/window.hpp"
#include "random/generator.hpp"
#include "scene/enclosure_tools.hpp"
#include "scene/front_end_scene.hpp"
#include "scene/layout_inspector.hpp"
#include "scene/park/animal_sale.hpp"
#include "scene/park/attraction_state.hpp"
#include "scene/park/debug_tab.hpp"
#include "scene/park/holding.hpp"
#include "scene/park/info_panel.hpp"
#include "scene/park/poses.hpp"
#include "scene/park/questions.hpp"
#include "scene/park/refresh.hpp"
#include "scene/park/scene.hpp"
#include "scene/park/setup.hpp"
#include "scene/pool_tools.hpp"
#include "simulation/actions/action.hpp"
#include "simulation/animal_care.hpp"
#include "simulation/animal_sale.hpp"
#include "simulation/animals.hpp"
#include "simulation/balloons.hpp"
#include "simulation/components.hpp"
#include "simulation/crowds.hpp"
#include "simulation/fingerprint.hpp"
#include "simulation/golf.hpp"
#include "simulation/guest_edits.hpp"
#include "simulation/guests.hpp"
#include "simulation/import_park.hpp"
#include "simulation/item_setup.hpp"
#include "simulation/objectives.hpp"
#include "simulation/park/campaigns.hpp"
#include "simulation/park/messages.hpp"
#include "simulation/parties.hpp"
#include "simulation/race.hpp"
#include "simulation/ride_walks.hpp"
#include "simulation/rides.hpp"
#include "simulation/show_off.hpp"
#include "simulation/staff/patrol.hpp"
#include "simulation/swimming.hpp"
#include "simulation/systems.hpp"
#include "simulation/toys.hpp"
#include "simulation/tuning.hpp"
#include "simulation/vip.hpp"
#include "simulation/wild_birds.hpp"
#include "strings/ascii.hpp"
#include "strings/unicode.hpp"
#include "ui/key_combo.hpp"
#include "ui/layout.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/management/pages.hpp"
#include "ui/screens/tutorial/controls.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/column_table.hpp"
#include "ui/widgets/dropdown.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/label.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/tickbox.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <future>
#include <limits>
#include <map>
#include <span>
#include <sstream>
#include <utility>
#include <variant>

namespace rct3::scene
{

    namespace
    {
        /// Each day mode's name, in simulation::DayMode's order.
        constexpr std::array kDayModes { "hours", "day", "night" };
        /// Marketing campaigns' kinds by save::model::CampaignKind.
        constexpr std::array kCampaignKinds { "parkVouchers", "advertising", "attractionVouchers" };
        /// Each path item kind's name, in PathItemKind's order.
        constexpr std::array kPathItemKinds { "bin", "bench", "sign", "sight", "photo spot", "fountain", "water cannon", "speaker", "passport post" };
        using scripting::Json;

        // The helpers scripts get that only wait on the natives below, in assets/scripting/helpers.js.
        constexpr std::string_view kHelpersPath = "scripting/helpers.js";

        f32 number(const Json* arguments, usize i)
        {
            if (i >= arguments->size() || !(*arguments)[i].is_number())
                throw std::invalid_argument(std::format("argument {} must be a number", i + 1));
            return (*arguments)[i].get<f32>();
        }

        /// A script's map point, { col, row, up }: a place in tiles (fractions between them) and how far above
        /// the ground there, in world units.
        glm::vec3 world_point(const save::model::TerrainGrid* g, const Json* p)
        {
            if (!p->is_object() || !p->contains("col") || !p->contains("row") || !(*p)["col"].is_number() || !(*p)["row"].is_number())
                throw std::invalid_argument("a map point is { col, row, up }");
            const f32 x = g->origin_x + (*p)["col"].get<f32>() * g->tile_size_x;
            const f32 z = g->origin_z + (*p)["row"].get<f32>() * g->tile_size_z;
            const f32 up = p->contains("up") && (*p)["up"].is_number() ? (*p)["up"].get<f32>() : 0;
            return { x, g->height_at(x, z).value_or(0) + up, z };
        }

        /// A script's place in the park: a map point, or [x, y, z] in world units.
        glm::vec3 park_point(const save::model::TerrainGrid* g, const Json* p)
        {
            if (p->is_array() && p->size() == 3 && std::ranges::all_of(*p, [](const Json& v) { return v.is_number(); }))
                return { (*p)[0].get<f32>(), (*p)[1].get<f32>(), (*p)[2].get<f32>() };
            return world_point(g, p);
        }

        /// A script's camera flight: its keys, fov and roll left out carrying on from the key before (the first's
        /// from `camera`), easing left out from `options`, as camera.fly and camera.sample take them.
        std::vector<rct3::park::CameraKey> camera_keys(const save::model::TerrainGrid* g, const rct3::park::ParkCamera* camera, const Json* keys, const Json* options)
        {
            constexpr std::array<std::string_view, 6> kEasings { "bezier", "linear", "constant", "easeIn", "easeOut", "easeInOut" }; // By park::Easing
            const auto easing = [&](const Json* name) {
                const auto found = name->is_string() ? std::ranges::find(kEasings, name->get<std::string>()) : kEasings.end();
                if (found == kEasings.end())
                    throw std::invalid_argument("a camera key's easing is bezier, linear, constant, easeIn, easeOut or easeInOut");
                return static_cast<rct3::park::Easing>(found - kEasings.begin());
            };
            if (!keys->is_array() || keys->empty() || !options->is_object())
                throw std::invalid_argument("a camera flight takes keys [{ time, from, at, fov, roll, easing }] and options { easing }");
            const rct3::park::Easing otherwise = options->contains("easing") ? easing(&(*options)["easing"]) : rct3::park::Easing::Bezier;
            std::vector<rct3::park::CameraKey> out;
            for (const Json& k : *keys)
            {
                if (!k.is_object() || !k.contains("time") || !k["time"].is_number() || !k.contains("from") || !k.contains("at"))
                    throw std::invalid_argument("a camera key is { time, from, at, fov, roll, easing, fromIn, fromOut, atIn, atOut }");
                const auto number_or = [&](const char* key, f32 kept) { return k.contains(key) && k[key].is_number() ? k[key].get<f32>() : kept; };
                const auto handle = [&](const char* key) { return k.contains(key) ? std::optional(park_point(g, &k[key])) : std::nullopt; };
                const rct3::park::CameraKey before = out.empty() ? rct3::park::CameraKey { .fov = camera->fov, .roll = camera->roll } : out.back();
                const units::Seconds time { k["time"].get<f32>() };
                if (!std::isfinite(time.value) || (!out.empty() && time < before.time))
                    throw std::invalid_argument("camera keys come in time order");
                out.push_back(
                    {
                        .time = time,
                        .from = park_point(g, &k["from"]),
                        .at = park_point(g, &k["at"]),
                        .fov = std::clamp(number_or("fov", before.fov), rct3::park::kMinFieldOfView, rct3::park::kMaxFieldOfView),
                        .roll = number_or("roll", before.roll),
                        .easing = k.contains("easing") ? easing(&k["easing"]) : otherwise,
                        .from_handles = { .in = handle("fromIn"), .out = handle("fromOut") },
                        .at_handles = { .in = handle("atIn"), .out = handle("atOut") },
                    });
            }
            return out;
        }

        const save::model::TerrainGrid& grid_of(const park::ParkScene* park)
        {
            if (park == nullptr)
                throw std::runtime_error("no park is open");
            return park->grid;
        }

        park::ParkScene& park_of(park::ParkScene* park)
        {
            if (park == nullptr)
                throw std::runtime_error("no park is open");
            return *park;
        }

        /// The install's flat rides, once read; none until then.
        std::optional<std::span<const rct3::park::BuildItem>> build_items(const BuildMenus* build)
        {
            if (!items_loaded(build))
                return std::nullopt;
            return loaded_items(build);
        }

        Json spot_json(std::optional<save::model::PlacementSpot> spot)
        {
            return spot ? Json { { "col", spot->col }, { "row", spot->row }, { "direction", spot->direction } } : Json(nullptr);
        }

        /// Checks `action` and applies it at once rather than at the next tick, for a script that reads what came of
        /// it on its next line. A script setting the park up is not a player using a cheat.
        simulation::actions::Outcome apply_now(park::ParkScene* park, simulation::actions::Action action)
        {
            const bool cheated = park->park.cheats_used;
            simulation::actions::World world = park::action_world(park);
            const simulation::actions::Outcome done = simulation::actions::apply(&world, &action);
            park->park.cheats_used = cheated;
            return done;
        }
    } // namespace

    std::unique_ptr<ScriptHost> ScriptHost::start(const std::filesystem::path* file, std::optional<std::filesystem::path> report, std::vector<std::string> args, platform::Window* window)
    {
        std::ifstream in(*file, std::ios::binary);
        if (!in)
        {
            logging::logger("script").error("{}: cannot read", file->string());
            return nullptr;
        }
        std::ostringstream text;
        text << in.rdbuf();
        std::unique_ptr<ScriptHost> host(new ScriptHost());
        host->window_ = window;
        host->args_ = std::move(args);
        if (report)
        {
            std::error_code ec;
            std::filesystem::create_directories(*report, ec);
            host->report_log_.open(*report / "log.txt");
            if (!host->report_log_)
            {
                logging::logger("script").error("{}: cannot write the report there", report->string());
                return nullptr;
            }
            host->report_ = std::move(report);
        }
        host->define();
        const auto helpers = assets::embedded_file(kHelpersPath);
        if (!helpers || !host->engine_.evaluate(assets::as_text(*helpers), "rct3pp:helpers"))
        {
            logging::logger("script").error("helpers: {}", helpers ? host->engine_.error() : std::string("not built in"));
            return nullptr;
        }
        host->engine_.run(text.str(), file->filename().string());
        return host;
    }

    void ScriptHost::define()
    {
        engine_.define("pointer.move", [this](const Json& a) {
            at_ = glm::vec2 { number(&a, 0), number(&a, 1) };
            return Json(nullptr);
        });
        engine_.define("pointer.wheel", [this](const Json& a) {
            wheel_ = number(&a, 0);
            return Json(nullptr);
        });
        engine_.define("pointer.press", [this](const Json& a) {
            (!a.empty() && a[0] == "right" ? right_ : down_) = true;
            return Json(nullptr);
        });
        engine_.define("pointer.release", [this](const Json& a) {
            (!a.empty() && a[0] == "right" ? right_ : down_) = false;
            return Json(nullptr);
        });
        engine_.define("pointer.button", [this](const Json& a) {
            if (a.size() < 2 || !a[0].is_string() || !a[1].is_boolean() || (a[0] != "right" && a[0] != "middle"))
                throw std::invalid_argument("pointer.button takes \"right\" or \"middle\" and whether it is held");
            (a[0] == "right" ? right_ : middle_) = a[1].get<bool>();
            return Json(nullptr);
        });
        engine_.define("pointer.shift", [this](const Json& a) {
            shift_ = !a.empty() && a[0].is_boolean() && a[0].get<bool>();
            return Json(nullptr);
        });
        engine_.define("pointer.control", [this](const Json& a) {
            control_ = !a.empty() && a[0].is_boolean() && a[0].get<bool>();
            return Json(nullptr);
        });
        engine_.define("keys.press", [this](const Json& a) {
            const std::string written = !a.empty() && a[0].is_string() ? a[0].get<std::string>() : std::string { };
            auto combo = ui::parse_play_key_combo(written);
            if (!combo)
                combo = ui::parse_key_combo(written);
            if (!combo)
                throw std::invalid_argument("keys.press takes keys such as \"Ctrl+V\"");
            // A letter with Control types nothing and comes as a shortcut, as from the window.
            const ui::Key key = combo->key == ui::Key::Letter && combo->control ? ui::Key::Shortcut : combo->key;
            keys_.push_back({ key, combo->shift, combo->control, combo->character, { }, combo->alt });
            return Json(nullptr);
        });
        engine_.define("keys.hold", [this](const Json& a) {
            const auto combo = a.size() == 2 && a[0].is_string() && a[1].is_boolean() ? ui::parse_play_key_combo(a[0].get<std::string>()) : std::nullopt;
            if (!combo)
                throw std::invalid_argument("keys.hold takes keys such as \"Up\" and whether they are held");
            std::erase(held_, *combo);
            if (a[1].get<bool>())
                held_.push_back(*combo);
            return Json(nullptr);
        });
        engine_.define("keys.type", [this](const Json& a) {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("keys.type takes text");
            const std::u16string text = strings::to_utf16(a[0].get<std::string>());
            for (usize i = 0; i < text.size(); ++i)
            {
                char32_t c = text[i];
                if (strings::is_high_surrogate(c) && i + 1 < text.size())
                    c = strings::from_surrogates(c, text[++i]);
                keys_.push_back({ ui::Key::Character, false, false, c });
            }
            return Json(nullptr);
        });
        engine_.define("clipboard.get", [this](const Json&) -> Json { return strings::to_utf8(window_->clipboard()); });
        engine_.define("clipboard.set", [this](const Json& a) {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("clipboard.set takes text");
            window_->set_clipboard(strings::to_utf16(a[0].get<std::string>()));
            return Json(nullptr);
        });
        engine_.define("ui.find", [this](const Json& a) -> Json {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("ui.find takes a widget path");
            const auto root = shown_root();
            if (!root || device_ == nullptr)
                return nullptr;
            auto w = root->first.find(a[0].get<std::string>());
            const render::Extent view = device_->extent();
            if (!w || !w->visible || view.width == 0 || view.height == 0)
                return nullptr;
            const f32 scale = root->second;
            const ui::Rect& r = w->rect();
            const f32 across = scale / static_cast<f32>(view.width);
            const f32 down = scale / static_cast<f32>(view.height);
            Json found { { "x", (r.x0 + r.x1) / 2 * across }, { "y", (r.y0 + r.y1) / 2 * down }, { "left", r.x0 * across }, { "top", r.y0 * down }, { "right", r.x1 * across }, { "bottom", r.y1 * down } };
            if (!w->enabled)
                found["disabled"] = true;
            if (const auto* b = dynamic_cast<const ui::widgets::Button*>(core::as_pointer(w)); b != nullptr && (b->toggle || b->kept_down))
                found["on"] = b->on || b->kept_down;
            if (const auto* b = dynamic_cast<const ui::widgets::Button*>(core::as_pointer(w)); b != nullptr && !b->text.empty())
                found["text"] = strings::to_utf8(b->text);
            if (const auto* t = dynamic_cast<const ui::widgets::Tickbox*>(core::as_pointer(w)); t != nullptr)
                found["on"] = t->ticked;
            if (const auto* e = dynamic_cast<const ui::widgets::EditBox*>(core::as_pointer(w)); e != nullptr)
                found["text"] = strings::to_utf8(e->text);
            if (const auto* l = dynamic_cast<const ui::widgets::Label*>(core::as_pointer(w)); l != nullptr)
                found["text"] = strings::to_utf8(l->text);
            if (const auto* d = dynamic_cast<const ui::widgets::Dropdown*>(core::as_pointer(w)); d != nullptr && d->selected() && *d->selected() < d->items.size())
                found["text"] = strings::to_utf8(d->items[*d->selected()]);
            if (const auto* t = dynamic_cast<const ui::widgets::ColumnTable*>(core::as_pointer(w)); t != nullptr)
            {
                Json rows = Json::array();
                for (const ui::widgets::TableRow& row : t->rows)
                {
                    Json cells = Json::array();
                    for (const std::u16string& cell : row.cells)
                        cells.push_back(strings::to_utf8(cell));
                    rows.push_back(std::move(cells));
                }
                found["rows"] = std::move(rows);
            }
            if (const auto* l = dynamic_cast<const ui::widgets::ListBox*>(core::as_pointer(w)); l != nullptr)
            {
                Json items = Json::array();
                for (const std::u16string& item : l->items)
                    items.push_back(strings::to_utf8(item));
                found["items"] = std::move(items);
                if (l->selected())
                    found["selected"] = *l->selected();
            }
            if (!w->tooltip.empty())
                found["tooltip"] = strings::to_utf8(w->tooltip);
            return found;
        });
        engine_.define("ui.hide", [this](const Json& a) {
            if (a.empty() || !a[0].is_boolean())
                throw std::invalid_argument("ui.hide takes whether the interface is hidden");
            park_of(park_).show_interface = !a[0].get<bool>();
            return Json(nullptr);
        });
        engine_.define("ui.hidden", [this](const Json&) { return Json(!park_of(park_).show_interface); });
        engine_.define("ui.text", [this](const Json& a) -> Json {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("ui.text takes a string key");
            if (front_ == nullptr)
                return nullptr;
            return strings::to_utf8(front_->assets.strings->get(a[0].get<std::string>()));
        });
        engine_.define("ui.children", [this](const Json& a) -> Json {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("ui.children takes a widget path");
            const auto root = shown_root();
            if (!root)
                return nullptr;
            const std::string path = a[0].get<std::string>();
            auto w = path.empty() ? std::optional<ui::Widget&>(root->first) : root->first.find(path);
            if (!w || !w->visible)
                return nullptr;
            Json names = Json::array();
            for (const auto& child : w->children())
                if (child->visible)
                    names.push_back(child->name());
            return names;
        });
        engine_.define("ui.tree", [this](const Json& a) -> Json {
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("ui.tree takes a widget path");
            const auto root = shown_root();
            if (!root)
                return nullptr;
            const std::string path = a[0].get<std::string>();
            const auto w = path.empty() ? std::optional<ui::Widget&>(root->first) : root->first.find(path);
            if (!w)
                return nullptr;
            return ui::dump_tree(&*w, path);
        });
        engine_.define("career.start", [this](const Json& a) {
            if (a.empty() || !a[0].is_number_integer() || a[0].get<i32>() < 0 || (a.size() > 1 && !a[1].is_number_integer()))
                throw std::invalid_argument("career.start takes a scenario's place in the list and a game");
            career_ = CareerRequest { .game = a.size() > 1 ? a[1].get<i32>() : 0, .scenario = a[0].get<usize>() };
            return Json(nullptr);
        });
        engine_.define("career.map", [this](const Json&) { return Json(park_ == nullptr && front_ != nullptr && front_->live->front->career_board().has_value()); });
        engine_.define("log", [this](const Json& a) {
            std::string line;
            for (const Json& v : a)
                line += std::format("{}{}", line.empty() ? "" : " ", v.is_string() ? v.get<std::string>() : v.dump());
            write(line, false);
            return Json(nullptr);
        });
        engine_.define("screenshot", [this](const Json& a) {
            if (!report_)
                screenshot_ = std::filesystem::path();
            else
            {
                std::string name = !a.empty() && a[0].is_string() ? a[0].get<std::string>() : "shot";
                // Only a plain file name: the script names the picture, not where it goes.
                std::ranges::replace_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_'; }, '_');
                screenshot_ = *report_ / std::format("{:02}_{}.png", ++shots_, name);
                write(std::format("screenshot {}", screenshot_->filename().string()), false);
            }
            return Json(nullptr);
        });
        engine_.define("record.start", [this](const Json& a) {
            const Json settings = a.empty() ? Json::object() : a[0];
            if (!settings.is_object())
                throw std::invalid_argument("record.start takes { path, fps, playbackFps, audio, size, developerWindows, hideInterface }");
            if (recording_ || record_start_)
                throw std::runtime_error("a recording already runs");
            const auto rate = [&](const char* key, u32 otherwise) {
                const u32 fps = settings.contains(key) ? settings[key].get<u32>() : otherwise;
                if (fps < 1 || fps > video::kMaxCaptureFps)
                    throw std::invalid_argument(std::format("record.start: {} goes from 1 to {}", key, video::kMaxCaptureFps));
                return fps;
            };
            RecordRequest r;
            r.settings.fps = rate("fps", r.settings.fps);
            r.settings.playback_fps = rate("playbackFps", r.settings.fps);
            r.settings.sound = settings.value("audio", r.settings.playback_fps == r.settings.fps);
            // Only a plain file name, as for screenshots.
            std::string name = settings.value("path", std::string("recording.mp4"));
            std::ranges::replace_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.'; }, '_');
            r.settings.path = report_ ? std::filesystem::absolute(*report_ / name) : std::filesystem::path(name);
            r.developer_windows = settings.value("developerWindows", false);
            r.hide_interface = settings.value("hideInterface", false);
            if (settings.contains("size"))
                r.size = render::Extent { settings["size"].at("width").get<u32>(), settings["size"].at("height").get<u32>() };
            write(std::format("record {}", r.settings.path.filename().string()), false);
            record_start_ = std::move(r);
            recorded_ = nullptr;
            return Json(nullptr);
        });
        engine_.define("record.stop", [this](const Json&) {
            record_stop_ = true;
            return Json(nullptr);
        });
        engine_.define("record.active", [this](const Json&) { return Json(recording_ || record_start_.has_value()); });
        engine_.define("record.result", [this](const Json&) { return recorded_; });
        engine_.define("ui.reloadLayout", [this](const Json& a) {
            LayoutReload asked;
            if (!a.empty() && a[0].is_object())
            {
                for (const auto& [file, text] : a[0].items())
                {
                    if (!text.is_string())
                        throw std::invalid_argument("ui.reloadLayout takes { file name: its text }");
                    // Only a plain file name, as for screenshots.
                    std::string name = file;
                    std::ranges::replace_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.'; }, '_');
                    asked.files.emplace_back(std::move(name), text.get<std::string>());
                }
            }
            layout_reload_ = std::move(asked);
            return Json(nullptr);
        });
        engine_.define("ui.layoutInspector", [this](const Json&) -> Json {
            if (layout_inspector_ == nullptr)
                return nullptr;
            Json shown { { "part", ui::layout_parts()[layout_inspector_->part] }, { "hovered", layout_inspector_->hovered_told }, { "picked", layout_inspector_->picked_told }, { "parts", Json::array() } };
            if (!layout_inspector_->problem.empty())
                shown["problem"] = layout_inspector_->problem;
            for (usize i = 0; i < ui::layout_parts().size(); ++i)
                shown["parts"].push_back({ { "name", ui::layout_parts()[i] }, { "built", static_cast<bool>(layout_inspector_->builds_alone[i]) } });
            return shown;
        });
        engine_.define("ui.layoutResult", [this](const Json&) { return layout_reloaded_; });
        engine_.define("args", [this](const Json&) { return Json(args_); });
        engine_.define("report", [this](const Json& a) {
            if (a.size() < 2 || !a[0].is_string() || !a[1].is_string())
                throw std::invalid_argument("report takes a file name and its text");
            if (!report_)
                return Json(false);
            // Only a plain file name, as for screenshots.
            std::string name = a[0].get<std::string>();
            std::ranges::replace_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.'; }, '_');
            std::ofstream(*report_ / name, std::ios::binary) << a[1].get<std::string>();
            return Json(true);
        });
        engine_.define("quit", [this](const Json& a) {
            quit_ = a.empty() || !a[0].is_number() ? 0 : a[0].get<i32>();
            return Json(nullptr);
        });
        engine_.define("park.open", [this](const Json& a) {
            if (a.empty() || !a[0].is_string() || (a.size() > 1 && !a[1].is_object()))
                throw std::invalid_argument("park.open takes a path in the game's folder and optional settings");
            open_ = ParkRequest { .path = a[0].get<std::string>(), .sandbox = a.size() < 2 || a[1].value("sandbox", true), .designer = a.size() > 1 && a[1].value("designer", false) };
            return Json(nullptr);
        });
        engine_.define("render.live", [this](const Json&) -> Json {
            if (device_ == nullptr)
                throw std::runtime_error("no device");
            const render::FrameStats stats = device_->stats();
            return { { "buffers", stats.buffers }, { "pipelines", stats.pipelines }, { "textures", stats.textures } };
        });
        engine_.define("park.advance", [this](const Json& a) {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            advance_ += std::max(0.0f, number(&a, 0));
            return Json(nullptr);
        });
        engine_.define("park.loaded", [this](const Json&) { return Json(park_ != nullptr); });
        engine_.define("park.cash", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            return park_->park.cash ? Json(park_->park.cash->value) : Json(nullptr);
        });
        engine_.define("tutorial.step", [this](const Json&) -> Json {
            const park::ParkScene& scene = park_of(park_);
            const auto guide = scene.desktop->root().find_as<ui::screens::tutorial::TutorialGuide>(park::kGuideName);
            if (!guide || guide->step() >= guide->steps())
                return nullptr;
            const save::model::TutorialStep& step = guide->script().steps[guide->step()];
            // A key standing for several widgets gives the path of the first one shown, one that takes the pointer
            // first, so scripts can click it.
            const ui::Widget& root = scene.desktop->root();
            const auto key_of = [&](std::string_view game_path) -> Json {
                const auto place = ui::screens::tutorial::control_place(game_path);
                if (!place)
                    return nullptr;
                const ui::Widget* picked = nullptr;
                ui::screens::tutorial::each_control(root, place->key, [&](const ui::Widget& w) {
                    bool shown = true;
                    for (const ui::Widget* p = &w; p != nullptr && p != &root; p = p->parent())
                        shown = shown && p->visible;
                    if (shown && (picked == nullptr || (!picked->takes_pointer() && w.takes_pointer())))
                        picked = &w;
                });
                if (picked == nullptr)
                    return std::string(place->key);
                std::string path;
                for (const ui::Widget* p = picked; p != nullptr && p != &root; p = p->parent())
                    path = path.empty() ? std::string(p->name()) : std::format("{}/{}", p->name(), path);
                return path;
            };
            static constexpr std::array kKinds { "unknown", "opened", "closed", "pressed", "placed", "shown" };
            Json waits = Json::array();
            for (const save::model::TutorialTrigger& t : step.triggers)
                waits.push_back({ { "kind", kKinds[std::to_underlying(t.kind)] }, { "key", key_of(t.target) } });
            Json usable = Json::array();
            for (const auto* list : { &guide->script().allowed, &step.allowed })
                for (const save::model::TutorialAllowed& a : *list)
                    usable.push_back(key_of(a.target));
            const ui::Desktop& desktop = *scene.desktop;
            return Json { { "index", guide->step() },
                          { "count", guide->steps() },
                          { "continue", guide->continue_button().visible },
                          { "waits", std::move(waits) },
                          { "usable", std::move(usable) },
                          { "flashing", step.flashing.empty() ? Json(nullptr) : key_of(step.flashing) },
                          { "limited", desktop.limit.has_value() },
                          { "parkView", desktop.limit && desktop.limit->park_view },
                          { "trackTiles", step.track_tiles ? Json { { "col0", step.track_tiles->x0 }, { "row0", step.track_tiles->y0 }, { "col1", step.track_tiles->x1 }, { "row1", step.track_tiles->y1 } } : Json(nullptr) } };
        });
        engine_.define("tutorial.close", [this](const Json&) {
            if (auto guide = park_of(park_).desktop->root().find(park::kGuideName))
                guide->close();
            return Json(nullptr);
        });
        engine_.define("park.cheatsUsed", [this](const Json&) { return Json(park_of(park_).park.cheats_used); });
        engine_.define("park.fingerprint", [this](const Json&) -> Json {
            const park::ParkScene& scene = park_of(park_);
            const simulation::park::ParkState& p = scene.park;
            // As text: script numbers keep only 53 bits.
            return Json { { "tick", scene.sim.tick }, { "simulation", std::format("{:016x}", simulation::fingerprint(&scene.sim)) }, { "time", std::format("{:08x}", std::bit_cast<u32>(p.time)) }, { "day", std::format("{:08x}", std::bit_cast<u32>(scene.day_clock.time)) }, { "cash", p.cash ? Json(p.cash->value) : Json() }, { "rating", p.rating ? Json(*p.rating) : Json() }, { "guests", p.guests }, { "weather", std::to_underlying(p.weather) } };
        });
        engine_.define("park.ledger", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto& ledger = park_->park_model.finance.ledger;
            const save::model::LedgerPeriod l = ledger.empty() ? save::model::LedgerPeriod { } : ledger.front();
            return { { "landPurchase", l.land_purchase }, { "landscaping", l.landscaping }, { "rideConstruction", l.ride_construction }, { "research", l.research }, { "marketing", l.marketing } };
        });
        engine_.define("park.campaigns", [this](const Json&) -> Json {
            const park::ParkScene& scene = park_of(park_);
            Json out = Json::array();
            for (const save::model::Campaign& c : scene.park_model.campaigns)
            {
                const auto ride = c.attraction ? std::ranges::find(scene.rides.rides, *c.attraction, [](const save::model::Ride& r) { return r.base.id; }) : scene.rides.rides.end();
                out.push_back({ { "kind", kCampaignKinds[std::to_underlying(c.kind)] }, { "ride", ride != scene.rides.rides.end() ? Json(ride - scene.rides.rides.begin()) : Json(nullptr) }, { "start", c.start }, { "end", c.end }, { "weeksLeft", simulation::park::campaign_weeks_left(&c, scene.park.time) } });
            }
            return out;
        });
        engine_.define("park.startCampaign", [this](const Json& a) -> Json {
            park::ParkScene& scene = park_of(park_);
            const auto kind = !a.empty() && a[0].is_string() ? std::ranges::find(kCampaignKinds, a[0].get<std::string>()) : kCampaignKinds.end();
            if (kind == kCampaignKinds.end() || a.size() < 2 || a.size() > 3 || !a[1].is_number_integer() || (a.size() == 3 && !a[2].is_number_integer()))
                throw std::invalid_argument("park.startCampaign takes a kind (\"parkVouchers\", \"advertising\" or \"attractionVouchers\"), weeks, and for attraction vouchers a ride's index");
            simulation::park::CampaignOrder order { .kind = static_cast<save::model::CampaignKind>(kind - kCampaignKinds.begin()), .weeks = a[1].get<i32>() };
            if (a.size() == 3)
            {
                const auto ride = a[2].get<i64>();
                if (ride < 0 || static_cast<usize>(ride) >= scene.rides.rides.size())
                    throw std::invalid_argument("park.startCampaign: no ride with that index");
                order.attraction = scene.rides.rides[static_cast<usize>(ride)].base.id;
            }
            const usize had = scene.park_model.campaigns.size();
            return Json(apply_now(&scene, simulation::actions::StartCampaign { .order = order }) && scene.park_model.campaigns.size() > had);
        });
        engine_.define("park.admitted", [this](const Json&) -> Json {
            const auto* turnstile = park_of(park_).sim.registry.ctx().find<simulation::Turnstile>();
            return Json(turnstile != nullptr ? std::ranges::fold_left(turnstile->in, u32 { 0 }, std::plus { }) : 0);
        });
        engine_.define("park.coupons", [this](const Json&) -> Json {
            const entt::registry& r = park_of(park_).sim.registry;
            const auto* used = r.ctx().find<simulation::CouponsUsed>();
            usize entry = 0, rides = 0;
            for (const auto [e, coupon] : r.view<const simulation::Coupon>(entt::exclude<simulation::Left>).each())
                ++(coupon.ride ? rides : entry);
            return { { "held", entry }, { "heldForRides", rides }, { "usedForEntry", used != nullptr ? used->entries : 0 }, { "usedForRides", used != nullptr ? used->rides : 0 } };
        });
        engine_.define("park.research", [this](const Json&) -> Json {
            const park::ParkScene& scene = park_of(park_);
            const simulation::Research& r = scene.research;
            // Items are told by their symbols, which a park saved and opened again keeps.
            const auto symbol = [&](u64 id) -> Json {
                const auto entry = std::ranges::find(scene.park_model.content.entries, id, &save::model::AssetRequirement::id);
                return entry != scene.park_model.content.entries.end() ? Json(entry->symbol) : Json(nullptr);
            };
            Json invented = Json::array();
            for (const u64 id : r.invented)
                invented.push_back(symbol(id));
            Json next = Json::array();
            if (scene.research_items)
            {
                for (const simulation::ResearchItem& i : simulation::research_preview(&r, *scene.research_items, ui::screens::management::kComingPerArea))
                    next.push_back(symbol(i.id));
            }
            return { { "budget", r.budget.value }, { "spent", r.spent.value }, { "current", r.current ? symbol(*r.current) : Json(nullptr) }, { "invented", std::move(invented) }, { "inventedAt", r.invented_at }, { "focus", r.focus ? symbol(*r.focus) : Json(nullptr) }, { "next", std::move(next) }, { "left", scene.research_items ? Json(scene.research_items->size()) : Json(nullptr) }, { "priorities", r.priorities } };
        });
        engine_.define("park.focusResearch", [this](const Json& a) -> Json {
            if (a.size() != 1 || !(a[0].is_string() || a[0].is_null()))
                throw std::invalid_argument("park.focusResearch takes the symbol of an item left to research, or null to end the focus");
            park::ParkScene& scene = park_of(park_);
            if (!scene.research_items)
                return Json(false);
            if (a[0].is_null())
                return Json(apply_now(&scene, simulation::actions::FocusResearch { }).has_value());
            const auto item = std::ranges::find_if(*scene.research_items, [&](const simulation::ResearchItem& i) {
                const auto entry = std::ranges::find(scene.park_model.content.entries, i.id, &save::model::AssetRequirement::id);
                return entry != scene.park_model.content.entries.end() && entry->symbol == a[0].get<std::string>();
            });
            return Json(item != scene.research_items->end() && apply_now(&scene, simulation::actions::FocusResearch { .item = item->id }));
        });
        engine_.define("park.setResearch", [this](const Json& a) -> Json {
            if (a.empty() || a.size() > 2 || !a[0].is_number_integer() || a[0].get<i64>() < 0 || (a.size() == 2 && !a[1].is_array()))
                throw std::invalid_argument("park.setResearch takes a monthly budget in hundredths and optional priorities");
            park::ParkScene& scene = park_of(park_);
            (void)apply_now(&scene, simulation::actions::SetResearchBudget { .per_month = units::Money { a[0].get<i64>() } });
            const std::vector<f32> weights = a.size() == 2 ? a[1].get<std::vector<f32>>() : std::vector<f32> { };
            for (usize area = 0; area < weights.size(); ++area)
                (void)apply_now(&scene, simulation::actions::SetResearchPriority { .area = area, .weight = weights[area] });
            return Json(nullptr);
        });
        engine_.define("park.history", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const save::model::Finance& m = park_->park_model.finance;
            const save::model::Park& g = park_->park_model.park;
            Json ledger = Json::array();
            Json billboards = Json::array();
            for (const save::model::LedgerPeriod& period : m.ledger)
            {
                ledger.push_back(period.raw_sum());
                billboards.push_back(period.billboards.value_or(0));
            }
            return { { "cashLessLoan", m.cash_less_loan.samples }, { "companyValue", m.company_value.samples }, { "parkValue", m.park_value.samples }, { "income", m.income.samples },  { "expenditure", m.expenditure.samples }, { "weeklyProfit", m.weekly_profit.samples },
                     { "rating", g.park_rating.samples },          { "guests", g.guests_in_park.samples },      { "intake", g.guest_intake.samples },  { "ledger", std::move(ledger) }, { "billboards", std::move(billboards) },  { "ledgerMonth", park_->ledger_month ? Json(*park_->ledger_month) : Json(nullptr) } };
        });
        engine_.define("park.loan", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            return Json(park_->park.loan.value);
        });
        engine_.define("park.setCash", [this](const Json& a) -> Json {
            if (park_ == nullptr || !park_->park.cash)
                throw std::runtime_error("no park with money is open");
            if (a.size() != 1 || !a[0].is_number_integer())
                throw std::invalid_argument("park.setCash takes hundredths of the currency");
            (void)apply_now(park_, simulation::actions::SetParkValues { .cash = units::Money { a[0].get<i64>() } });
            return Json(nullptr);
        });
        engine_.define("park.setEntranceFee", [this](const Json& a) -> Json {
            if (a.size() != 1 || !a[0].is_number_integer() || a[0].get<i64>() < 0 || a[0].get<i64>() > std::numeric_limits<i32>::max())
                throw std::invalid_argument("park.setEntranceFee takes hundredths of the currency");
            (void)apply_now(&park_of(park_), simulation::actions::SetParkValues { .entrance_fee = units::Money { a[0].get<i64>() } });
            return Json(nullptr);
        });
        engine_.define("park.setTime", [this](const Json& a) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            if (a.size() != 1 || !a[0].is_number())
                throw std::invalid_argument("park.setTime takes a fraction of a day from midnight");
            (void)apply_now(park_, simulation::actions::SetParkValues { .time_of_day = a[0].get<f32>() });
            return Json(nullptr);
        });
        engine_.define("park.setDayMode", [this](const Json& a) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto named = a.size() == 1 && a[0].is_string() ? std::ranges::find(kDayModes, a[0].get<std::string>()) : kDayModes.end();
            if (named == kDayModes.end())
                throw std::invalid_argument("park.setDayMode takes \"hours\", \"day\" or \"night\"");
            (void)apply_now(park_, simulation::actions::SetDayMode { .mode = static_cast<simulation::DayMode>(named - kDayModes.begin()) });
            return Json(nullptr);
        });
        engine_.define("park.dayClock", [this](const Json&) -> Json {
            const simulation::DayClock& clock = park_of(park_).day_clock;
            return Json { { "time", clock.time }, { "shown", clock.shown }, { "mode", kDayModes[std::to_underlying(clock.mode)] } };
        });
        engine_.define("park.guests", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto& registry = park_->sim.registry;
            return Json(std::ranges::distance(registry.view<const simulation::Visitor>(entt::exclude<simulation::Left>)));
        });
        engine_.define("park.gates", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            // The path tiles under the park's entrances.
            Json tiles = Json::array();
            if (const auto* under = park_->sim.registry.ctx().find<simulation::EntrancePaths>())
                for (const simulation::NodeId n : under->nodes)
                    tiles.push_back({ { "col", park_->sim.paths.nodes()[n.value].tile.col }, { "row", park_->sim.paths.nodes()[n.value].tile.row } });
            return tiles;
        });
        engine_.define("park.spawns", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            // The path tiles guests appear on and walk off from.
            Json tiles = Json::array();
            for (const auto [e, spawn] : park_->sim.registry.view<const simulation::GuestSpawn>().each())
                tiles.push_back({ { "col", park_->sim.paths.nodes()[spawn.node.value].tile.col }, { "row", park_->sim.paths.nodes()[spawn.node.value].tile.row } });
            return tiles;
        });
        engine_.define("park.dropParties", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            // The park's own walkable tiles, not its queues nor the road out to the gate.
            const save::model::TerrainGrid& g = park_->grid;
            std::vector<simulation::NodeId> spots;
            const auto& nodes = park_->sim.paths.nodes();
            for (u32 n = 0; n < nodes.size(); ++n)
                if (const auto& t = nodes[n].tile; !nodes[n].queue && !nodes[n].removed && g.contains(t.col, t.row) && rct3::park::owned_outright(&g.at(t.col, t.row)))
                    spots.push_back(simulation::NodeId { n });
            if (spots.empty())
                return Json::array();
            auto dice = random::seeded({ static_cast<u64>(a.size() > 1 ? number(&a, 1) : 1) });
            Json dropped = Json::array();
            for (auto n = static_cast<i32>(number(&a, 0)); n > 0; --n)
            {
                const auto spot = spots[random::below(&dice, spots.size())];
                const auto party = simulation::admit_party(&park_->sim, &dice, spot);
                dropped.push_back({ { "col", nodes[spot.value].tile.col }, { "row", nodes[spot.value].tile.row }, { "guests", party.size() } });
            }
            return dropped;
        });
        engine_.define("park.pathItems", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            Json items = Json::array();
            for (const auto [e, item] : park_->sim.registry.view<const simulation::PathItem>().each())
            {
                Json one { { "object", item.object }, { "kind", kPathItemKinds.at(std::to_underlying(item.kind)) }, { "broken", item.broken } };
                if (const auto* setup = park_->sim.registry.try_get<simulation::ItemSetup>(e))
                    one["setup"] = { { "name", setup->name }, { "music", setup->music }, { "volume", setup->volume }, { "playing", setup->playing } };
                items.push_back(std::move(one));
            }
            return items;
        });
        engine_.define("park.passport", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto* rules = park_->sim.registry.ctx().find<simulation::PassportRules>();
            Json gifts = Json::array();
            for (const rct3::park::CarriedKind* g : simulation::passport_gifts(&park_->carried))
                gifts.push_back(g->symbol);
            return { { "stampsForGift", rules != nullptr ? rules->stamps_for_gift : 0 }, { "gift", rules != nullptr ? rules->gift : std::string { } }, { "gifts", std::move(gifts) } };
        });
        engine_.define("park.setPassport", [this](const Json& a) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto stamps = static_cast<i64>(number(&a, 0));
            if (stamps < 1 || std::cmp_greater(stamps, simulation::kTuning.surroundings.most_stamps))
                return Json(false);
            return Json(apply_now(park_, simulation::actions::SetPassportRules { .stamps = static_cast<u32>(stamps), .gift = a.size() > 1 && a[1].is_string() ? a[1].get<std::string>() : std::string { } }).has_value());
        });
        engine_.define("park.showObject", [this](const Json& a) -> Json {
            (void)number(&a, 0);
            // Read whole: looks-only objects' ids are past what a float holds exactly.
            park_of(park_).prop_requested = a[0].get<u64>();
            return Json(nullptr);
        });
        engine_.define("park.litter", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            Json pieces = Json::array();
            const auto& g = park_->grid;
            for (const auto [e, piece] : park_->sim.registry.view<const simulation::Litter>().each())
                if (piece.node.value < park_->sim.paths.nodes().size())
                {
                    // The middle of its tile, in tiles as people's places are.
                    const glm::vec3 at = park_->sim.paths.centre(piece.node);
                    pieces.push_back({ { "col", (at.x - g.origin_x) / g.tile_size_x }, { "row", (at.z - g.origin_z) / g.tile_size_z }, { "sick", piece.vomit } });
                }
            return pieces;
        });
        engine_.define("park.wildBirds", [this](const Json&) -> Json {
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            Json birds = Json::array();
            const auto& g = park_->grid;
            for (const auto [e, bird, pose] : park_->sim.registry.view<const simulation::WildBird, const simulation::Pose>().each())
            {
                const auto* target = bird.guest != entt::null ? park_->sim.registry.try_get<simulation::Pose>(bird.guest) : nullptr;
                birds.push_back({ { "kind", bird.kind == simulation::BirdKind::Duck ? "duck" : "gull" }, { "col", (pose.position.x - g.origin_x) / g.tile_size_x }, { "row", (pose.position.z - g.origin_z) / g.tile_size_z }, { "height", pose.position.y }, { "resting", bird.job == simulation::BirdJob::Resting }, { "attacking", bird.guest != entt::null }, { "toGuest", target != nullptr ? Json(glm::distance(pose.position, target->position)) : Json() } });
            }
            for (const auto [e, fish, pose] : park_->sim.registry.view<const simulation::WildFish, const simulation::Pose>().each())
            {
                constexpr std::array<std::string_view, 3> kFish { "mackerel", "ray", "shark" };
                birds.push_back({ { "kind", kFish[static_cast<usize>(fish.kind)] }, { "col", (pose.position.x - g.origin_x) / g.tile_size_x }, { "row", (pose.position.z - g.origin_z) / g.tile_size_z }, { "height", pose.position.y }, { "resting", false }, { "attacking", false } });
            }
            return birds;
        });
        engine_.define("park.breakPathItems", [this](const Json&) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            usize broke = 0;
            for (auto [e, item] : park_->sim.registry.view<simulation::PathItem>().each())
                if (!item.broken && simulation::breakable(item.kind))
                {
                    item.broken = true;
                    ++broke;
                }
            return Json(broke);
        });
        engine_.define("park.tireGuests", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            usize tired = 0;
            for (auto [e, mood] : park_->sim.registry.view<simulation::Mood>(entt::exclude<simulation::Staff>).each())
            {
                mood.energy.value = std::clamp(static_cast<f32>(number(&a, 0)), 0.0f, 1.0f);
                ++tired;
            }
            return Json(tired);
        });
        engine_.define("park.setGuestCash", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            usize set = 0;
            for (auto [e, wallet] : park_->sim.registry.view<simulation::Wallet>(entt::exclude<simulation::Staff>).each())
            {
                wallet.cash.value = std::max<i64>(static_cast<i64>(number(&a, 0)), 0);
                ++set;
            }
            return Json(set);
        });
        engine_.define("park.hungerGuests", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            usize set = 0;
            for (auto [e, needs] : park_->sim.registry.view<simulation::Needs>(entt::exclude<simulation::Staff>).each())
            {
                needs.hunger.value = std::clamp(static_cast<f32>(number(&a, 0)), 0.0f, 1.0f);
                needs.thirst.value = std::clamp(static_cast<f32>(number(&a, 1)), 0.0f, 1.0f);
                ++set;
            }
            return Json(set);
        });
        engine_.define("park.dropLitter", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const simulation::PathNetwork& paths = park_->sim.paths;
            const glm::vec3 middle { paths.origin.x + (static_cast<f32>(number(&a, 0)) + 0.5f) * paths.tile_size, 0, paths.origin.y + (static_cast<f32>(number(&a, 1)) + 0.5f) * paths.tile_size };
            const auto at = paths.nearest(middle);
            if (!at)
                return Json(false);
            for (i32 i = 0; i < std::clamp(static_cast<i32>(number(&a, 2)), 1, 50); ++i)
                park_->sim.registry.emplace<simulation::Litter>(park_->sim.registry.create(), simulation::Litter { .node = *at });
            return Json(true);
        });
        engine_.define("debug.open", [this](const Json&) {
            park_of(park_).debug_tab_asked = true;
            return Json(nullptr);
        });
        engine_.define("debug.use", [this](const Json& a) -> Json {
            const auto named = a.empty() || !a[0].is_string() ? park::kDebugToolNames.end() : std::ranges::find(park::kDebugToolNames, a[0].get<std::string>());
            if (named == park::kDebugToolNames.end() || front_ == nullptr)
                throw std::invalid_argument("debug.use takes the name of a Debug tab tool, such as \"add_money\", and an amount, with a park open");
            const auto tool = static_cast<park::DebugTool>(named - park::kDebugToolNames.begin());
            return Json(park::use_debug_tool(device_, &park_of(park_), &front_->assets, tool, a.size() > 1 ? static_cast<i64>(number(&a, 1)) : 0));
        });
        engine_.define("park.dryFlowerBeds", [this](const Json&) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const auto beds = park_->sim.registry.view<simulation::FlowerBed>();
            for (auto [e, bed] : beds.each())
                bed.water = 0;
            return Json(beds.size());
        });
        engine_.define("park.addHandyman", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (park_ == nullptr)
                throw std::runtime_error("no park is open");
            const simulation::PathNetwork& paths = park_->sim.paths;
            const glm::vec3 middle { paths.origin.x + (static_cast<f32>(number(&a, 0)) + 0.5f) * paths.tile_size, 0, paths.origin.y + (static_cast<f32>(number(&a, 1)) + 0.5f) * paths.tile_size };
            const auto at = paths.nearest(middle);
            if (!at)
                return Json(false);
            auto& r = park_->sim.registry;
            const entt::entity e = r.create();
            r.emplace<simulation::Staff>(e, simulation::StaffRole::Handyman);
            simulation::start_walking(&park_->sim, e, *at);
            return Json(true);
        });
        engine_.define("park.postMessage", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            park::ParkScene& park = park_of(park_);
            if (a.empty() || !a[0].is_string())
                throw std::invalid_argument("park.postMessage takes a text key, and may take a ride's place in rides.list() and a tab number");
            simulation::park::ParkMessage message { .text_key = a[0].get<std::string>() };
            if (a.size() > 1 && a[1].is_number_unsigned() && a[1].get<usize>() < park.rides.rides.size())
                message.subject = park.rides.rides[a[1].get<usize>()].base.id;
            if (a.size() > 2 && a[2].is_number_integer())
                message.panel = a[2].get<i32>();
            simulation::park::post(&park.park.messages, std::move(message));
            return Json(nullptr);
        });
        engine_.define("park.messages", [this](const Json&) {
            Json out = Json::array();
            for (const simulation::park::ParkMessage& m : park_of(park_).park.messages.list)
            {
                Json message = { { "key", m.text_key }, { "name", m.subject_name } };
                if (m.award)
                    message["award"] = *m.award;
                out.push_back(std::move(message));
            }
            return out;
        });
        engine_.define("park.displays", [this](const Json&) {
            const park::ParkFireworks& fireworks = park_of(park_).fireworks;
            Json out = Json::array();
            for (usize i = 0; i < fireworks.displays.size(); ++i)
            {
                const particles::Display& d = fireworks.displays[i];
                const auto running = std::ranges::find(fireworks.playing, i, &park::ParkFireworks::Playing::display);
                const bool playing = running != fireworks.playing.end();
                const particles::ShotKind kind = particles::main_kind(&d);
                out.push_back(
                    { { "name", d.name },
                      { "kind",
                        kind == particles::ShotKind::WaterJet    ? "water"
                            : kind == particles::ShotKind::Laser ? "lasers"
                                                                 : "fireworks" },
                      { "length", particles::display_seconds(&d) },
                      { "music", d.music_file },
                      { "months", d.months },
                      { "start", d.start_minutes },
                      { "launchers", d.launchers.size() },
                      { "shots", d.shots.size() },
                      { "lasers", std::ranges::count(d.shots, particles::ShotKind::Laser, &particles::Shot::kind) },
                      { "drawings", std::ranges::count_if(d.shots, [](const particles::Shot& s) { return s.laser && s.laser->look == particles::LaserLook::Drawing; }) },
                      { "aimed", std::ranges::count_if(d.launchers, [](const particles::Launcher& l) { return l.aim.elevation.value != 0 || l.aim.angle.value != 0; }) },
                      { "keyed", std::ranges::count_if(d.launchers, [](const particles::Launcher& l) { return !l.keys.empty(); }) },
                      { "moving", std::ranges::count_if(d.launchers, [](const particles::Launcher& l) { return std::ranges::any_of(l.keys, [&](const particles::AimKey& k) { return k.aim.elevation.value != l.keys.front().aim.elevation.value || k.aim.angle.value != l.keys.front().aim.angle.value; }); }) },
                      { "playing", playing },
                      { "played", fireworks.played_today[i] != 0 },
                      { "seconds", playing ? running->run.seconds : 0.0f },
                      { "shining", playing ? std::ranges::count(fireworks.lasers, i, &park::ParkFireworks::Shining::display) : 0 },
                      { "spots", playing ? fireworks.spots.size() : 0 } });
                if (playing)
                {
                    const save::model::TerrainGrid& g = grid_of(park_);
                    const glm::vec3 c = running->centre;
                    out.back()["centre"] = { { "col", (c.x - g.origin_x) / g.tile_size_x }, { "row", (c.z - g.origin_z) / g.tile_size_z } };
                    Json tubes = Json::array();
                    for (const rct3::park::object::PlacedEffect& t : park::park_display_tubes(&park_of(park_), i))
                        tubes.push_back({ { "col", (t.position.x - g.origin_x) / g.tile_size_x }, { "row", (t.position.z - g.origin_z) / g.tile_size_z }, { "up", t.position.y }, { "way", { t.axes[1].x, t.axes[1].y, t.axes[1].z } } });
                    out.back()["tubes"] = tubes;
                    // The middle of the pictures drawing lasers leave, to look at.
                    if (!fireworks.spots.empty())
                    {
                        glm::vec3 sum { 0.0f };
                        for (const park::ParkFireworks::Spot& spot : fireworks.spots)
                            sum += spot.at;
                        const glm::vec3 m = sum / static_cast<f32>(fireworks.spots.size());
                        out.back()["picture"] = { { "col", (m.x - g.origin_x) / g.tile_size_x }, { "row", (m.z - g.origin_z) / g.tile_size_z } };
                    }
                }
            }
            return out;
        });
        engine_.define("park.shows", [this](const Json&) {
            const park::ParkScene& scene = park_of(park_);
            Json out = Json::array();
            for (const save::model::RideShow& show : scene.shows)
            {
                const auto ride = std::ranges::find(scene.rides.rides, show.ride, [](const save::model::Ride& r) { return r.base.id; });
                if (ride == scene.rides.rides.end())
                    continue;
                const auto index = static_cast<usize>(ride - scene.rides.rides.begin());
                Json tricks = Json::array();
                f32 seconds = 0;
                for (const u32 t : show.order)
                    if (t < show.tricks.size())
                    {
                        tricks.push_back(show.tricks[t].name);
                        seconds += show.tricks[t].seconds;
                    }
                const entt::entity e = index < scene.ride_entities.size() ? scene.ride_entities[index] : entt::null;
                const auto* cycle = e != entt::null ? scene.sim.registry.try_get<simulation::CycleRide>(e) : nullptr;
                const std::optional<f32> into = cycle != nullptr ? simulation::seconds_into_cycle(cycle) : std::nullopt;
                const auto moment = into ? rct3::park::ride::show_moment(&show, *into) : std::nullopt;
                out.push_back({ { "ride", index }, { "name", ride->base.name }, { "tricks", std::move(tricks) }, { "seconds", seconds }, { "running", into.has_value() }, { "into", into.value_or(0.0f) }, { "trick", moment ? Json(show.tricks[moment->trick].name) : Json(nullptr) } });
            }
            return out;
        });
        engine_.define("park.startDisplay", [this](const Json& a) {
            if (front_ == nullptr)
                throw std::runtime_error("no park is open");
            return Json(park::use_debug_tool(device_, &park_of(park_), &front_->assets, park::DebugTool::StartDisplay, a.empty() ? 0 : a[0].get<i64>()) > 0);
        });
        engine_.define("park.stopDisplay", [this](const Json&) {
            if (front_ == nullptr)
                throw std::runtime_error("no park is open");
            (void)park::use_debug_tool(device_, &park_of(park_), &front_->assets, park::DebugTool::StopDisplay, 0);
            return Json();
        });
        engine_.define("park.date", [this](const Json&) { return Json(park_of(park_).park.time); });
        engine_.define("park.setDate", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (a.size() != 1 || !a[0].is_number())
                throw std::invalid_argument("park.setDate takes calendar units");
            park_of(park_).park.time = a[0].get<f32>();
            return Json(nullptr);
        });
        engine_.define("park.levelsWon", [this](const Json&) { return Json(park_of(park_).levels_won); });
        engine_.define("park.givePrize", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (a.size() != 1 || !a[0].is_number_integer())
                throw std::invalid_argument("park.givePrize takes a prize number");
            park::ParkScene& scene = park_of(park_);
            simulation::give_prize(&scene.park, &scene.park_model.finance, &scene.ledger_month, &scene.grid, &scene.research, a[0].get<i32>());
            scene.prizes.emplace_back(simulation::prize_message(a[0].get<i32>()));
            scene.map.stale = true;
            return Json(nullptr);
        });
        engine_.define("park.setTemperature", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            if (a.size() != 1 || !a[0].is_number())
                throw std::invalid_argument("park.setTemperature takes degrees");
            park_of(park_).park.temperature = units::Degrees { a[0].get<f32>() };
            return Json(nullptr);
        });
        engine_.define("park.weather", [this](const Json&) { return Json(save::model::to_string(park_of(park_).park.weather)); });
        engine_.define("park.setWeather", [this](const Json& a) -> Json {
            for (i32 raw = 0; a.size() == 1 && a[0].is_string() && raw <= 6; ++raw)
                if (const save::model::WeatherType w = save::model::weather_type_from(raw); a[0].get<std::string>() == save::model::to_string(w))
                {
                    (void)apply_now(&park_of(park_), simulation::actions::SetParkValues { .weather = w });
                    return Json(nullptr);
                }
            throw std::invalid_argument("park.setWeather takes the name of a weather, such as \"light rain\"");
        });
        engine_.define("park.weatherLook", [this](const Json&) {
            const park::ParkScene& p = park_of(park_);
            const rct3::park::WeatherLook& look = p.weather_look;
            return Json { { "rain", look.rain }, { "gloom", look.gloom }, { "flash", look.flash }, { "forecast", p.park.forecast ? save::model::to_string(*p.park.forecast) : "" }, { "climate", p.park.climate }, { "temperature", p.park.temperature ? p.park.temperature->value : 0.0f } };
        });
        engine_.define("park.vipGoals", [this](const Json&) {
            Json out = Json::array();
            for (const save::model::Condition& c : park_of(park_).park_model.objectives.conditions)
                if (c.vip)
                    out.push_back({ { "level", c.difficulty }, { "who", c.vip->who }, { "next", c.vip->next_visit }, { "months", c.vip->months_to_stay }, { "met", c.vip->met }, { "toldMonth", c.vip->warned_month }, { "wishes", c.vip->wishes }, { "started", c.vip->started } });
            return out;
        });
        engine_.define("park.goals", [this](const Json&) {
            const park::ParkScene& scene = park_of(park_);
            const auto& conditions = scene.park_model.objectives.conditions;
            Json out = Json::array();
            for (usize i = 0; i < conditions.size(); ++i)
            {
                const save::model::Condition& c = conditions[i];
                const simulation::GoalReading reading = i < scene.goal_readings.size() ? scene.goal_readings[i] : simulation::GoalReading { };
                const std::optional<f64> target = c.coaster ? std::optional<f64>(c.coaster->value) : c.value ? std::optional<f64>(static_cast<f64>(*c.value)) : std::nullopt;
                out.push_back(
                    { { "level", c.difficulty },
                      { "objective", c.objective_id },
                      { "kind", c.class_name },
                      { "judged", simulation::judged(c.kind) },
                      { "target", target ? Json(*target) : Json(nullptr) },
                      { "atMost", c.coaster ? (c.coaster->flags & save::model::CoasterTarget::kAtMost) != 0 : !c.greater_than.value_or(true) },
                      { "rides", c.coaster ? c.coaster->rides : 0 },
                      { "figure", c.coaster ? Json(c.coaster->flags & save::model::CoasterTarget::kFigure) : Json(nullptr) },
                      { "months", c.months_to_hold },
                      { "now", reading.now ? Json(*reading.now) : Json(nullptr) },
                      { "met", reading.met },
                      { "completed", c.completed },
                      { "challenge", c.challenge ? Json(*c.challenge) : Json(nullptr) },
                      { "species", c.animals ? c.animals->species : std::string { } } });
            }
            return out;
        });
        engine_.define("park.vips", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const auto& r = park.sim.registry;
            Json out = Json::array();
            for (const auto [e, vip, visitor] : r.view<const simulation::Vip, const simulation::Visitor>().each())
            {
                const auto shown = std::ranges::find(park.shown_people, e, &park::ShownPerson::guest);
                const glm::vec3 at = r.all_of<simulation::Pose>(e) ? r.get<simulation::Pose>(e).position : glm::vec3 { };
                const save::model::TerrainGrid& g = park.grid;
                const auto* errand = r.try_get<simulation::Errand>(e);
                const std::string heading = errand != nullptr && errand->kind == simulation::ErrandKind::Heading && r.valid(errand->target) && r.all_of<simulation::Attraction>(errand->target) ? r.get<simulation::Attraction>(errand->target).name : std::string { };
                out.push_back(
                    { { "name", visitor.name },
                      { "col", g.tile_size_x > 0 ? (at.x - g.origin_x) / g.tile_size_x : 0 },
                      { "row", g.tile_size_z > 0 ? (at.z - g.origin_z) / g.tile_size_z : 0 },
                      { "patience", vip.patience.value },
                      { "leaving", vip.leaving },
                      { "gone", r.all_of<simulation::Left>(e) },
                      { "guards", std::ranges::count_if(r.view<const simulation::Bodyguard>().each(), [&](const auto& g) { return std::get<1>(g).vip == e && !r.all_of<simulation::Left>(std::get<0>(g)); }) },
                      { "stops", vip.stops.size() },
                      { "nextStop", vip.next_stop },
                      { "heading", heading },
                      { "shown", shown != park.shown_people.end() ? Json(shown - park.shown_people.begin()) : Json(nullptr) } });
            }
            return out;
        });
        engine_.define("map.size", [this](const Json&) {
            const save::model::TerrainGrid& g = grid_of(park_);
            return Json { { "width", g.width }, { "height", g.height } };
        });
        engine_.define("map.tile", [this](const Json& a) -> Json {
            constexpr std::array<std::string_view, 3> kFenceWears { "sound", "damaged", "broken" }; // By save::model::FenceWear
            const save::model::TerrainGrid& g = grid_of(park_);
            const auto col = static_cast<i32>(number(&a, 0));
            const auto row = static_cast<i32>(number(&a, 1));
            if (!g.contains(col, row))
                return nullptr;
            const save::model::TerrainCell& c = g.at(col, row);
            Json tile { { "corners", c.corners }, { "surface", c.surface }, { "cliff", c.cliff_style }, { "owned", rct3::park::owned_outright(&c) }, { "ownership", save::model::to_string(c.ownership()) }, { "enclosure", park_->enclosures.at(col, row).value_or(-1) }, { "fence", kFenceWears[std::to_underlying(park_->enclosures.wear_at(col, row))] } };
            if (const auto k = static_cast<usize>(row * park_->enclosures.cols + col); park_->enclosures.at(col, row) && k < park_->animal_walkable.size())
                tile["walkable"] = static_cast<bool>(park_->animal_walkable[k]);
            for (const save::model::WaterBody& b : park_->footpaths.water.bodies)
                if (rct3::park::water::holds(&b, { col, row }))
                    tile["water"] = b.level;
            return tile;
        });
        engine_.define("map.screen", [this](const Json& a) -> Json {
            const save::model::TerrainGrid& g = grid_of(park_);
            // A whole tile means its middle; a fraction, that point of it.
            const auto at = [&](usize i) {
                const f64 v = number(&a, i);
                return v == std::floor(v) ? v + 0.5 : v;
            };
            const f64 col = at(0);
            const f64 row = at(1);
            const render::Extent view = device_->extent();
            if (!g.contains(static_cast<i32>(std::floor(col)), static_cast<i32>(std::floor(row))) || view.width == 0 || view.height == 0)
                return nullptr;
            const f32 x = g.world_x(0) + static_cast<f32>(col) * g.tile_size_x;
            const f32 z = g.world_z(0) + static_cast<f32>(row) * g.tile_size_z;
            // At the height asked, else on a pool square, its surface: the ground under it is dug out of sight.
            const auto pool = park_->pools.at(static_cast<i32>(std::floor(col)), static_cast<i32>(std::floor(row)));
            const f32 height = a.size() > 2 && a[2].is_number() ? a[2].get<f32>() : pool ? static_cast<f32>(pool->surface) : g.height_at(x, z).value_or(0);
            const glm::vec4 clip = rct3::park::view_projection(&park_->camera, static_cast<f32>(view.width) / static_cast<f32>(view.height)) * glm::vec4(x, height, z, 1);
            if (clip.w <= 0)
                return nullptr;
            const glm::vec2 share { (clip.x / clip.w + 1) / 2, (1 - clip.y / clip.w) / 2 };
            if (share.x < 0 || share.x > 1 || share.y < 0 || share.y > 1)
                return nullptr;
            return { { "x", share.x }, { "y", share.y } };
        });
        engine_.define("camera.look", [this](const Json& a) {
            const save::model::TerrainGrid& g = grid_of(park_);
            const Json p = a.empty() ? Json() : a[0];
            const glm::vec3 at = world_point(&g, &p);
            if (a.size() < 2 || a[1].is_null())
            {
                // Keeps the way it faces and how far back it is.
                park_->camera.target = at;
                return Json(nullptr);
            }
            const rct3::park::ParkCamera kept = park_->camera;
            park_->camera = rct3::park::looking(world_point(&g, &a[1]), at);
            park_->camera.fov = kept.fov;
            park_->camera.roll = kept.roll;
            return Json(nullptr);
        });
        engine_.define("camera.fov", [this](const Json& a) {
            rct3::park::ParkCamera& c = park_of(park_).camera;
            if (!a.empty() && a[0].is_number())
                c.fov = std::clamp(a[0].get<f32>(), rct3::park::kMinFieldOfView, rct3::park::kMaxFieldOfView);
            return Json(c.fov);
        });
        engine_.define("camera.fly", [this](const Json& a) {
            park::ParkScene& p = park_of(park_);
            const Json options = a.size() > 1 && !a[1].is_null() ? a[1] : Json::object();
            p.camera_flight = park::ParkScene::CameraFlight { .keys = camera_keys(&p.grid, &p.camera, a.empty() ? &options : &a[0], &options) };
            return Json(nullptr);
        });
        engine_.define("camera.flying", [this](const Json&) { return Json(park_ != nullptr && park_->camera_flight.has_value()); });
        engine_.define("camera.stop", [this](const Json&) {
            park_of(park_).camera_flight.reset();
            return Json(nullptr);
        });
        engine_.define("camera.sample", [this](const Json& a) -> Json {
            const park::ParkScene& p = park_of(park_);
            const Json options = a.size() > 2 && !a[2].is_null() ? a[2] : Json::object();
            const auto keys = camera_keys(&p.grid, &p.camera, a.empty() ? &options : &a[0], &options);
            const rct3::park::CameraPose pose = rct3::park::sample_path(keys, { number(&a, 1) });
            return { { "from", { pose.from.x, pose.from.y, pose.from.z } }, { "at", { pose.at.x, pose.at.y, pose.at.z } }, { "fov", pose.fov }, { "roll", pose.roll } };
        });
        engine_.define("camera.view", [this](const Json&) -> Json {
            const rct3::park::ParkCamera& c = park_of(park_).camera;
            const glm::vec3 e = rct3::park::eye(&c);
            return { { "yaw", c.yaw }, { "pitch", c.pitch }, { "distance", c.distance }, { "fov", c.fov }, { "roll", c.roll }, { "target", { c.target.x, c.target.y, c.target.z } }, { "eye", { e.x, e.y, e.z } } };
        });
        engine_.define("options.set", [this](const Json& a) {
            if (front_ == nullptr || a.size() < 2 || !a[0].is_string() || !a[1].is_number())
                throw std::invalid_argument("options.set takes an option's name and a number, with the game running");
            const auto& table = config::game::game_options_table();
            const auto info = std::ranges::find(table, a[0].get<std::string>(), &config::game::GameOptionInfo::name);
            if (info == table.end())
                throw std::invalid_argument(std::format("options.set: no option {}", a[0].get<std::string>()));
            front_->live->options.set(info->option, a[1].get<f32>());
            return Json(nullptr);
        });
        engine_.define("camera.lens", [this](const Json&) -> Json {
            const auto& drops = park_of(park_).lens.water.drops;
            const auto sheets = std::ranges::count(drops, true, &rct3::park::LensDrop::sheet);
            return { { "drops", static_cast<i64>(drops.size()) - sheets }, { "sheets", sheets } };
        });
        engine_.define("camera.riding", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            Json out;
            if (park.riding_animal)
            {
                constexpr std::array<std::string_view, 4> kViews { "follow", "static", "head", "dartcam" };
                out = { { "ride", -1 }, { "car", -1 }, { "animal", entt::to_integral(*park.riding_animal) }, { "kind", kViews[std::to_underlying(park.animal_eye)] } };
            }
            else if (park.riding_racer && park.racer)
            {
                constexpr std::array<std::string_view, park::kRacerEyes> kViews { "chase", "high", "far", "driver" };
                const physics::Frame hull = physics::frame_of(&park.racer->parts[0]);
                out = { { "ride", -1 }, { "car", -1 }, { "kind", kViews[std::to_underlying(park.racer_eye)] } };
                out["racer"] = { { "at", { hull.at.x, hull.at.y, hull.at.z } }, { "upright", (hull.turn * glm::vec3(0, 1, 0)).y }, { "speed", glm::length(physics::velocity_of(&park.racer->parts[0])) } };
            }
            else if (park.riding_person)
                out = { { "ride", -1 }, { "car", *park.riding_person }, { "kind", park.person_behind ? "behind" : "guest" } };
            else if (park.riding_flat)
                out = { { "ride", park.riding_flat->first.value }, { "car", park.riding_flat->second }, { "kind", park.flat_eye == park::FlatEye::Fixed ? "fixed" : "seat" } };
            else if (park.riding && *park.riding < park.car_spots.size())
            {
                constexpr std::array<std::string_view, 3> kEyes { "nose", "front", "rear" };
                out = { { "ride", park.car_spots[*park.riding].ride.value }, { "car", *park.riding }, { "kind", kEyes[std::to_underlying(park.riding_eye)] } };
            }
            else
                return nullptr;
            out["turn"] = { park.ride_turn.x, park.ride_turn.y };
            if (park.seat)
            {
                const glm::vec3 at((*park.seat)[3]);
                const glm::vec3 ahead((*park.seat)[2]);
                out["eye"] = { at.x, at.y, at.z };
                out["ahead"] = { ahead.x, ahead.y, ahead.z };
            }
            return out;
        });
        engine_.define("map.effects", [this](const Json&) {
            const save::model::TerrainGrid& g = grid_of(park_);
            Json effects = Json::array();
            for (const auto* list : { &park_->particles.shown, &park_->particles.fired })
                for (const park::ParkParticles::Shown& s : *list)
                {
                    const glm::vec3 p = s.position;
                    effects.push_back({ { "effect", s.effect_file }, { "col", (p.x - g.origin_x) / g.tile_size_x }, { "row", (p.z - g.origin_z) / g.tile_size_z }, { "up", p.y - g.height_at(p.x, p.z).value_or(0) }, { "live", s.run.particles().count() } });
                }
            return effects;
        });
        engine_.define("map.rings", [this](const Json&) {
            const save::model::TerrainGrid& g = grid_of(park_);
            Json rings = Json::array();
            for (const rct3::park::pools::PoolWave& w : park_->rings)
                rings.push_back({ { "col", (w.from.x - g.origin_x) / g.tile_size_x }, { "row", (w.from.y - g.origin_z) / g.tile_size_z }, { "up", w.level }, { "age", park_->park_clock - w.start }, { "crest", rct3::park::pools::ring_crest(&w, park_->park_clock) } });
            return rings;
        });
        engine_.define("map.fire", [this](const Json& a) {
            const save::model::TerrainGrid& g = grid_of(park_);
            if (a.empty() || !a[0].is_object() || !a[0].contains("effect"))
                return Json(false);
            return Json(park::fire_park_particles(&park_->particles, a[0]["effect"].get<std::string>(), world_point(&g, &a[0]), glm::vec3(0, 1, 0)));
        });
        engine_.define("map.paths", [this](const Json&) {
            grid_of(park_);
            Json paths = Json::array();
            for (const save::model::PathTile& p : park_->footpaths.paths)
            {
                // Ground queues keep an elevation too, with the on-ground slope.
                const bool raised = p.elevation && p.elevation->slope != save::model::kSlopeOnGround;
                paths.push_back({ { "col", p.col }, { "row", p.row }, { "raised", raised }, { "queue", p.kind == save::model::PathKind::Queue }, { "style", p.surface_name } });
                if (raised)
                    paths.back()["height"] = p.elevation->quantised_height;
                if (p.kind == save::model::PathKind::Queue && p.queue && p.queue->queue_line_ref != 0)
                    paths.back()["line"] = p.queue->queue_line_ref;
                if (p.kind == save::model::PathKind::Queue && p.queue)
                    paths.back()["railing"] = p.queue->fence_symbol;
            }
            return paths;
        });
        engine_.define("map.pavings", [this](const Json&) {
            Json tiles = Json::array();
            const park::ParkFootpaths& f = park_of(park_).footpaths;
            const std::vector<rct3::park::ground::PavedTile> laid = rct3::park::ground::lay_pavings(f.paths, f.pavings, &park_->grid);
            for (const rct3::park::ground::Paving& p : f.pavings)
                for (const save::model::Tile t : p.tiles)
                {
                    const auto paved = std::ranges::find_if(laid, [&](const rct3::park::ground::PavedTile& l) { return l.path.col == t.col && l.path.row == t.row; });
                    tiles.push_back({ { "col", t.col }, { "row", t.row }, { "height", p.height }, { "style", paved != laid.end() ? paved->path.surface_name : "" } });
                }
            return tiles;
        });
        engine_.define("map.supports", [this](const Json&) {
            grid_of(park_);
            std::map<save::model::Tile, i32> pieces;
            for (const auto& [_, tile] : park_->columns)
                ++pieces[tile];
            Json tiles = Json::array();
            for (const auto& [tile, n] : pieces)
                tiles.push_back({ { "col", tile.col }, { "row", tile.row }, { "pieces", n } });
            return tiles;
        });
        engine_.define("map.objects", [this](const Json&) {
            grid_of(park_);
            Json objects = Json::array();
            for (const save::model::PlacedObject& o : park_->objects)
            {
                if (!o.hidden)
                    objects.push_back({ { "object", o.id }, { "symbol", o.symbol }, { "overlay", o.overlay }, { "col", o.col }, { "row", o.row }, { "height", o.base_height ? Json(*o.base_height) : Json(nullptr) }, { "turn", o.rotation } });
            }
            return objects;
        });
        engine_.define("map.gates", [this](const Json&) {
            constexpr std::array kSteps { "shut", "opening", "open", "shutting" };
            Json gates = Json::array();
            for (const park::ParkScene::BonedRide& boned : park_of(park_).boned_rides)
                if (boned.gate && boned.ride == entt::null && boned.step < kSteps.size())
                {
                    const save::model::PlacedObject& o = park_of(park_).objects[boned.object.value];
                    gates.push_back({ { "col", o.col }, { "row", o.row }, { "step", kSteps[boned.step] } });
                }
            return gates;
        });
        engine_.define("map.poolPieces", [this](const Json&) {
            Json pieces = Json::array();
            for (const save::model::PlacedObject& o : rct3::park::pools::pool_objects(&park_of(park_).pools, rct3::park::kPoolOverlay, 0))
                pieces.push_back({ { "symbol", o.symbol }, { "overlay", o.overlay }, { "col", o.col }, { "row", o.row }, { "height", o.base_height ? Json(*o.base_height) : Json(nullptr) } });
            return pieces;
        });
        engine_.define("map.pools", [this](const Json&) {
            const rct3::park::pools::PoolMap& pools = park_of(park_).pools;
            constexpr std::array kKinds { "water", "tile", "spa", "high dive", "stairs", "path", "slope", "steps" }; // By rct3::park::pools::PoolKind
            Json squares = Json::array();
            for (const rct3::park::pools::PoolSquare& s : pools.squares)
                squares.push_back({ { "col", s.col }, { "row", s.row }, { "kind", kKinds[std::to_underlying(s.kind)] }, { "surface", s.surface }, { "side", s.side.value }, { "board", s.board } });
            Json ramps = Json::array();
            for (const rct3::park::pools::PoolExtra& e : pools.extras)
                if (e.fit.step > 0)
                    ramps.push_back({ { "col", e.col }, { "row", e.row }, { "side", e.side.value }, { "step", e.fit.step } });
            Json rooms = Json::array();
            const auto& objects = park_of(park_).objects;
            for (const rct3::park::pools::PoolRoom& room : pools.rooms)
            {
                // The placed object standing as the room, which opens its window.
                const auto object = std::ranges::find_if(objects, [&](const save::model::PlacedObject& o) { return o.col == room.col && o.row == room.row && o.symbol == room.symbol; });
                rooms.push_back({ { "col", room.col }, { "row", room.row }, { "object", object != objects.end() ? Json(object->id) : Json(nullptr) } });
            }
            return Json { { "squares", squares }, { "ramps", ramps }, { "rooms", rooms } };
        });
        engine_.define("build.offers", [this](const Json& a) -> Json {
            if (a.size() != 1 || !a[0].is_string())
                throw std::invalid_argument("build.offers takes an item's symbol");
            const park::ParkScene& scene = park_of(park_);
            const auto items = build_items(&scene.build);
            if (!items)
                return nullptr;
            const std::string symbol = a[0].get<std::string>();
            return std::ranges::any_of(*items, [&](const rct3::park::BuildItem& item) { return item.symbol == symbol && scene.build.offer.offers(&item); });
        });
        engine_.define("build.flatRides", [this](const Json&) -> Json {
            const auto items = build_items(&park_of(park_).build);
            if (!items)
                return nullptr;
            Json rides = Json::array();
            for (const rct3::park::BuildItem& item : *items)
                if (item.kind == rct3::park::BuildKind::FlatRide)
                    rides.push_back({ { "symbol", item.symbol }, { "overlay", item.overlay }, { "name", item.name_text }, { "width", item.width }, { "length", item.length }, { "price", item.price.value }, { "doors", !item.entrance.empty() && !item.exit.empty() }, { "water", item.water_only }, { "fence", item.fence } });
            return rides;
        });
        engine_.define("build.designs", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            const auto items = build_items(&park.build);
            if (!items || !park.build.designs.valid() || park.build.designs.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return nullptr;
            Json designs = Json::array();
            for (const DesignFile& d : park.build.designs.get())
            {
                // The install's, and the earlier games' designs wherever they are: the player's own are read from
                // folders of other names.
                if (!strings::equals_ignoring_case(d.path.parent_path().filename().string(), "Coaster Designs") && !rct3::park::track::old_design_file(&d.path))
                    continue;
                const std::string_view kind = std::string_view(d.summary.ride_symbol).substr(0, d.summary.ride_symbol.find(':'));
                const auto item = std::ranges::find_if(*items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::TrackedRide && strings::equals_ignoring_case(i.symbol, kind); });
                const auto& results = d.summary.results;
                designs.push_back({ { "file", d.path.filename().string() }, { "symbol", item != items->end() ? item->symbol : std::string(kind) }, { "overlay", item != items->end() ? Json(item->overlay) : Json(nullptr) }, { "saved", results ? Json { { "time", results->ride_time.value }, { "length", results->ride_length.value } } : Json(nullptr) } });
            }
            return designs;
        });
        engine_.define("build.facilities", [this](const Json&) -> Json {
            const auto items = build_items(&park_of(park_).build);
            if (!items)
                return nullptr;
            Json facilities = Json::array();
            for (const rct3::park::BuildItem& item : *items)
                if (item.kind == rct3::park::BuildKind::Shop && !item.stall)
                {
                    // What it does for guests; the park runs no others, such as information.
                    const auto does = simulation::facility_of(item.type);
                    const char* kind = !does ? "other" : *does == simulation::Product::Toilet ? "toilet" : *does == simulation::Product::CashMachine ? "cash machine" : "first aid";
                    facilities.push_back({ { "symbol", item.symbol }, { "overlay", item.overlay }, { "name", item.name_text }, { "width", item.width }, { "length", item.length }, { "price", item.price.value }, { "kind", kind } });
                }
            return facilities;
        });
        engine_.define("build.stalls", [this](const Json&) -> Json {
            const auto items = build_items(&park_of(park_).build);
            if (!items)
                return nullptr;
            Json stalls = Json::array();
            for (const rct3::park::BuildItem& item : *items)
            {
                if (!item.stall)
                    continue;
                Json goods = Json::array();
                for (const rct3::park::BuildItem::Goods& g : item.goods)
                    goods.push_back({ { "item", g.item }, { "price", g.price } });
                stalls.push_back({ { "symbol", item.symbol }, { "overlay", item.overlay }, { "name", item.name_text }, { "width", item.width }, { "length", item.length }, { "price", item.price.value }, { "goods", std::move(goods) } });
            }
            return stalls;
        });
        engine_.define("stalls.list", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            Json stalls = Json::array();
            for (usize i = 0; i < park.rides.stalls.size(); ++i)
            {
                const save::model::Stall& stall = park.rides.stalls[i];
                Json items = Json::array();
                for (const save::model::StallItem& item : stall.items)
                    items.push_back({ { "item", item.kind_symbol }, { "price", item.price.value }, { "name", item.name }, { "extras", item.extras } });
                Json extras = Json::array();
                for (const save::model::StallExtra& extra : stall.extras)
                    extras.push_back({ { "extra", extra.kind_symbol }, { "level", extra.level } });
                const bool shown = park.shown && park.shown->kind == rct3::park::AttractionRef::Kind::Stall && park.shown->index == i;
                Json one { { "index", i }, { "name", stall.base.name }, { "symbol", stall.base.symbol }, { "overlay", stall.base.overlay_path }, { "site", spot_json(stall.base.spot) }, { "open", stall.base.state == save::model::AttractionState::Open }, { "items", std::move(items) }, { "extras", std::move(extras) }, { "sync", stall.sync }, { "sellsAs", stall.sells_as }, { "shown", shown }, { "joined", false }, { "demolished", stall.base.demolished }, { "moving", false } };
                for (const park::ParkScene::BonedRide& boned : park.boned_rides)
                    if (const auto owner = boned.object.value < park.objects.size() ? park.attractions.find(park.objects[boned.object.value].id) : park.attractions.end(); owner != park.attractions.end() && owner->second == rct3::park::AttractionRef { rct3::park::AttractionRef::Kind::Stall, i })
                        one["moving"] = true;
                for (const auto [e, a] : park.sim.registry.view<const simulation::Attraction>().each())
                    if (a.saved == stall.base.id)
                    {
                        const auto* upkeep = park.sim.registry.try_get<simulation::Upkeep>(e);
                        one["joined"] = true;
                        one["price"] = a.price.value;
                        one["selling"] = a.open;
                        one["customers"] = a.customers;
                        one["broken"] = upkeep != nullptr && upkeep->broken;
                    }
                stalls.push_back(std::move(one));
            }
            return stalls;
        });
        engine_.define("build.pick", [this](const Json& a) -> Json {
            if (a.size() < 2 || !a[0].is_string() || !a[1].is_string())
                throw std::invalid_argument("build.pick takes an overlay, a symbol and, for a tracked ride, \"designs\" to offer its saved designs, or for an animal its age and sex (\"adult male\", \"young female\" and so on)");
            park::ParkScene& park = park_of(park_);
            const auto items = build_items(&park.build);
            if (!items)
                return false;
            using ovl::animal::AnimalAge;
            constexpr std::array<std::pair<std::string_view, AnimalAge>, 4> kAges { { { "adult male", AnimalAge::AdultMale }, { "adult female", AnimalAge::AdultFemale }, { "young male", AnimalAge::YoungMale }, { "young female", AnimalAge::YoungFemale } } };
            const auto age = a.size() > 2 && a[2].is_string() ? std::ranges::find(kAges, a[2].get<std::string>(), &std::pair<std::string_view, AnimalAge>::first) : kAges.end();
            const auto found = std::ranges::find_if(*items, [&](const rct3::park::BuildItem& item) { return item.overlay == a[0].get<std::string>() && item.symbol == a[1].get<std::string>() && (age == kAges.end() || item.age == age->second); });
            if (found == items->end())
                return false;
            // A ride built piece by piece needs the interface's assets, which it gets as a pick from a list does.
            if (found->kind == rct3::park::BuildKind::TrackedRide)
            {
                park.build.asked = *found;
                park.build.asked_designs = a.size() > 2 && a[2] == "designs";
            }
            // One tool out at a time, as a pick from a list has it.
            if (start_pooling(&park, &*found))
            {
                stop_enclosing(&park);
                stop_ride_placing(&park);
                return true;
            }
            stop_pooling(&park);
            if (start_enclosing(&park, &*found))
            {
                stop_ride_placing(&park);
                return true;
            }
            stop_enclosing(&park);
            return found->kind == rct3::park::BuildKind::TrackedRide || start_ride_placing(&park, &*found);
        });
        engine_.define("build.construction", [this](const Json&) -> Json {
            const track::TrackBuilding& b = park_of(park_).building;
            if (!b.ride)
                return nullptr;
            const auto c = b.catalogues.find(b.overlay);
            const bool named = b.picked && c != b.catalogues.end();
            Json designs = Json::array();
            for (const DesignFile& d : b.designs)
                designs.push_back(d.path.filename().string());
            return { { "ride", b.ride->value },
                     { "offered", b.candidates.size() },
                     { "piece", named ? Json(c->second.pieces[b.picked->index].record.name) : Json(nullptr) },
                     { "ghost", b.ghost.has_value() },
                     { "heights", b.heights },
                     { "arrows", !track::track_arrows(&park_of(park_)).vertices.empty() },
                     { "ghostAt", b.ghost ? Json { { "col", b.ghost->object.col }, { "row", b.ghost->object.row }, { "height", b.ghost->object.base_height.value_or(0) } } : Json(nullptr) },
                     { "cost", b.ghost_cost.value },
                     { "clashes", b.clashes },
                     { "unowned", b.unowned },
                     { "tooHigh", b.too_high },
                     { "refusal", std::string(rct3::park::refusal_key(b.refusal)) },
                     { "turn", b.turn.value },
                     { "poolSides",
                       [&] {
                           Json sides = Json::array();
                           for (const rct3::park::pools::PoolOpening& o : b.pool_openings)
                               sides.push_back({ { "col", o.col }, { "row", o.row }, { "height", o.height }, { "side", o.side.value } });
                           return sides;
                       }() },
                     { "ghostDoors", b.ghost_doors },
                     { "ghostPlatform", b.ghost_platform },
                     { "completing", b.completing.has_value() },
                     { "proposed", b.proposed.size() },
                     { "complaint", b.complaint },
                     { "testing", b.test.has_value() },
                     { "testAt", b.test ? Json(b.test->train.at) : Json(nullptr) },
                     { "testWrecks", b.test ? std::ranges::count_if(b.test->wrecks, [](const simulation::Wreck& w) { return w.state != simulation::WreckState::Gone; }) : 0 },
                     { "designs", std::move(designs) },
                     { "locked", std::ranges::count(b.designs_locked, true) },
                     { "shown", b.design_shown && *b.design_shown < b.designs.size() ? Json(b.designs[*b.design_shown].path.filename().string()) : Json(nullptr) },
                     { "selected", b.selected ? Json(*b.selected) : Json(nullptr) },
                     { "split", std::to_underlying(b.split) } };
        });
        engine_.define("build.stop", [this](const Json&) {
            stop_ride_placing(&park_of(park_));
            stop_enclosing(&park_of(park_));
            stop_pooling(&park_of(park_));
            return Json(nullptr);
        });
        engine_.define("rides.setState", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            constexpr std::array<std::pair<std::string_view, save::model::AttractionState>, 3> kStates { { { "closed", save::model::AttractionState::Closed }, { "testing", save::model::AttractionState::Testing }, { "open", save::model::AttractionState::Open } } };
            const auto state = a.size() == 2 && a[1].is_string() ? std::ranges::find(kStates, a[1].get<std::string>(), &std::pair<std::string_view, save::model::AttractionState>::first) : kStates.end();
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.rides.rides.size() || state == kStates.end())
                throw std::invalid_argument("rides.setState takes a ride's place in rides.list() and \"closed\", \"testing\" or \"open\"");
            // The reason it stays as it was, as a string key; null once changed.
            const auto done = apply_now(&park, simulation::actions::SetAttractionState { .attraction = park.rides.rides[a[0].get<usize>()].base.id, .state = state->second });
            return done ? Json(nullptr) : Json(done.error().told);
        });
        engine_.define("rides.setFixedSpeed", [this](const Json& a) {
            // Test hook: changes the park at once, as no player could.
            park::ParkScene& park = park_of(park_);
            const usize i = a.size() == 2 && a[0].is_number_unsigned() && a[1].is_number() ? a[0].get<usize>() : park.ride_entities.size();
            auto* fleet = i < park.ride_entities.size() && park.ride_entities[i] != entt::null ? park.sim.registry.try_get<simulation::Trains>(park.ride_entities[i]) : nullptr;
            if (fleet == nullptr)
                throw std::invalid_argument("rides.setFixedSpeed takes the place in rides.list() of a ride the park runs trains on, and a speed in m/s");
            for (simulation::Coaster& train : fleet->trains)
                train.fixed_speed = a[1].get<f32>() > 0 ? std::optional(a[1].get<f32>()) : std::nullopt;
            return Json(nullptr);
        });
        engine_.define("stalls.setState", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const bool open = a.size() == 2 && a[1] == "open";
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.rides.stalls.size() || !(open || (a.size() == 2 && a[1] == "closed")))
                throw std::invalid_argument("stalls.setState takes a stall's place in stalls.list() and \"closed\" or \"open\"");
            const auto done = apply_now(&park, simulation::actions::SetAttractionState { .attraction = park.rides.stalls[a[0].get<usize>()].base.id, .state = open ? save::model::AttractionState::Open : save::model::AttractionState::Closed });
            return done ? Json(nullptr) : Json(done.error().told);
        });
        engine_.define("stalls.setPrice", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            if (a.size() != 3 || !a[0].is_number_unsigned() || a[0].get<usize>() >= park.rides.stalls.size() || !a[1].is_number_unsigned() || a[1].get<usize>() >= park.rides.stalls[a[0].get<usize>()].items.size() || !a[2].is_number_integer())
                throw std::invalid_argument("stalls.setPrice takes a stall's place in stalls.list(), an item's place in its menu and hundredths");
            (void)apply_now(&park, simulation::actions::ChangeStall { .stall = park.rides.stalls[a[0].get<usize>()].base.id, .edit = simulation::actions::StallEdit::ItemPrice, .item = a[1].get<usize>(), .value = a[2].get<i32>() });
            return Json(nullptr);
        });
        engine_.define("rides.show", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.rides.rides.size())
                throw std::invalid_argument("rides.show takes a ride's place in rides.list()");
            park.info_requested = rct3::park::AttractionRef::of(save::model::RideIndex { a[0].get<usize>() });
            return Json(nullptr);
        });
        engine_.define("stalls.breakDown", [this](const Json& a) -> Json {
            // Test hook: changes the park at once, as no player could.
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.rides.stalls.size())
                throw std::invalid_argument("stalls.breakDown takes a stall's place in stalls.list()");
            auto& r = park.sim.registry;
            for (auto [e, attraction, upkeep] : r.view<simulation::Attraction, simulation::Upkeep>().each())
                if (attraction.saved == park.rides.stalls[a[0].get<usize>()].base.id && upkeep.break_in && !upkeep.broken)
                {
                    upkeep.broken = true;
                    attraction.open = false;
                    return Json(true);
                }
            return Json(false);
        });
        engine_.define("stalls.show", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.rides.stalls.size())
                throw std::invalid_argument("stalls.show takes a stall's place in stalls.list()");
            park.info_requested = rct3::park::AttractionRef::of(save::model::StallIndex { a[0].get<usize>() });
            return Json(nullptr);
        });
        engine_.define("people.rename", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.shown_people.size() || !a.at(1).is_string())
                throw std::invalid_argument("people.rename takes a person's place in people.list() and a name");
            park.rename_requested = std::pair { a[0].get<usize>(), strings::to_utf16(a[1].get<std::string>()) };
            return Json(nullptr);
        });
        engine_.define("people.show", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_number_unsigned() || a[0].get<usize>() >= park.shown_people.size())
                throw std::invalid_argument("people.show takes a person's place in people.list()");
            park.person_requested = a[0].get<usize>();
            return Json(nullptr);
        });
        engine_.define("editor.shown", [this](const Json&) { return Json(park_ != nullptr && park_->editor.shown); });
        engine_.define("editor.pick", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const bool walked = a.at(0).is_number_unsigned() && a[0].get<usize>() < park.shown_people.size() && !park.shown_people[a[0].get<usize>()].staff && park.sim.registry.valid(park.shown_people[a[0].get<usize>()].guest);
            if (!walked)
                throw std::invalid_argument("editor.pick takes the place in people.list() of a guest the simulation walks");
            park::pick_guest(&park, park.shown_people[a[0].get<usize>()].guest);
            return Json(nullptr);
        });
        engine_.define("editor.guest", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            const auto& r = park.sim.registry;
            const entt::entity guest = park.editor.guest;
            if (!r.valid(guest) || !r.all_of<simulation::Visitor>(guest))
                return nullptr;
            Json levels = Json::object();
            Json held = Json::array();
            for (usize k = 0; k < simulation::kGuestLevels; ++k)
            {
                const auto level = static_cast<simulation::GuestLevel>(k);
                if (const auto at = simulation::level_of(&r, guest, level))
                    levels[std::string(simulation::level_name(level))] = at->value;
                if (simulation::level_held(&r, guest, level))
                    held.push_back(simulation::level_name(level));
            }
            return { { "name", r.get<simulation::Visitor>(guest).name }, { "levels", std::move(levels) }, { "held", std::move(held) } };
        });
        const auto picked_level = [this](const Json& a, std::string_view call) {
            park::ParkScene& park = park_of(park_);
            const auto level = a.at(0).is_string() ? simulation::level_named(a[0].get<std::string>()) : std::nullopt;
            if (!level || !park.sim.registry.valid(park.editor.guest))
                throw std::invalid_argument(std::format("{} takes a level's name, with a guest picked", call));
            return std::pair<park::ParkScene&, simulation::GuestLevel> { park, *level };
        };
        engine_.define("editor.set", [picked_level](const Json& a) {
            const auto [park, level] = picked_level(a, "editor.set");
            if (!a.at(1).is_number())
                throw std::invalid_argument("editor.set takes a level's name and a value from 0 to 1");
            return Json(apply_now(&park, simulation::actions::EditGuest { .guest = park.editor.guest, .edit = simulation::actions::GuestEdit::Level, .level = level, .share = a[1].get<f32>() }).has_value());
        });
        engine_.define("editor.hold", [picked_level](const Json& a) {
            const auto [park, level] = picked_level(a, "editor.hold");
            (void)apply_now(&park, simulation::actions::EditGuest { .guest = park.editor.guest, .edit = simulation::actions::GuestEdit::Hold, .level = level, .amount = a.at(1).is_boolean() && a[1].get<bool>() ? 1 : 0 });
            return Json(nullptr);
        });
        engine_.define("people.balloons", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            constexpr f32 kBalloonMiddle = 1.4f; ///< Above where its string is held, the middle of the balloon of its shape
            Json out = Json::array();
            for (const auto [e, loose] : park.sim.registry.view<const simulation::LooseBalloon>().each())
            {
                const glm::vec3 at = simulation::balloon_place(&park.sim, e, park.sim_time);
                out.push_back({ { "col", (at.x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (at.z - park.grid.origin_z) / park.grid.tile_size_z }, { "up", at.y + kBalloonMiddle } });
            }
            return out;
        });
        engine_.define("people.list", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            Json out = Json::array();
            for (usize i = 0; i < park.shown_people.size(); ++i)
            {
                const park::ShownPerson& p = park.shown_people[i];
                const save::model::Person* saved = p.staff ? (p.saved < park.people.staff.size() ? &park.people.staff[p.saved].person : nullptr) : (p.saved < park.people.guests.size() ? &park.people.guests[p.saved].person : nullptr);
                const glm::vec3 standing = park::standing_at(&park, &p);
                const save::model::TerrainGrid& g = park.grid;
                const Json tile = g.tile_size_x > 0 && g.tile_size_z > 0 ? Json { { "col", (standing.x - g.origin_x) / g.tile_size_x }, { "row", (standing.z - g.origin_z) / g.tile_size_z } } : Json(nullptr);
                Json person { { "index", i }, { "name", saved != nullptr ? saved->name : std::string { } }, { "staff", p.staff }, { "at", tile } };
                // A seller's post: the object of the stall or ride entrance they serve at.
                if (const auto* work = p.staff && p.saved < park.people.staff.size() ? std::get_if<save::model::VendorWork>(&park.people.staff[p.saved].work) : nullptr; work != nullptr)
                    person["post"] = work->scenery_item.id;
                // The thoughts their window lists, by number, in the order kept.
                Json thoughts = Json::array();
                if (saved != nullptr)
                    for (const save::model::Thought& t : saved->thoughts)
                        if (!t.empty())
                            thoughts.push_back(t.id);
                person["thoughts"] = std::move(thoughts);
                // Every guest has a happiness: shown people are added with their saved record.
                if (!p.staff)
                    person["happiness"] = saved != nullptr ? park.people.guests[p.saved].mood_now.happiness : 0.0f;
                const auto& r = park.sim.registry;
                // A worker's job, in StaffRole's order.
                constexpr std::array<std::string_view, 8> kRoles { "handyman", "mechanic", "guard", "other", "vendor", "keeper", "inspector", "entertainer" };
                // What their time at work goes on now, in StaffJob's order.
                constexpr std::array<std::string_view, 9> kJobs { "none", "sweep", "emptybin", "mend", "water", "fix", "inspect", "watch", "rest" };
                if (const auto* staff = r.valid(p.guest) ? r.try_get<simulation::Staff>(p.guest) : nullptr)
                {
                    person["role"] = kRoles[std::to_underlying(staff->role)];
                    person["job"] = kJobs[std::to_underlying(staff->job)];
                    const auto* patrol = r.try_get<simulation::staff::Patrol>(p.guest);
                    person["patrol"] = patrol != nullptr ? patrol->tiles.size() : 0;
                }
                if (const auto* passport = !p.staff && r.valid(p.guest) ? r.try_get<simulation::Passport>(p.guest) : nullptr)
                {
                    Json stamps = Json::array();
                    for (const simulation::Passport::Stamp& s : passport->stamps)
                        stamps.push_back({ { "post", s.post }, { "colour", s.colour }, { "x", s.at.x }, { "y", s.at.y } });
                    person["passport"] = { { "stamps", std::move(stamps) }, { "gift", passport->gift } };
                }
                // Where the simulation has them, and what of: walking the paths, held by the player, or let go.
                if (r.valid(p.guest) && !r.all_of<simulation::Left>(p.guest) && r.all_of<simulation::Pose>(p.guest))
                {
                    const auto* errand = r.try_get<simulation::Errand>(p.guest);
                    const auto* linger = r.try_get<simulation::Linger>(p.guest);
                    const auto* sitting = linger != nullptr && linger->at == simulation::PathItemKind::Bench && r.valid(linger->bench) ? linger : nullptr;
                    const auto* floating = r.try_get<simulation::Floating>(p.guest);
                    const auto* climbing = r.try_get<simulation::Climbing>(p.guest);
                    // Seated, in their seat; held, where they are drawn, under the pointer
                    const glm::vec3 at = (errand != nullptr && errand->kind == simulation::ErrandKind::Riding && floating == nullptr && climbing == nullptr) || sitting != nullptr ? standing : park::held_at(&park, p.guest).value_or(r.get<simulation::Pose>(p.guest).position);
                    person["col"] = (at.x - park.grid.origin_x) / park.grid.tile_size_x;
                    person["row"] = (at.z - park.grid.origin_z) / park.grid.tile_size_z;
                    person["up"] = at.y;
                    // The fields that go with a state are given only with it, as the script types have them.
                    const std::string_view state = r.all_of<simulation::Held>(p.guest) ? "held"
                        : r.all_of<simulation::Dropped>(p.guest)                       ? (r.get<simulation::Dropped>(p.guest).sliding      ? "sliding"
                                                                                              : r.get<simulation::Dropped>(p.guest).thrown ? "thrown"
                                                                                                                                           : "dropped")
                        : r.all_of<simulation::Lost>(p.guest)                          ? "lost"
                        : errand == nullptr                                            ? "still"
                        : sitting != nullptr                                           ? "sitting"
                        : errand->kind == simulation::ErrandKind::Riding               ? "riding"
                        : errand->kind == simulation::ErrandKind::Queueing             ? "queueing"
                        : errand->kind == simulation::ErrandKind::Waiting              ? "waiting"
                        : errand->kind == simulation::ErrandKind::Buying               ? "buying"
                        : errand->kind == simulation::ErrandKind::Swimming             ? "swimming"
                                                                                       : "walking";
                    person["state"] = state;
                    // On a bench, the object it stands as, which of its seats, and whether they are getting up.
                    if (state == "sitting")
                    {
                        person["bench"] = r.get<simulation::PathItem>(sitting->bench).object;
                        person["seat"] = sitting->seat;
                        person["rising"] = sitting->rising;
                    }
                    // On their way out of the park, or in from a spawn point and not through the gate yet.
                    const auto* outside = r.try_get<simulation::Outside>(p.guest);
                    const bool arriving = outside != nullptr && outside->way == simulation::Outside::Way::In;
                    if (errand != nullptr && errand->kind == simulation::ErrandKind::Heading && r.valid(errand->target) && (r.all_of<simulation::GuestSpawn>(errand->target) || (!arriving && r.all_of<simulation::ParkGate>(errand->target))))
                        person["leaving"] = true;
                    if (arriving)
                        person["arriving"] = true;
                    if (const auto* visitor = r.try_get<simulation::Visitor>(p.guest); visitor != nullptr && visitor->age == simulation::AgeGroup::Child)
                        person["child"] = true;
                    // Their party, as a number shared by its members, while they are with it.
                    if (const auto* member = r.try_get<simulation::Member>(p.guest))
                        person["party"] = entt::to_integral(member->party);
                    // How they go on foot, and seated on a ride (by its place in rides.list) how they react to it.
                    constexpr std::array<std::string_view, 5> kGaits { "walk", "run", "weary", "queasy", "bursting" };
                    constexpr std::array<std::string_view, 5> kReactions { "waiting", "calm", "hands up", "covering eyes", "strained" };
                    if (const auto* stride = r.try_get<simulation::Stride>(p.guest))
                    {
                        // On their feet on a ride they walk, as drawn, but for the run from the ticket to their seat.
                        simulation::Gait gait = stride->gait;
                        if (r.all_of<simulation::RideWalk>(p.guest))
                            gait = simulation::Gait::Walk;
                        if (simulation::running_to_seat(&r, p.guest))
                            gait = simulation::Gait::Run;
                        person["gait"] = kGaits[std::to_underlying(gait)];
                    }
                    const bool riding = state == "riding";
                    if (const auto* thrill = r.try_get<simulation::Thrill>(p.guest); thrill != nullptr && riding && !r.all_of<simulation::RideWalk>(p.guest))
                    {
                        person["reaction"] = kReactions[std::to_underlying(thrill->reaction)];
                        if (const auto on = std::ranges::find(park.ride_entities, errand->target); on != park.ride_entities.end())
                            person["ride"] = on - park.ride_entities.begin();
                    }
                    // Floating round a lazy river (by its place in rides.list), resting or paddling.
                    if (floating != nullptr && riding)
                    {
                        person["floating"] = floating->paddling ? "paddling" : "resting";
                        if (const auto on = std::ranges::find(park.ride_entities, floating->river); on != park.ride_entities.end())
                            person["ride"] = on - park.ride_entities.begin();
                    }
                    // On a slide climbed on foot (by its place in rides.list), going up its steps or sliding down.
                    if (climbing != nullptr && riding)
                    {
                        const auto* slide = r.valid(climbing->slide) ? r.try_get<simulation::ClimbSlide>(climbing->slide) : nullptr;
                        person["climbing"] = slide != nullptr && climbing->way < slide->ways.size() && climbing->along >= slide->ways[climbing->way].top ? "sliding" : "climbing";
                        if (const auto on = std::ranges::find(park.ride_entities, climbing->slide); on != park.ride_entities.end())
                            person["ride"] = on - park.ride_entities.begin();
                    }
                    // Playing a crazy golf course (by its place in rides.list): the hole, where they are on it, and their ball.
                    if (const auto* golfer = r.try_get<simulation::Golfer>(p.guest); golfer != nullptr && riding)
                    {
                        constexpr std::array<std::string_view, 10> kPhases { "paying", "to hole", "waiting", "walking on", "turn", "swinging", "rolling", "to ball", "walking off", "leaving" };
                        Json golf = Json::object();
                        golf["hole"] = golfer->hole;
                        golf["phase"] = kPhases[std::to_underlying(golfer->phase)];
                        golf["ball"] = golfer->ball ? Json { { "col", (golfer->ball->x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (golfer->ball->z - park.grid.origin_z) / park.grid.tile_size_z } } : Json(nullptr);
                        person["golf"] = std::move(golf);
                        if (const auto on = std::ranges::find(park.ride_entities, errand->target); on != park.ride_entities.end())
                            person["ride"] = on - park.ride_entities.begin();
                    }
                    // Food or drink from a stall in hand, or its empty.
                    if (const auto* carried = r.try_get<simulation::Carried>(p.guest); carried != nullptr && carried->held)
                        person["carrying"] = carried->bites == 0 ? "empty" : carried->food ? "food" : "drink";
                    if (const auto* balloon = r.try_get<simulation::Balloon>(p.guest))
                        person["balloon"] = balloon->symbol;
                    // A gesture they make now, by the motion it shows.
                    constexpr std::array<std::string_view, 18> kGestures { "jumpjoy", "laugh", "nodhead", "shakehead", "dizzy", "vomit", "knockdown", "handticket", "applause", "lookwatch", "disapproval", "cry", "horror", "lookmap", "turnlook", "photo", "idlestandard", "fright" };
                    if (const auto* gesture = r.try_get<simulation::Gesture>(p.guest))
                        person["gesture"] = kGestures[std::to_underlying(gesture->kind)];
                    // Looking at something as they walk on past it.
                    if (r.all_of<simulation::Glance>(p.guest))
                        person["glancing"] = true;
                    // In their swimwear, inside a pool complex or held or falling out of one.
                    if (simulation::in_swimwear(&r, p.guest))
                        person["swimwear"] = true;
                    // In a pool, in its water rather than on the paving round it.
                    if (const auto* swimmer = r.try_get<simulation::Swimmer>(p.guest))
                    {
                        person["in_water"] = swimmer->in_water;
                        // Over the water's edge: diving in, climbing out, or up or down a ladder.
                        constexpr std::array<std::string_view, 5> kEdges { "none", "dive in", "climb out", "ladder out", "ladder in" };
                        if (swimmer->edge != simulation::PoolEdge::None)
                            person["pool_edge"] = kEdges[std::to_underlying(swimmer->edge)];
                        // Splashing someone in the water, or splashed by someone.
                        if (swimmer->splashing.value > 0 || swimmer->splashed.value > 0)
                            person["splash"] = swimmer->splashing.value > 0 ? "splashing" : "splashed";
                    }
                    // In a pool, on a sun lounger or under a shower.
                    if (const auto* swimmer = r.try_get<simulation::Swimmer>(p.guest); swimmer != nullptr && swimmer->place >= 0)
                        person["pool_extra"] = swimmer->use == simulation::PoolUse::Lounge ? "lounger" : swimmer->use == simulation::PoolUse::Shower ? "shower" : "other";
                    // Off a diving board, how far with it, and whether it is a high one.
                    if (const auto* swimmer = r.try_get<simulation::Swimmer>(p.guest); swimmer != nullptr && swimmer->dive != simulation::DiveStep::None)
                    {
                        constexpr std::array<std::string_view, 6> kDiveSteps { "none", "climb", "walk", "jump", "fall", "surface" };
                        person["diving"] = kDiveSteps[std::to_underlying(swimmer->dive)];
                        const auto* door = errand != nullptr && r.valid(errand->target) ? r.try_get<simulation::PoolDoor>(errand->target) : nullptr;
                        const auto* pool = door != nullptr && r.valid(door->pool) ? r.try_get<simulation::SwimPool>(door->pool) : nullptr;
                        person["high_board"] = pool != nullptr && swimmer->board && static_cast<usize>(*swimmer->board) < pool->boards.size() && pool->boards[static_cast<usize>(*swimmer->board)].high;
                    }
                    // Stopped at a path item: on a bench, at a view, firing a water cannon.
                    if (const auto* linger = r.try_get<simulation::Linger>(p.guest))
                    {
                        person["lingering"] = kPathItemKinds.at(std::to_underlying(linger->at));
                        // Firing a water cannon, who they spray, by their place in the list.
                        if (linger->at == simulation::PathItemKind::WaterCannon && r.valid(linger->target))
                            if (const auto sprayed = std::ranges::find(park.shown_people, linger->target, &park::ShownPerson::guest); sprayed != park.shown_people.end())
                                person["spraying"] = sprayed - park.shown_people.begin();
                    }
                    // Stopped round someone: an entertainer's show, or a VIP for an autograph; or walking after the VIP.
                    if (const auto* watching = r.try_get<simulation::Watching>(p.guest))
                        person["watching"] = !watching->autograph ? "show" : watching->chasing ? "chasing" : "autograph";
                    // An entertainer in a show, the move they make now.
                    if (const auto* show = r.try_get<simulation::Show>(p.guest); show != nullptr && !show->moves.empty())
                    {
                        constexpr std::array<std::string_view, 9> kMoves { "wave", "idle1", "idle2", "dancelevel1", "dancelevel2", "dancelevel3", "falloverin", "falloverout", "dejection" };
                        person["show"] = kMoves[std::to_underlying(simulation::show_move_at(show).move)];
                    }
                    // Sliding down a slope, the motion they slide in.
                    if (const auto* drop = r.try_get<simulation::Dropped>(p.guest); drop != nullptr && state == "sliding")
                        person["slide"] = park::slide_motion(r.get<simulation::Pose>(p.guest).heading.value, drop->drift, p.staff);
                }
                out.push_back(std::move(person));
            }
            return out;
        });
        engine_.define("animals.list", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const save::model::TerrainGrid& g = park.grid;
            constexpr std::array<std::string_view, 10> kJobs { "crated", "idle", "strolling", "feeding", "sleeping", "birthing", "playing", "tranquilised", "awaiting_pickup", "playing_with_toy" };
            Json out = Json::array();
            for (const auto [e, animal, pose] : park.sim.registry.view<const simulation::Animal, const simulation::Pose>().each())
            {
                const glm::vec3 at = park::held_at(&park, e).value_or(pose.position); // Held, where it is drawn
                const Json tile { { "col", g.tile_size_x > 0 ? (at.x - g.origin_x) / g.tile_size_x : 0 }, { "row", g.tile_size_z > 0 ? (at.z - g.origin_z) / g.tile_size_z : 0 } };
                const auto* hunter = park.sim.registry.try_get<simulation::Hunter>(e);
                const auto* care_of = park.sim.registry.try_get<simulation::AnimalCare>(e);
                const auto* showing = park.sim.registry.try_get<simulation::ShowingOff>(e);
                // The motion it is drawn in, by slot; empty in its crate or before it is drawn.
                constexpr std::array<std::string_view, 31> kMotions { "Walk", "WalkSick", "Run", "Leap", "Stand", "StandSick", "Idle1", "Idle2", "EatIn", "EatLoop", "EatOut", "DrinkIn", "DrinkLoop", "DrinkOut", "SleepIn", "SleepLoop", "SleepOut", "Scratch", "InteractionA", "InteractionB", "HitObject", "ClickReaction", "", "", "", "TurnLeft20", "TurnLeft45", "TurnLeft90", "TurnRight20", "TurnRight45", "TurnRight90" };
                const auto drawn = std::ranges::find(park.drawn_animals.placed_animals, e);
                const usize slot = drawn == park.drawn_animals.placed_animals.end() ? kMotions.size() : std::to_underlying(park.drawn_animals.placed[static_cast<usize>(drawn - park.drawn_animals.placed_animals.begin())].motion);
                out.push_back(
                    { { "id", entt::to_integral(e) },
                      { "species", animal.species },
                      { "name", animal.name },
                      { "enclosure", animal.enclosure.value_or(-1) },
                      { "adult", animal.adult },
                      { "male", animal.male },
                      { "rescued", animal.rescued },
                      { "crated", animal.job == simulation::AnimalJob::Crated },
                      { "flying", animal.flying.value > 0 },
                      { "lifted", care_of != nullptr && care_of->lifted.has_value() },
                      { "showing_off", showing != nullptr && showing->there },
                      { "held", park.sim.registry.all_of<simulation::Held>(e) },
                      { "escaped", animal.escaped },
                      { "health", animal.health.value },
                      { "hunger", animal.hunger.value },
                      { "hunting", hunter != nullptr && hunter->quarry != entt::null ? static_cast<i64>(entt::to_integral(hunter->quarry)) : -1 },
                      { "pregnant", animal.due.has_value() },
                      { "birthing", animal.job == simulation::AnimalJob::Birthing },
                      { "motion", slot < kMotions.size() ? kMotions[slot] : "" },
                      { "playing_with", animal.job == simulation::AnimalJob::Playing && animal.partner != entt::null ? static_cast<i64>(entt::to_integral(animal.partner)) : -1 },
                      { "origin", animal.origin == simulation::AnimalOrigin::Bred ? "bred" : "bought" },
                      { "mother", animal.mother == entt::null ? -1 : static_cast<i64>(entt::to_integral(animal.mother)) },
                      { "generation", animal.generation },
                      { "job", kJobs.at(std::to_underlying(animal.job)) },
                      { "at", tile },
                      { "height", at.y } });
            }
            return out;
        });
        engine_.define("animals.toys", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const save::model::TerrainGrid& g = park.grid;
            Json out = Json::array();
            for (const auto [e, toy, pose] : park.sim.registry.view<const simulation::Toy, const simulation::Pose>().each())
                out.push_back(
                    { { "id", entt::to_integral(e) },
                      { "symbol", toy.symbol },
                      { "condition", toy.condition.value },
                      { "wear", toy.wear.value },
                      { "for_plant_eaters", toy.fit.plant_eaters },
                      { "for_meat_eaters", toy.fit.meat_eaters },
                      { "for_strong", toy.fit.strong },
                      { "food", simulation::edible(&toy) },
                      { "enclosure", toy.enclosure.value_or(-1) },
                      { "player", toy.player == entt::null ? -1 : static_cast<i64>(entt::to_integral(toy.player)) },
                      { "at", { { "col", g.tile_size_x > 0 ? (pose.position.x - g.origin_x) / g.tile_size_x : 0 }, { "row", g.tile_size_z > 0 ? (pose.position.z - g.origin_z) / g.tile_size_z : 0 } } } });
            return out;
        });
        engine_.define("animals.placeToy", [this](const Json& a) -> Json {
            park::ParkScene& park = park_of(park_);
            if (!a.at(0).is_string() || !a.at(1).is_object())
                throw std::invalid_argument("animals.placeToy takes a toy's symbol from the build lists and a tile { col, row }");
            const auto items = loaded_items(&park.build);
            const auto item = std::ranges::find_if(items, [&](const rct3::park::BuildItem& i) { return i.kind == rct3::park::BuildKind::AnimalToy && i.symbol == a[0].get<std::string>(); });
            if (item == items.end())
                return nullptr;
            const usize before = park.actions.changed.zoo.size();
            if (!apply_now(&park, simulation::actions::PlaceToy { .symbol = item->symbol, .overlay = item->overlay, .at = { a[1].at("col").get<i32>(), a[1].at("row").get<i32>() } }) || park.actions.changed.zoo.size() <= before)
                return nullptr;
            return Json(entt::to_integral(park.actions.changed.zoo.back().who));
        });
        engine_.define("animals.removeToy", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            return Json(apply_now(&park, simulation::actions::RemoveToy { .toy = e }).has_value());
        });
        engine_.define("animals.looks", [this](const Json& a) -> Json {
            const park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.all_of<simulation::Animal>(e))
                throw std::invalid_argument("animals.looks takes an animal's id from animals.list()");
            Json thoughts = Json::array();
            if (const auto* kept = park.sim.registry.try_get<simulation::AnimalThoughts>(e))
                for (const simulation::AnimalThought& t : kept->recent)
                    thoughts.push_back({ { "kind", std::to_underlying(t.kind) }, { "guest", t.guest }, { "time", t.time.value } });
            Json adopters = Json::array();
            const auto* adoption = park.sim.registry.try_get<simulation::Adoption>(e);
            if (adoption != nullptr)
                for (const simulation::Adopter& adopter : adoption->adopters)
                    adopters.push_back({ { "name", adopter.name }, { "signed_at", adopter.signed_at.value }, { "here", adopter.guest != entt::null && park.sim.registry.valid(adopter.guest) } });
            return Json { { "thoughts", std::move(thoughts) }, { "adopters", std::move(adopters) }, { "fee", adoption != nullptr ? adoption->fee.value : simulation::Adoption { }.fee.value } };
        });
        engine_.define("animals.setAdoptionFee", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            return Json(apply_now(&park, simulation::actions::SetAdoptionFee { .animal = e, .fee = { a.at(1).get<i64>() } }).has_value());
        });
        engine_.define("animals.calls", [this](const Json&) {
            Json out = Json::object();
            for (const auto& [sound, count] : park_of(park_).drawn_animals.called_since_open)
                out[sound] = count;
            return out;
        });
        engine_.define("animals.tranquilise", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.all_of<simulation::Animal>(e))
                throw std::invalid_argument("animals.tranquilise takes an animal's id from animals.list()");
            return Json(apply_now(&park, simulation::actions::TranquiliseAnimal { .animal = e }).has_value());
        });
        engine_.define("animals.open", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.any_of<simulation::Animal, simulation::Toy>(e))
                throw std::invalid_argument("animals.open takes an animal's id from animals.list() or a toy's from animals.toys()");
            park.animal_requested = e;
            return Json(nullptr);
        });
        engine_.define("animals.release", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.all_of<simulation::Animal>(e))
                throw std::invalid_argument("animals.release takes an animal's id from animals.list()");
            const simulation::actions::Outcome done = apply_now(&park, simulation::actions::ReleaseAnimal { .animal = e });
            if (!done && !done.error().told.empty())
                park.prizes.push_back(done.error().told);
            return Json(done.has_value());
        });
        engine_.define("animals.sell", [this](const Json& a) -> Json {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.all_of<simulation::Animal>(e))
                throw std::invalid_argument("animals.sell takes an animal's id from animals.list()");
            const auto price = park::animal_buy_price(&park, &park.sim.registry.get<simulation::Animal>(e));
            const units::Money got = price ? simulation::sale_price(*price, park.sim.registry.get<simulation::Animal>(e).health) : units::Money { };
            return apply_now(&park, simulation::actions::SellAnimal { .animal = e }) ? Json(got.value) : Json(nullptr);
        });
        engine_.define("animals.move", [this](const Json& a) {
            park::ParkScene& park = park_of(park_);
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            if (!park.sim.registry.valid(e) || !park.sim.registry.all_of<simulation::Animal>(e) || !a.at(1).is_object())
                throw std::invalid_argument("animals.move takes an animal's id from animals.list() and a tile { col, row }");
            // As the move button and a click on the tile do: onto the park's own land only.
            const save::model::Tile t { a[1].at("col").get<i32>(), a[1].at("row").get<i32>() };
            if (!park.grid.contains(t.col, t.row) || !rct3::park::owned_outright(&park.grid.at(t.col, t.row)) || !apply_now(&park, simulation::actions::PickUp { .who = e }))
                return Json(false);
            return Json(apply_now(&park, simulation::actions::SetDown { .who = e, .at = park::tile_point(&park.grid, t) }).has_value());
        });
        engine_.define("animals.shown", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            if (!park.shown_animal)
                return nullptr;
            const auto t = std::ranges::find(ui::screens::info::kAnimalTabs, park.animal_tab, &ui::screens::info::AnimalTabInfo::tab);
            return Json { { "id", entt::to_integral(*park.shown_animal) }, { "tab", t->help } };
        });
        engine_.define("animals.houses", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const save::model::TerrainGrid& g = park.grid;
            const auto& r = park.sim.registry;
            const auto tile = [&](glm::vec3 at) { return Json { { "col", g.tile_size_x > 0 ? (at.x - g.origin_x) / g.tile_size_x : 0 }, { "row", g.tile_size_z > 0 ? (at.z - g.origin_z) / g.tile_size_z : 0 } }; };
            constexpr std::array<std::string_view, 3> kSchedules { "infrequent", "normal", "often" };
            constexpr std::array<std::string_view, 5> kJobs { "idle", "strolling", "filling", "clearing", "swapping" };
            Json out = Json::array();
            for (const auto [e, house] : r.view<const simulation::AnimalHouse>().each())
            {
                Json keepers = Json::array();
                for (const auto [k, duty, pose] : r.view<const simulation::KeeperDuty, const simulation::Pose>().each())
                    if (duty.house == e)
                        keepers.push_back({ { "id", entt::to_integral(k) }, { "job", kJobs.at(std::to_underlying(duty.job)) }, { "target", duty.target != entt::null ? static_cast<i64>(entt::to_integral(duty.target)) : -1 }, { "at", tile(pose.position) } });
                const auto* care = r.try_get<simulation::HouseCare>(e);
                out.push_back({ { "id", entt::to_integral(e) }, { "object", house.object }, { "hut", house.hut }, { "enclosure", house.enclosure.value_or(-1) }, { "keepers", std::move(keepers) }, { "at", tile(house.troughs) }, { "schedule", kSchedules.at(std::to_underlying(house.schedule)) }, { "kind", care != nullptr ? care->kind : std::string { } } });
            }
            return out;
        });
        engine_.define("animals.care", [this](const Json& a) -> Json {
            const auto& r = park_of(park_).sim.registry;
            const entt::entity e = a.at(0).is_number_unsigned() ? entt::entity { a[0].get<entt::id_type>() } : entt::null;
            const auto* care = r.valid(e) ? r.try_get<simulation::AnimalCare>(e) : nullptr;
            if (care == nullptr)
                return nullptr;
            return Json { { "house", care->house }, { "space", care->space }, { "appetite", care->appetite }, { "sociability", care->sociability }, { "habitat", care->habitat.value }, { "mostHealth", care->most_health.value }, { "annoyed", care->annoyed }, { "warned", care->warned }, { "waterUse", care->water_use } };
        });
        engine_.define("animals.shownHouse", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            const entt::entity home = park.shown_prop && park.shown_prop->value < park.objects.size() ? park::animal_house_of(&park, &park.objects[park.shown_prop->value]) : entt::null;
            if (home == entt::null)
                return nullptr;
            using enum ui::screens::info::SceneryTab;
            const auto tab = park.prop_tab.value_or(Destroy);
            return Json { { "id", entt::to_integral(home) }, { "tab", tab == HouseDetails ? "details" : tab == HouseFeeding ? "feeding" : tab == HouseKeepers ? "keepers" : tab == HouseThoughts ? "thoughts" : "" } };
        });
        engine_.define("animals.dung", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const save::model::TerrainGrid& g = park.grid;
            Json out = Json::array();
            for (const auto [e, dung, pose] : park.sim.registry.view<const simulation::Dung, const simulation::Pose>().each())
                out.push_back({ { "enclosure", dung.enclosure.value_or(-1) }, { "size", dung.size }, { "col", g.tile_size_x > 0 ? (pose.position.x - g.origin_x) / g.tile_size_x : 0 }, { "row", g.tile_size_z > 0 ? (pose.position.z - g.origin_z) / g.tile_size_z : 0 } });
            return out;
        });
        engine_.define("animals.carcasses", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            const save::model::TerrainGrid& g = park.grid;
            Json out = Json::array();
            for (const auto [e, carcass, pose] : park.sim.registry.view<const simulation::Carcass, const simulation::Pose>().each())
                out.push_back({ { "species", carcass.species }, { "sunk", carcass.sunk.value }, { "col", g.tile_size_x > 0 ? (pose.position.x - g.origin_x) / g.tile_size_x : 0 }, { "row", g.tile_size_z > 0 ? (pose.position.z - g.origin_z) / g.tile_size_z : 0 } });
            return out;
        });
        engine_.define("rides.shown", [this](const Json&) -> Json {
            const park::ParkScene& park = park_of(park_);
            if (!park.shown || park.shown->kind != rct3::park::AttractionRef::Kind::Ride || park.shown->index >= park.rides.rides.size())
                return nullptr;
            const save::model::Ride& ride = park.rides.rides[park.shown->index];
            for (const ui::screens::info::AttractionTabInfo& t : ui::screens::info::attraction_tabs(ui::screens::info::attraction_kind(&ride), ride.base.state))
            {
                if (t.tab == park.info_tab)
                    return Json { { "ride", park.shown->index }, { "tab", t.help } };
            }
            return Json { { "ride", park.shown->index } };
        });
        engine_.define("build.placing", [this](const Json&) -> Json {
            const RidePlacing& p = park_of(park_).placing;
            if (!p.item)
                return nullptr;
            constexpr std::array<std::string_view, 4> kSteps { "ride", "entrance", "exit", "scenery" };
            constexpr std::array<std::string_view, 9> kProblems { "none", "not owned", "path", "blocked", "off water", "under water", "off path", "off enclosure", "into ground" };
            constexpr std::array<std::string_view, 3> kFlattens { "off", "sharp", "smooth" };
            Json placing { { "step", kSteps.at(static_cast<usize>(p.step)) },
                           { "problem", kProblems.at(static_cast<usize>(p.problem)) },
                           { "affordable", p.affordable },
                           { "flatten", kFlattens.at(static_cast<usize>(p.flatten)) },
                           { "levelling", p.levelling_cost.value },
                           { "price", p.item->price.value },
                           { "run", p.drag ? p.drag->fitting.size() : 0 },
                           { "scatter", std::to_underlying(p.scatter) },
                           { "held", p.held_height ? Json(*p.held_height) : Json() },
                           { "shown", std::format("{}/{}", p.panel_shown_overlay, p.panel_shown) },
                           { "ghost", !p.ghost_mesh.vertices.empty() },
                           { "arrow", !stall_arrow(&park_of(park_)).vertices.empty() } };
            if (p.site)
                placing["site"] = { { "col", p.site->col }, { "row", p.site->row }, { "turns", p.site->turn.value }, { "height", p.site->height } };
            return placing;
        });
        engine_.define("build.pooling", [this](const Json&) -> Json {
            const park::PoolTool& t = park_of(park_).pooling;
            if (!t.item)
                return nullptr;
            Json pooling { { "ghost", t.ghost.vertices.empty() || !t.ghost_of ? Json(nullptr) : Json(t.ghost_of->symbol) }, { "arrow", !t.arrow.vertices.empty() }, { "work", !t.work.vertices.empty() } };
            if (t.ghost_of && !t.ghost.vertices.empty())
                pooling["ghostAt"] = { { "col", t.ghost_of->col }, { "row", t.ghost_of->row }, { "height", t.ghost_of->base_height.value_or(0) } };
            return pooling;
        });
        engine_.define("build.sounds", [this](const Json&) -> Json { return Json { { "thumps", park_of(park_).built }, { "rumble", park_of(park_).land.rumble ? Json(*park_of(park_).land.rumble) : Json(nullptr) } }; });
        engine_.define("build.enclosing", [this](const Json&) -> Json {
            const park::ParkScene& scene = park_of(park_);
            const auto& m = scene.enclosing.marked;
            if (!scene.enclosing.corner || !m)
                return nullptr;
            i64 tiles = 0;
            for (usize i = 0; i < m->enclosures.tiles.size(); ++i)
                tiles += m->enclosures.tiles[i].has_value() != (i < scene.enclosures.tiles.size() && scene.enclosures.tiles[i].has_value()) ? 1 : 0;
            return Json { { "cost", m->cost.value }, { "tiles", tiles } };
        });
        engine_.define("structures.placing", [this](const Json&) -> Json {
            const StructureTools& t = park_of(park_).structures;
            if (t.tool != StructureTools::Tool::Place || !t.structure)
                return nullptr;
            constexpr std::array<std::string_view, 4> kProblems { "none", "not owned", "blocked", "path" };
            Json placing { { "name", t.structure->name }, { "items", t.ghost_items.size() }, { "problem", kProblems.at(static_cast<usize>(t.problem)) }, { "affordable", t.affordable }, { "cost", t.cost.value }, { "turns", t.turn.value }, { "height", t.height }, { "ghost", !t.ghost_mesh.vertices.empty() } };
            if (t.pointed_tile)
                placing["at"] = { { "col", t.pointed_tile->col }, { "row", t.pointed_tile->row } };
            return placing;
        });
        engine_.define("structures.marked", [this](const Json&) -> Json {
            const StructureTools& t = park_of(park_).structures;
            return std::ranges::count(t.marks, u8 { 1 });
        });
        engine_.define("park.sounds", [this](const Json&) {
            Json out = Json::object();
            for (const auto& [kind, count] : park_sounds_)
                out[kind] = count;
            return out;
        });
        engine_.define("rides.music", [this](const Json&) {
            Json playing = Json::array();
            for (const HeardMusic& m : ride_music_)
                playing.push_back({ { "file", m.file }, { "volume", m.volume } });
            return playing;
        });
        engine_.define("park.scenerySounds", [this](const Json&) { return Json(scenery_sounds_); });
        engine_.define("rides.list", [this](const Json&) {
            const park::ParkScene& park = park_of(park_);
            Json rides = Json::array();
            for (usize i = 0; i < park.rides.rides.size(); ++i)
            {
                const save::model::Ride& ride = park.rides.rides[i];
                const save::model::Station* station = ride.stations.empty() ? nullptr : &ride.stations.front();
                Json one { { "index", i },
                           { "name", ride.base.name },
                           { "symbol", ride.base.symbol },
                           { "overlay", ride.base.overlay_path },
                           { "flat", ride.kind == save::model::RideKind::Flat },
                           { "kind", std::array { "tracked", "flat", "facility", "gallery" }[std::to_underlying(ride.kind)] },
                           { "site", spot_json(ride.base.spot) },
                           { "entrance", spot_json(station ? station->entrance_spot : std::nullopt) },
                           { "exit", spot_json(station ? station->exit_spot : std::nullopt) },
                           { "joined", false },
                           { "fence", ride.fence_symbol },
                           { "fenceColours", ride.fence_colours },
                           { "music", ride.music },
                           { "demolished", ride.base.demolished },
                           { "graphSamples", ride.graphs.speed.size() } };
                for (const auto& [field, id] : { std::pair { "entranceItem", station ? station->entrance : 0 }, std::pair { "exitItem", station ? station->exit : 0 } })
                {
                    const auto door = id == 0 ? park.objects.end() : std::ranges::find(park.objects, id, &save::model::PlacedObject::id);
                    one[field] = door == park.objects.end() ? std::string { } : door->symbol;
                }
                Json stations = Json::array();
                for (const save::model::Station& s : ride.stations)
                    stations.push_back({ { "entrance", spot_json(s.entrance_spot) }, { "exit", spot_json(s.exit_spot) } });
                one["stations"] = std::move(stations);
                // A tracked ride whose track the park file does not resolve shows an empty one.
                const std::vector<save::model::TrackPiece> no_pieces;
                const std::vector<save::model::TrackPiece>& pieces = ride.track ? ride.track->pieces : no_pieces;
                if (ride.kind == save::model::RideKind::Tracked)
                {
                    one["pieces"] = pieces.size();
                    const rct3::park::track::TrackRules no_rules;
                    const rct3::park::track::TrackRules& rules = i < park.track_rules.size() ? park.track_rules[i] : no_rules;
                    one["tested"] = !rules.never_tested;
                    one["measured"] = !rct3::park::track::rated_without_lap(&rules, ride.mode);
                    one["trains"] = ride.trains.size();
                    one["carsPerTrain"] = ride.trains.empty() ? 0 : ride.trains.front().cars.size();
                    if (ride.cars_per_train)
                        one["passengerCars"] = *ride.cars_per_train;
                    one["train"] = ride.trains.empty() ? std::string { } : ride.trains.front().symbol.substr(0, ride.trains.front().symbol.find(':'));
                    Json symbols = Json::array();
                    for (const save::model::TrackPiece& p : pieces)
                        symbols.push_back(p.symbol);
                    one["track"] = std::move(symbols);
                    Json track_colours = Json::array();
                    for (const save::model::TrackPiece& p : pieces)
                        track_colours.push_back(std::vector<i32>(p.colours.begin(), p.colours.end()));
                    one["trackColours"] = std::move(track_colours);
                    Json platforms = Json::array();
                    Json platform_colours = Json::array();
                    for (const save::model::TrackPiece& p : pieces)
                        for (const save::model::PlacedObject& o : p.platform ? park.objects : std::vector<save::model::PlacedObject> { })
                            if (o.owner_ref == p.platform->id && o.id != p.platform->id && !o.hidden)
                            {
                                platforms.push_back(o.symbol);
                                platform_colours.push_back(std::vector<i32>(o.colours.begin(), o.colours.end()));
                            }
                    one["platforms"] = std::move(platforms);
                    Json decks = Json::array();
                    for (const save::model::TrackPiece& p : pieces)
                        if (p.platform)
                            decks.push_back({ { "col", p.platform->tile_x }, { "row", p.platform->tile_z }, { "height", p.platform->height }, { "turn", p.platform->direction } });
                    one["platformSquares"] = std::move(decks);
                    one["platformColours"] = std::move(platform_colours);
                    Json arms = Json::array();
                    for (const save::model::TrackPiece& p : pieces)
                        arms.push_back(p.arm_angles ? Json(std::vector<f32>(p.arm_angles->begin(), p.arm_angles->end())) : Json(nullptr));
                    one["arms"] = std::move(arms);
                    // Where its cars stand now, as map points above the ground.
                    Json cars = Json::array();
                    const auto fits = park.car_fits.find(save::model::RideIndex { i });
                    usize in_train = 0;
                    std::optional<usize> last_train;
                    for (usize k = 0; k < park.car_spots.size() && k < park.car_places.size(); ++k)
                    {
                        if (park.car_spots[k].ride != save::model::RideIndex { i })
                            continue;
                        in_train = last_train == park.car_spots[k].train ? in_train + 1 : 0;
                        last_train = park.car_spots[k].train;
                        const glm::vec3 at = park.car_places[k][3];
                        const f32 col = (at.x - park.grid.origin_x) / park.grid.tile_size_x;
                        const f32 row = (at.z - park.grid.origin_z) / park.grid.tile_size_z;
                        // Facing: radians round the vertical its +Z points, 0 along +Z.
                        Json car = { { "col", col }, { "row", row }, { "up", at.y - park.grid.height_at(at.x, at.z).value_or(0) }, { "facing", std::atan2(park.car_places[k][2].x, park.car_places[k][2].z) } };
                        if (park.car_spots[k].lift)
                            car["lift"] = true;
                        else if (fits != park.car_fits.end() && !fits->second.empty())
                        {
                            // How high its links couple on, or a link's ends.
                            const rct3::park::object::CarFit& fit = fits->second[std::min(in_train, fits->second.size() - 1)];
                            const glm::vec3 couples { park.car_places[k] * glm::vec4(fit.on_track + glm::vec3(0, fit.link_height, 0), 1) };
                            car["couplesUp"] = couples.y - park.grid.height_at(couples.x, couples.z).value_or(0);
                        }
                        if (const auto boned = std::ranges::find(park.boned_cars, k, &park::ParkScene::BonedCar::car); boned != park.boned_cars.end() && boned->stroke)
                            car["stroke"] = std::array { "both", "left", "right" }[std::to_underlying(*boned->stroke)];
                        // How steeply it climbs or falls, and how far from upright the part moving on it leans as drawn.
                        car["pitch"] = std::asin(std::clamp(glm::normalize(glm::vec3(park.car_places[k][2])).y, -1.0f, 1.0f));
                        if (const auto arm = std::ranges::find(park.arm_cars, k, &park::ParkScene::ArmCar::car); arm != park.arm_cars.end() && arm->part)
                            car["partTilt"] = std::acos(std::clamp(glm::normalize(glm::mat3(park.car_places[k] * arm->seats * arm->part->pivot) * arm->part->up).y, -1.0f, 1.0f));
                        cars.push_back(std::move(car));
                    }
                    one["cars"] = std::move(cars);
                }
                if (ride.kind == save::model::RideKind::Gallery)
                {
                    one["excitement"] = ride.assessment.valid ? Json(ride.assessment.excitement) : Json(nullptr);
                    Json panels = Json::array();
                    for (const save::model::Ride::GalleryPanel& panel : ride.panels)
                        panels.push_back(spot_json(panel.spot));
                    one["panels"] = std::move(panels);
                }
                const entt::entity e = i < park.ride_entities.size() ? park.ride_entities[i] : entt::null;
                const auto& registry = park.sim.registry;
                // A facility is run as a shop: where it serves from and how many it has served.
                if (ride.kind == save::model::RideKind::Special || ride.kind == save::model::RideKind::Gallery)
                    for (const auto [_, a] : registry.view<const simulation::Attraction>().each())
                        if (a.saved == ride.base.id)
                        {
                            one["joined"] = true;
                            one["customers"] = a.customers;
                            if (a.entrance && a.entrance->value < park.sim.paths.nodes().size())
                                one["servedFrom"] = { { "col", park.sim.paths.nodes()[a.entrance->value].tile.col }, { "row", park.sim.paths.nodes()[a.entrance->value].tile.row } };
                        }
                if (e != entt::null && registry.valid(e))
                {
                    one["joined"] = true;
                    // How many of the simulation's attractions are this ride: one, unless it was taken on twice.
                    usize simulated = 0;
                    for (const auto [_, a] : registry.view<const simulation::Attraction>().each())
                        simulated += a.saved == ride.base.id ? 1 : 0;
                    one["simulated"] = simulated;
                    if (const auto* fleet = registry.try_get<simulation::Trains>(e))
                    {
                        one["running"] = fleet->trains.size();
                        one["moving"] = std::ranges::count_if(fleet->trains, [](const simulation::Coaster& c) { return c.running; });
                        one["lapSamples"] = fleet->lap.speed.size();
                        one["lapTime"] = fleet->lap_time.value;
                        Json legs = Json::array();
                        for (const simulation::Trains::Leg& leg : fleet->lap_legs)
                            legs.push_back({ { "time", leg.time.value }, { "length", leg.length.value }, { "exit", leg.exit }, { "entrance", leg.entrance } });
                        one["lapLegs"] = std::move(legs);
                        Json at = Json::array();
                        for (usize t = 0; t < fleet->trains.size(); ++t)
                        {
                            const simulation::Coaster& c = fleet->trains[t];
                            const auto standing = simulation::standing_at(&c);
                            const auto held = simulation::held_in_station(&c);
                            constexpr std::array kPhases { "Boarding", "Engaging", "Rising", "AtTop", "Releasing", "Leaving" };
                            constexpr std::array kDoors { "shut", "opening", "open", "closing" };
                            Json swings = Json::array();
                            for (const simulation::Swing& swing : c.swings)
                                swings.push_back(swing.angle.value);
                            Json spins = Json::array();
                            Json spin_rates = Json::array();
                            for (const simulation::Spin& spin : c.spins)
                            {
                                spins.push_back(spin.angle.value);
                                spin_rates.push_back(spin.rate.value);
                            }
                            Json turned = Json::array();
                            for (usize k = 0; k < static_cast<usize>(std::max(c.cars, 0)); ++k)
                                turned.push_back(simulation::turned_round(&c, k, c.at).value);
                            const Json lift = c.lifted ? Json { { "phase", kPhases[std::to_underlying(c.lifted->phase)] }, { "aboard", c.lifted->aboard.value } } : Json(nullptr);
                            at.push_back(
                                { { "front", c.at }, { "speed", c.speed }, { "lean", c.trough ? Json(c.lean.value) : Json(nullptr) }, { "swings", swings }, { "spins", spins }, { "spinRates", spin_rates }, { "length", c.train_length }, { "station", standing ? Json(*standing) : Json(nullptr) }, { "held", held ? Json(*held) : Json(nullptr) }, { "riders", t < fleet->riders.size() ? fleet->riders[t].size() : 0 }, { "doors", kDoors[std::to_underlying(c.doors)] }, { "lift", lift }, { "turned", turned } });
                        }
                        one["trainsAt"] = std::move(at);
                        if (const auto* race = registry.try_get<simulation::Race>(e))
                        {
                            constexpr std::array kStages { "grid", "running", "over" };
                            Json lanes = Json::array();
                            for (const simulation::Racer& k : race->racers)
                                lanes.push_back(k.lane);
                            one["race"] = { { "stage", kStages[std::to_underlying(race->stage)] }, { "winner", race->winner ? Json(*race->winner) : Json(nullptr) }, { "laps", race->laps }, { "lanes", std::move(lanes) } };
                        }
                        one["trackLength"] = fleet->trains.empty() ? 0.0f : fleet->trains.front().length();
                    }
                    if (const auto* a = registry.try_get<simulation::Attraction>(e))
                    {
                        one["customers"] = a->customers;
                        one["price"] = a->price.value;
                        one["open"] = a->open;
                        if (const auto* upkeep = registry.try_get<simulation::Upkeep>(e))
                            one["broken"] = upkeep->broken;
                        one["onPaths"] = a->entrance.has_value();
                        // Where the guests walking to it are now.
                        Json heading = Json::array();
                        for (const auto [g, errand, pose] : registry.view<const simulation::Errand, const simulation::Pose>().each())
                            if (errand.kind == simulation::ErrandKind::Heading && errand.target == e)
                                heading.push_back({ { "col", (pose.position.x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (pose.position.z - park.grid.origin_z) / park.grid.tile_size_z } });
                        one["heading"] = std::move(heading);
                    }
                    if (const auto* c = registry.try_get<simulation::CycleRide>(e))
                    {
                        one["capacity"] = c->capacity;
                        one["cycleSeconds"] = simulation::cycle_seconds(c);
                        one["queue"] = c->queue.size();
                        one["queueLine"] = c->line.size();
                        one["stops"] = c->stops.size();
                        // The path tile its first station lets riders out onto.
                        if (c->exit)
                            one["exitAt"] = { { "col", park.sim.paths.nodes()[c->exit->value].tile.col }, { "row", park.sim.paths.nodes()[c->exit->value].tile.row } };
                        // A tracked ride's riders are aboard its trains.
                        usize riders = c->riders.size();
                        if (const auto* fleet = registry.try_get<simulation::Trains>(e))
                            for (const auto& aboard : fleet->riders)
                                riders += aboard.size();
                        one["riders"] = riders;
                        one["ratings"] = { c->excitement.value, c->intensity.value, c->nausea.value };
                        // A lazy river: its length, how many of its stations a pool complex joins, and the squares
                        // beside them that join them.
                        if (const auto* river = registry.try_get<simulation::River>(e))
                        {
                            one["trackLength"] = river->course.length();
                            one["riverStations"] = river->stations.size();
                            one["riverJoined"] = std::ranges::count_if(river->stations, [&](const simulation::River::Station& s) { return registry.valid(s.pool); });
                            Json squares = Json::array();
                            for (const simulation::River::Station& s : river->stations)
                                if (registry.valid(s.pool))
                                    squares.push_back({ { "col", (s.square.x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (s.square.z - park.grid.origin_z) / park.grid.tile_size_z }, { "up", s.square.y } });
                            one["riverSquares"] = std::move(squares);
                        }
                    }
                    if (const auto* climb = registry.try_get<simulation::ClimbSlide>(e))
                    {
                        one["climbWays"] = climb->ways.size();
                        const glm::vec3 foot = climb->ways.front().course.points.front();
                        one["climbFoot"] = { { "col", (foot.x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (foot.z - park.grid.origin_z) / park.grid.tile_size_z }, { "up", foot.y } };
                    }
                    if (const auto* wrecks = registry.try_get<simulation::Wrecks>(e))
                    {
                        Json flying = Json::array();
                        for (const auto& cars : wrecks->trains)
                            for (const simulation::Wreck& w : cars)
                                flying.push_back({ { "col", (w.at.x - park.grid.origin_x) / park.grid.tile_size_x }, { "row", (w.at.z - park.grid.origin_z) / park.grid.tile_size_z }, { "up", w.at.y - park.grid.height_at(w.at.x, w.at.z).value_or(0) }, { "state", w.state == simulation::WreckState::Flying ? "flying" : w.state == simulation::WreckState::Burning ? "burning" : "gone" } });
                        one["crashes"] = wrecks->crashes;
                        one["wrecks"] = std::move(flying);
                    }
                }
                rides.push_back(std::move(one));
            }
            return rides;
        });
        engine_.define("map.water", [this](const Json&) {
            grid_of(park_);
            Json lakes = Json::array();
            for (const save::model::WaterBody& b : park_->footpaths.water.bodies)
                lakes.push_back({ { "level", b.level }, { "triangles", b.tris.size() } });
            return lakes;
        });
        engine_.define("map.waterfalls", [this](const Json&) {
            const save::model::TerrainGrid& g = grid_of(park_);
            Json falls = Json::array();
            for (const save::model::Waterfall& f : park_->footpaths.waterfalls)
            {
                const glm::vec3 land = rct3::park::waterfall_point(&f, 1.0f);
                const f32 x = (f.lip_left.x + f.lip_right.x) / 2;
                const f32 z = (f.lip_left.z + f.lip_right.z) / 2;
                falls.push_back({ { "col", (x - g.origin_x) / g.tile_size_x }, { "row", (z - g.origin_z) / g.tile_size_z }, { "landCol", (land.x - g.origin_x) / g.tile_size_x }, { "landRow", (land.z - g.origin_z) / g.tile_size_z }, { "top", f.top.y }, { "bottom", f.bottom.y }, { "width", std::hypot(f.lip_right.x - f.lip_left.x, f.lip_right.z - f.lip_left.z) } });
            }
            return falls;
        });
    }

    void ScriptHost::tick(render::Device* device, park::ParkScene* park, FrontEndScene* front)
    {
        wheel_ = 0; // Turned for one frame only
        if (quit_)
            return;
        device_ = device;
        park_ = park;
        front_ = front;
        const scripting::ScriptState state = engine_.tick();
        device_ = nullptr;
        if (state == scripting::ScriptState::Failed)
        {
            fail(engine_.error());
        }
        else if (state == scripting::ScriptState::Finished && !quit_)
            quit_ = 0;
    }

    std::optional<ScriptHost::Pointer> ScriptHost::pointer(const render::Device* device) const
    {
        if (!at_)
            return std::nullopt;
        const render::Extent view = device->extent();
        return Pointer { at_->x * static_cast<f32>(view.width), at_->y * static_cast<f32>(view.height), down_, right_, middle_, shift_, control_, wheel_ };
    }

    void ScriptHost::write(std::string_view line, bool error)
    {
        if (error)
            logging::logger("script").error("{}", line);
        else
            logging::logger("script").info("{}", line);
        if (report_log_)
            report_log_ << (error ? "error: " : "") << line << std::endl;
    }

    void ScriptHost::fail(std::string_view why)
    {
        write(why, true);
        quit_ = 1;
    }

    std::optional<std::pair<ui::Widget&, f32>> ScriptHost::shown_root() const
    {
        if (device_ == nullptr)
            return std::nullopt;
        if (park_ != nullptr)
            return std::pair<ui::Widget&, f32> { park_->desktop->root(), park::park_interface_scale(device_, park_) };
        if (front_ != nullptr)
            return std::pair<ui::Widget&, f32> { front_->live->desktop.root(), front_end_scale(device_, front_) };
        if (first_run_ != nullptr)
            return std::pair<ui::Widget&, f32> { first_run_->root(), first_run_scale_ };
        return std::nullopt;
    }

    std::optional<ScriptHost::CareerRequest> ScriptHost::take_career()
    {
        return std::exchange(career_, std::nullopt);
    }

    std::optional<ScriptHost::ParkRequest> ScriptHost::take_park()
    {
        return std::exchange(open_, std::nullopt);
    }

    std::optional<std::filesystem::path> ScriptHost::take_screenshot()
    {
        return std::exchange(screenshot_, std::nullopt);
    }

    void ScriptHost::recorded(const video::RecordResult* result)
    {
        recording_ = false;
        recorded_ = { { "frames", result->frames }, { "samples", result->samples }, { "sampleRate", result->sample_rate }, { "seconds", result->length.value }, { "path", result->path.filename().string() } };
        if (result->problem)
            recorded_["problem"] = *result->problem;
    }

} // namespace rct3::scene
