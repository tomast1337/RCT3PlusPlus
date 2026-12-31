// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/camera_recorder.hpp"

#include "logging/log.hpp"
#include "park/camera_flight.hpp"
#include "scene/park/scene.hpp"
#include "simulation/park/messages.hpp"
#include "strings/unicode.hpp"
#include "ui/game_style.hpp"
#include "ui/interface_assets.hpp"
#include "ui/screens/park_view/camera_recorder.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        constexpr std::string_view kRecorderName = "camera_recorder";
        constexpr std::string_view kFlightExtension = ".fcr";
        constexpr units::Seconds kRecordGap { 0.5f };   ///< Chosen by eye: between the points recorded while the view moves
        constexpr units::Seconds kWaypointGap { 3.0f }; ///< Chosen by eye: from the point before to a waypoint added

        using ui::screens::park_view::CameraRecorderWindow;
        using ui::screens::park_view::RecorderCommand;

        /// The file of the flight named `name`, in the player's folder; none for a name that is no plain file name.
        std::optional<std::filesystem::path> flight_file(const ParkScene* scene, std::string_view name)
        {
            const std::filesystem::path file = std::filesystem::path(name).replace_extension(kFlightExtension);
            if (name.empty() || file.filename() != file || name.starts_with('.') || !scene->saves.data)
                return std::nullopt;
            const auto folder = scene->saves.data->make_folder(config::UserFolder::CameraFlights);
            if (!folder)
            {
                logging::logger("park").warning("camera flights: {}", folder.error());
                return std::nullopt;
            }
            return *folder / file;
        }

    } // namespace

    void open_camera_recorder(ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (desktop.root().find(kRecorderName))
            return;
        // The interface's layout was checked when the program started.
        auto held = ui::screens::park_view::build_camera_recorder(scene->layout, &*assets->strings);
        if (!held)
            return;
        std::array<std::u16string, static_cast<usize>(RecorderCommand::Count_)> texts;
        std::ranges::transform(ui::screens::park_view::kRecorderButtons, texts.begin(), [&](std::string_view key) { return std::u16string(assets->strings->get(key)); });
        const ui::widgets::WindowStyle style = ui::game_skins::window_style(&assets->palette);
        auto& window = desktop.root().add<CameraRecorderWindow>(std::string(kRecorderName), &style, std::move(*held), std::u16string(assets->strings->get("FlyingCameraDialog_Title")), std::move(texts), std::u16string(assets->strings->get(ui::screens::park_view::kRecorderSmoothing)));
        window.icon = "Guest_Camera";
    }

    bool play_camera_flight(ParkScene* scene, usize flight, rct3::park::Easing easing)
    {
        ParkCameraRecorder& r = scene->recorder;
        if (flight >= r.flights.size() || r.flights[flight].points.empty())
            return false;
        r.recording = false;
        r.playing = flight;
        scene->camera_flight = ParkScene::CameraFlight { .keys = rct3::park::flight_keys(&r.flights[flight], easing) };
        return true;
    }

    void update_camera_recorder(ParkScene* scene, const ui::InterfaceAssets* assets, units::Seconds elapsed)
    {
        ParkCameraRecorder& r = scene->recorder;
        if (!scene->camera_flight)
            r.playing.reset();
        auto window = scene->desktop->root().find_as<CameraRecorderWindow>(kRecorderName);
        if (!window || window->closing())
        {
            r.recording = false;
            return;
        }
        if (r.picked && *r.picked >= r.flights.size())
            r.picked.reset();
        const auto picked_now = window->picked();
        if (picked_now != r.picked)
        {
            r.picked = picked_now;
            r.recording = false;
            if (r.picked)
                window->show_name(strings::to_utf16(r.flights[*r.picked].name));
        }
        // The list is filled again only when a flight is added, taken away or renamed.
        bool names_changed = window->flight_count() != r.flights.size();
        if (window->take_rename() && r.picked)
        {
            r.flights[*r.picked].name = strings::to_utf8(window->name());
            names_changed = true;
        }

        // 1. The player's commands.
        while (const auto command = window->take_command())
        {
            rct3::park::CameraFlight* flight = r.picked ? &r.flights[*r.picked] : nullptr;
            switch (*command)
            {
                case RecorderCommand::Play:
                    if (scene->camera_flight && r.playing == r.picked && scene->camera_flight->paused)
                        scene->camera_flight->paused = false;
                    else if (r.picked)
                        (void)play_camera_flight(scene, *r.picked, window->smoothing() ? rct3::park::Easing::Bezier : rct3::park::Easing::Linear);
                    break;
                case RecorderCommand::Pause:
                    if (scene->camera_flight && r.playing)
                        scene->camera_flight->paused = !scene->camera_flight->paused;
                    break;
                case RecorderCommand::Stop:
                    if (r.playing)
                        scene->camera_flight.reset();
                    r.playing.reset();
                    break;
                case RecorderCommand::Record:
                case RecorderCommand::Waypoint:
                case RecorderCommand::New:
                {
                    if (*command == RecorderCommand::Record && r.recording)
                    {
                        r.recording = false;
                        break;
                    }
                    // A new flight, or a recording or waypoint with none picked, starts one.
                    if (*command == RecorderCommand::New || flight == nullptr)
                    {
                        names_changed = true;
                        r.flights.push_back({ .name = std::format("{} {}", strings::to_utf8(assets->strings->get("Rct3pp_CameraRecorder_NewName")), r.flights.size() + 1), .flags = 0 });
                        r.picked = r.flights.size() - 1;
                        flight = &r.flights.back();
                        window->show_name(strings::to_utf16(flight->name));
                    }
                    if (*command == RecorderCommand::New)
                        break;
                    if (r.playing)
                        scene->camera_flight.reset();
                    r.playing.reset();
                    const units::Seconds gap = flight->points.empty() ? units::Seconds { } : kWaypointGap;
                    if (*command == RecorderCommand::Waypoint || flight->points.empty())
                        flight->points.push_back(rct3::park::flight_point(&scene->camera, gap.value));
                    r.recording = *command == RecorderCommand::Record;
                    r.since_point = { };
                    break;
                }
                case RecorderCommand::Delete:
                    if (r.picked)
                    {
                        if (r.playing)
                            scene->camera_flight.reset();
                        r.playing.reset();
                        r.recording = false;
                        r.flights.erase(r.flights.begin() + static_cast<std::ptrdiff_t>(*r.picked));
                        names_changed = true;
                        r.picked.reset();
                    }
                    break;
                case RecorderCommand::Save:
                    if (flight != nullptr)
                    {
                        const auto path = flight_file(scene, flight->name);
                        const auto bytes = rct3::park::write_flight(flight);
                        std::ofstream out;
                        if (path && bytes)
                            out.open(*path, std::ios::binary | std::ios::trunc);
                        if (out && out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size())))
                            simulation::park::post(&scene->park.messages, { .text_key = "Rct3pp_CameraRecorder_Saved", .subject_name = path->string() });
                        else
                            logging::logger("park").warning("camera flight {}: not saved", flight->name);
                    }
                    break;
                case RecorderCommand::Load:
                {
                    const std::string name = strings::to_utf8(window->name());
                    const auto path = flight_file(scene, name);
                    std::ifstream in;
                    if (path)
                        in.open(*path, std::ios::binary);
                    const std::vector<char> chars { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
                    auto read = rct3::park::read_flight(std::as_bytes(std::span(chars)));
                    if (!in || !read)
                    {
                        logging::logger("park").warning("camera flight {}: {}", name, read ? "no such file" : rct3::park::to_string(read.error()));
                        break;
                    }
                    r.flights.push_back(std::move(*read));
                    names_changed = true;
                    r.picked = r.flights.size() - 1;
                    window->show_name(strings::to_utf16(r.flights.back().name));
                    break;
                }
                case RecorderCommand::Count_:
                    break;
            }
        }

        // 2. Recording: the view every kRecordGap, so a view held still is held as long when played.
        if (r.recording && r.picked && !scene->camera_flight)
        {
            r.since_point += elapsed;
            if (r.since_point >= kRecordGap)
            {
                r.flights[*r.picked].points.push_back(rct3::park::flight_point(&scene->camera, r.since_point.value));
                r.since_point = { };
            }
        }

        // 3. What it shows.
        if (names_changed)
        {
            std::vector<std::u16string> names;
            std::ranges::transform(r.flights, std::back_inserter(names), [](const rct3::park::CameraFlight& f) { return strings::to_utf16(f.name); });
            window->set_flights(std::move(names));
        }
        window->pick(r.picked);
        window->show({ .recording = r.recording, .playing = r.playing.has_value(), .paused = r.playing && scene->camera_flight && scene->camera_flight->paused });
    }

} // namespace rct3::scene::park
