// SPDX-License-Identifier: GPL-3.0-or-later
//
// The flying camera's recorder: the window a park's camera flights are recorded, played and kept in. On the left the
// park's flights by name; beside them buttons that play the flight picked from its start, pause it and go on, and
// stop it, record the view as it moves, add the view as it stands as a waypoint, make a new flight and delete the
// one picked; a toggle for smoothing, which plays the flight along curves rather than straight from point to point;
// a box with the picked flight's name, which is also the name of its file, and buttons that load a flight from that
// file and save the picked one to it.
//
// The window knows nothing of the flights: the owner lists them, takes the player's commands, and marks what is
// under way (recording, playing, paused).
//
// The window's size and what it holds are the layout file's part "park.camera_recorder" (build_camera_recorder).
#pragma once

#include "core/types.hpp"
#include "ui/layout.hpp"
#include "ui/widget.hpp"
#include "ui/widgets/button.hpp"
#include "ui/widgets/edit_box.hpp"
#include "ui/widgets/list_box.hpp"
#include "ui/widgets/window.hpp"

#include <array>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rct3::ui::screens::park_view
{

    inline constexpr std::string_view kCameraRecorderPart = "park.camera_recorder";

    /// What the player asked of the recorder.
    enum class RecorderCommand : u8
    {
        Play,
        Pause,
        Stop,
        Record,
        Waypoint,
        New,
        Delete,
        Load,
        Save,
        Count_, ///< Number of commands; not a command
    };

    /// The recorder's buttons by name, by RecorderCommand.
    inline constexpr std::array<std::string_view, static_cast<usize>(RecorderCommand::Count_)> kRecorderButtons = {
        "Rct3pp_CameraRecorder_Play", "Rct3pp_CameraRecorder_Pause", "Rct3pp_CameraRecorder_Stop", "Rct3pp_CameraRecorder_Record", "Rct3pp_CameraRecorder_Waypoint", "FlyingCameraDialog_NewRoute", "FlyingCameraDialog_DeleteRoute", "Rct3pp_CameraRecorder_Load", "Rct3pp_CameraRecorder_Save",
    };
    inline constexpr std::string_view kRecorderFlights = "flights";
    inline constexpr std::string_view kRecorderName = "name";
    inline constexpr std::string_view kRecorderSmoothing = "Rct3pp_CameraRecorder_Smoothing";

    /// The layout's part "park.camera_recorder", built: an error when it has no size or lacks a widget the window
    /// finds by name.
    [[nodiscard]] std::expected<std::unique_ptr<Widget>, std::string> build_camera_recorder(const InterfaceLayout* layout, const StringTable* strings);

    /// What is under way, as the buttons show it.
    struct RecorderState
    {
        bool recording = false;
        bool playing = false;
        bool paused = false;
    };

    class CameraRecorderWindow : public widgets::Window
    {
    public:
        /// `held` is what build_camera_recorder gave; `texts` the buttons' words, by RecorderCommand, and
        /// `smoothing_text` the smoothing button's.
        CameraRecorderWindow(std::string name, const widgets::WindowStyle* style, std::unique_ptr<Widget> held, std::u16string title, std::array<std::u16string, static_cast<usize>(RecorderCommand::Count_)> texts, std::u16string smoothing_text);

        /// Lists `names`, keeping the one picked while it is still there.
        void set_flights(std::vector<std::u16string> names);
        [[nodiscard]] usize flight_count() const
        {
            return flights_->items.size();
        }
        void pick(std::optional<usize> flight);
        [[nodiscard]] std::optional<usize> picked() const
        {
            return flights_->selected();
        }
        /// The name in the box; it names the flight picked and its file.
        [[nodiscard]] const std::u16string& name() const
        {
            return name_box_->text;
        }
        /// Shows `name` in the box, unless the player is typing in it.
        void show_name(const std::u16string& name);
        /// Whether the player changed the name in the box since the last call.
        [[nodiscard]] bool take_rename()
        {
            return name_box_->take_change();
        }
        [[nodiscard]] bool smoothing() const;
        void show(RecorderState state);
        [[nodiscard]] std::optional<RecorderCommand> take_command();

        void update(const UpdateContext& context) override;

    private:
        std::array<widgets::Button*, static_cast<usize>(RecorderCommand::Count_)> buttons_ { };
        widgets::ListBox* flights_ = nullptr;
        widgets::EditBox* name_box_ = nullptr;
        widgets::Button* smoothing_ = nullptr;
    };

} // namespace rct3::ui::screens::park_view
