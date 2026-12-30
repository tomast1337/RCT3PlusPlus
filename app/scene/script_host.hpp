// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game as scripts see it (rct3pp --script FILE.js). A script plays the game as a player would: it moves
// the pointer, presses and lets go, clicks widgets by name, then looks at what happened in the park. Each
// frame the host moves the script on and hands its pointer to the game in place of the real one.
//
// What scripts get, besides the engine's own frames() and log() (scripting/script_engine.hpp); positions are
// shares of the game's view, 0 to 1 from the top-left corner:
//
//   until(check, limit, what)  waits frames until check() holds; throws after `limit` frames (300)
//   pointer.move(x, y), pointer.press(), pointer.release(), pointer.click(x, y), pointer.drag(from, to, frames)
//   pointer.wheel(n)    turns the wheel `n` notches for one frame, positive away from the user
//   pointer.shift(on)   holds Shift down with the pointer, or lets it go
//   pointer.control(on) holds Control down with the pointer, or lets it go
//   keys.press(combo)   presses the keys written as "Ctrl+V", "Shift+Left" or "Enter" for a frame, as the window
//                       reports them, so the user's key bindings apply
//   keys.type(text)     types `text` for a frame
//   keys.hold(combo, on) holds the keys written as keys.press takes them down, or lets them go, for the keys that
//                       act while held (the camera's moves, driving the racer)
//   clipboard.get(), clipboard.set(text)  the system clipboard's text
//   ui.find(path)       the middle of the widget at `path` ("tools/Land"), with `on` for a switch and `text` for
//                       an edit box or a label, or undefined when it is not shown; the park's widgets while a park is open, else the front end's
//   ui.click(path)      moves there, presses and lets go, a frame each
//   ui.toggle(path, on) clicks the switch at `path` when it is not already `on`
//   ui.children(path)   the names of the shown widgets in the one at `path`, in order, or undefined when it is
//                       not shown
//   ui.tree(path)       the widget at `path` ("" for the top) and all it holds, as laid out: { name, path, kind, rect:
//                       [left, top, right, bottom] in the units layout files measure in, hidden?, children? }, or
//                       undefined when there is none (ui/layout.hpp)
//   ui.layoutInspector()    what the layout inspector (scene/layout_inspector.hpp) shows in its developer windows, which
//                           ui.find does not reach: { part, hovered, picked, problem?, parts: [{ name, built }] }
//   ui.reloadLayout(files)  reads the layout files again now (ui/layout.hpp) and resolves with { parts, problem? }:
//                       the parts whose widgets were built again, and what was wrong when the files were set aside.
//                       `files`, when given, are written to the user's layout folder first, { "mine.json": its
//                       text }; one with no text is taken away
//   screenshot(name)    saved to the screenshots folder, or as NN_name.png in the report folder when there is
//                       one; resolves once it is written
//   record.start({ path, fps, playbackFps, audio, size })  records a video with sound from the next frame
//                       (video/recording.hpp): `path` a plain file name (recording.mp4) in the report folder, else
//                       the screenshots folder; `fps` frames a game second (30), the game running in step with them;
//                       `playbackFps` frames the file shows a second (as fps), fewer for slow motion; `audio` the
//                       sound (slowed in slow motion; by default only at normal speed); `size` { width, height } of
//                       the window, set first; `developerWindows` keeps the developer windows in the video, which
//                       leaves them out by default; `hideInterface` leaves the park's interface out of it
//   record.stop()       ends it and resolves with { frames, samples, sampleRate, seconds, path, problem? }: the
//                       frames and sound frames written, how long the file plays and where it is
//   record.active()     whether a recording runs or is about to start
//   args()              the script's own arguments, those after `--` on the command line
//   report(file, text)  writes `text` to `file` in the report folder; false when there is none
//   quit(code)          leaves the game with `code` (also when the script ends: 0, or 1 when it failed)
//   park.open(path, { sandbox, designer })  opens the park at `path` in the game's folder and waits until it
//                       shows; played as a sandbox unless `sandbox` is false, as the coaster designer when `designer`
//   park.advance(seconds)  runs the park on `seconds` of its time without drawing them, a step of its
//                       simulation at a time; park.advanceUntil(check, seconds, what) a park second at a time
//                       until check() holds
//   career.start(i, game)  starts scenario `i` of the first career of `game` (0 the original, the default),
//                       made when there is none, as its map's New does; scripts start careers this way because
//                       the front screen's menus fly in. park.ready() waits for the park
//   career.map()        whether the career map is shown, with no park open
//   park.loaded()       whether a park is open; park.ready() waits until one is
//   render.live()       { buffers, pipelines, textures } alive on the device as the last frame ended
//   tutorial.step()     the tutorial step shown, or undefined outside one: { index, count, continue, waits,
//                       usable, flashing, limited, parkView }: whether Continue is offered, what ends it ({ kind,
//                       key }: opened, closed, pressed, placed or shown, and the widget's path), the paths of the
//                       controls it leaves usable and of the one flashing (null for one we lack), whether the
//                       interface is limited and whether the park takes presses
//   tutorial.close()    takes the guide away, leaving the park open and nothing limited, for scripts that only
//                       want a tutorial's park
//   park.cash()         hundredths of the currency, or undefined in a park without money
//   park.cheatsUsed()   whether a cheat was ever used in the park, as its park window says
//   park.fingerprint()  { tick, simulation, time, day, cash, rating, guests, weather }: the ticks run and what the
//                       park has come to, equal for runs that went the same way
//   camera.look(at, from)  looks at the map point `at` from `from`, or as now when `from` is left out; map
//                       points are { col, row, up }: tiles, with fractions between, and world units above the
//                       ground
//   camera.fov(radians) the overhead view's field of view, set first when given (kept in a sane range)
//   camera.fly(keys, { easing })  flies the overhead camera through keyed views ({ time, from, at, fov, roll,
//                       easing, handles }) on Bezier curves (park/camera_path.hpp), on the frames' time; resolves
//                       at the last key. camera.flying(), camera.stop(); camera.sample(keys, seconds, options) where
//                       it would be then
//   ui.hide(hidden), ui.hidden()  leaves the park's interface undrawn, or draws it again
//   map.size()          { width, height } in tiles
//   map.tile(col, row)  { corners, surface, owned }, or undefined off the map
//   map.screen(col, row) the middle of a tile on the view, or undefined when it is not in sight
//   map.paths()         [{ col, row, raised, queue, height }] for each path tile; height only when raised
//   map.water()         [{ level, triangles }] for each lake
//   map.effects()       [{ effect, col, row, up, live }] for each particle effect shown or fired; up above the ground
//   map.fire({ effect, col, row, up })  sets the effect off once there, pointing up; false when there is none
//   build.flatRides()   the install's rides placed whole, { overlay, symbol, name, width, length, price, doors },
//                       or undefined while the lists are still being read
//   build.pick(overlay, symbol)  starts placing that ride, as picking it in its build list does; false when
//                       there is no such ride; a ride built piece by piece opens its construction panel the
//                       next frame. Scripts reach rides this way because the lists name their rows
//                       by nothing a script can know
//   build.construction() { ride, offered, piece, ghost, ghostAt, clashes, completing, proposed, complaint, testing,
//                       testAt, testWrecks } while the construction panel is open: its ride, how many pieces fit
//                       where the track goes on, the one picked, whether it fits there and where (tile and
//                       height), whether it would take room something standing takes, whether auto-complete is
//                       looking for a way, how many pieces the way it found lays, the string key of why the track
//                       was last not finished, whether a test train runs its unfinished track, how far along it
//                       its front is, and how many of its cars, crashed off the track's end, are wrecks not yet gone
//   build.designs()     the install's saved designs: { file, symbol, overlay }, overlay null when no ride is of
//                       that kind
//   build.stop()        puts the placing tool away, as Escape does
//   build.placing()     { step, problem, affordable } while something is being placed: step "ride", "entrance",
//                       "exit" or "scenery"; problem "none", "not owned", "path" or "blocked"
//   rides.list()        each ride: { index, name, symbol, overlay, flat, pieces, site, entrance, exit, joined },
//                       places as { col, row, direction }; joined when the simulation runs it, then also customers,
//                       price, open, onPaths (its entrance found on the paths), capacity, cycleSeconds,
//                       queue, queueLine (its tiles), riders and ratings ([excitement, intensity, nausea], 0..1)
//   rides.setState(i, state)  puts ride `i` of rides.list() "closed", "testing" or "open", as its window does;
//                       null once changed, else the string key of why it stays (a track without a station...)
//   rides.show(i)       opens ride `i`'s window, as clicking the ride does
//   rides.music()       the ride tunes heard: { file, volume }, volume 0..1 as last set, a tune once however many
//                       rides play it (with --audio)
//   park.scenerySounds()  the sounds animated scenery started since the park opened: { name: times } (with --audio)
//   people.list()       each person shown in the park: { index, name, staff, post? } (post: a seller's object)
//   people.rename(i, name)  renames person `i` of people.list(), as their window's name box does
//   editor.shown()      whether the developer windows' editor (F12) was drawn on the last frame
//   editor.pick(i)      picks person `i` of people.list(), a guest the simulation walks, in the editor, as a
//                       click on their row in its guest list does
//   editor.guest()      the picked guest as the simulation has them: { name, levels, held }, levels by name (0..1)
//                       and the names of those held; undefined when none is picked
//   editor.set(level, value), editor.hold(level, on)  as the picked guest's slider and hold switch for `level` do
//   debug.open()        brings the developer windows' Debug tab to the front, once they are shown (keys.press("F12"))
//   debug.use(tool, amount)  uses the Debug tab's tool named `tool` (scene/park/debug_tab.hpp) with `amount` (money in
//                       hundredths, or how many guests or pieces of litter); returns how many things it changed
//
// With a report folder (rct3pp --script-report DIR), the script's screenshots and log, with how it ended, go
// there for review; ./nob script gathers them into a report.
//
// types/rct3pp.d.ts describes them for TypeScript.
#pragma once

#include "core/types.hpp"
#include "render/device.hpp"
#include "scripting/script_engine.hpp"
#include "ui/desktop.hpp"
#include "ui/key_combo.hpp"
#include "ui/keyboard.hpp"
#include "ui/widget.hpp"
#include "video/recording.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rct3::platform
{
    class Window;
}

namespace rct3::scene
{

    struct FrontEndScene;
    struct LayoutInspector;
    namespace park
    {
        struct ParkScene;
    }

    class ScriptHost
    {
    public:
        /// Reads and starts the script at `file`, reporting into the folder `report` when given, with its own
        /// arguments `args` and the clipboard of `window`; empty with the reason logged when it cannot be read.
        [[nodiscard]] static std::unique_ptr<ScriptHost> start(const std::filesystem::path* file, std::optional<std::filesystem::path> report, std::vector<std::string> args, platform::Window* window);

        /// Moves the script on a frame, seeing `park` (none while no park is open) and the front end `front`
        /// drawn by `device`.
        void tick(render::Device* device, park::ParkScene* park, FrontEndScene* front);
        /// The widgets of a screen shown without the front end (the first-run screen, the layout inspector), drawn at
        /// `scale`, for ui.find and ui.click; nullptr once it is gone.
        void show_first_run(ui::Desktop* desktop, f32 scale)
        {
            first_run_ = desktop;
            first_run_scale_ = scale;
        }
        /// The layout inspector, for ui.layoutInspector; nullptr without one.
        void show_layout_inspector(const LayoutInspector* inspector)
        {
            layout_inspector_ = inspector;
        }

        /// The pointer the script holds, in the game view's pixels, and whether its button is down; none
        /// until the script first moves it.
        struct Pointer
        {
            f32 x = 0;
            f32 y = 0;
            bool down = false;
            bool right = false;
            bool middle = false;
            bool shift = false;
            bool control = false;
            f32 wheel = 0; ///< Notches turned this frame, positive away from the user
        };
        [[nodiscard]] std::optional<Pointer> pointer(const render::Device* device) const;
        struct CareerRequest
        {
            i32 game = 0;
            usize scenario = 0; ///< Its place in the game's list
        };
        /// The career scenario the script asked to start, once.
        [[nodiscard]] std::optional<CareerRequest> take_career();
        struct ParkRequest
        {
            std::string path { };  ///< In the game's folder
            bool sandbox = false;  ///< Played as a sandbox
            bool designer = false; ///< ... as the coaster designer
        };
        /// The park the script asked for, once.
        [[nodiscard]] std::optional<ParkRequest> take_park();
        /// The keys the script pressed and typed since the last call, oldest first, as the window reports them.
        [[nodiscard]] std::vector<ui::KeyPress> take_keys()
        {
            return std::exchange(keys_, { });
        }
        /// Whether the script holds `combo` down.
        [[nodiscard]] bool holding(ui::KeyCombo combo) const
        {
            return std::ranges::contains(held_, combo);
        }
        /// The park seconds the script asked to run on without drawing since the last call.
        [[nodiscard]] f32 take_advance()
        {
            return std::exchange(advance_, 0.0f);
        }
        /// Stops the script, as failed with `why`.
        void fail(std::string_view why);
        /// Once for each screenshot asked for: the file to write it to, or an empty path for the user's
        /// screenshots folder.
        [[nodiscard]] std::optional<std::filesystem::path> take_screenshot();
        struct RecordRequest
        {
            video::RecordSettings settings { };     ///< A relative path goes in the screenshots folder
            std::optional<render::Extent> size { }; ///< The window's, set before the first frame
            bool developer_windows = false;         ///< Kept in the video when shown; otherwise left out
            bool hide_interface = false;            ///< The park's interface left out of the video while it runs
        };
        /// The recording the script asked to start, once.
        [[nodiscard]] std::optional<RecordRequest> take_record_start()
        {
            return std::exchange(record_start_, std::nullopt);
        }
        /// Whether the script asked to stop the recording, once.
        [[nodiscard]] bool take_record_stop()
        {
            return std::exchange(record_stop_, false);
        }
        struct LayoutReload
        {
            std::vector<std::pair<std::string, std::string>> files; ///< Name and text of each file to write first; no text takes the file away
        };
        /// The reading again of the layout files the script asked for, once.
        [[nodiscard]] std::optional<LayoutReload> take_layout_reload()
        {
            return std::exchange(layout_reload_, std::nullopt);
        }
        /// What reading them again came to, for the script to see: { parts: the parts built again, problem? }.
        void set_layout_reloaded(scripting::Json result)
        {
            layout_reloaded_ = std::move(result);
        }
        /// A ride tune heard, as the park's sounds last set it.
        struct HeardMusic
        {
            std::string file;
            f32 volume = 0;
        };
        /// The ride tunes heard on the last frame.
        void hear_ride_music(std::vector<HeardMusic> playing)
        {
            ride_music_ = std::move(playing);
        }
        /// The park's everyday sounds since it opened, by kind, as the park's sounds count them.
        void hear_park_sounds(const std::map<std::string, u32>* played)
        {
            park_sounds_ = *played;
        }
        /// The sounds animated scenery started so far, by name.
        void hear_scenery_sounds(std::map<std::string, u32> played)
        {
            scenery_sounds_ = std::move(played);
        }
        /// Whether the recording asked for started.
        void recording(bool started)
        {
            recording_ = started;
        }
        /// What the recording wrote, once it ended.
        void recorded(const video::RecordResult* result);
        /// The exit code once the script asked to quit, finished or failed.
        [[nodiscard]] std::optional<i32> quit() const
        {
            return quit_;
        }

    private:
        ScriptHost() = default;
        void define();
        /// The interface shown, the park's or else the front end's, and its scale.
        [[nodiscard]] std::optional<std::pair<ui::Widget&, f32>> shown_root() const;
        /// To the log, and to the report's when there is one.
        void write(std::string_view line, bool error);

        scripting::ScriptEngine engine_;
        std::optional<glm::vec2> at_; ///< Share of the view
        bool down_ = false;
        bool right_ = false;
        bool middle_ = false;
        bool shift_ = false;
        f32 wheel_ = 0;
        bool control_ = false;
        std::vector<ui::KeyPress> keys_;
        std::vector<ui::KeyCombo> held_;     ///< By keys.hold
        platform::Window* window_ = nullptr; ///< Whose clipboard clipboard.get() and clipboard.set() use
        std::optional<std::filesystem::path> screenshot_;
        std::optional<std::filesystem::path> report_;
        std::ofstream report_log_;
        std::vector<std::string> args_; ///< The script's own, from the command line
        i32 shots_ = 0;
        std::optional<ParkRequest> open_;
        std::optional<CareerRequest> career_;
        std::optional<i32> quit_;
        std::optional<RecordRequest> record_start_;
        bool record_stop_ = false;
        bool recording_ = false;
        scripting::Json recorded_; ///< What the last recording wrote; null before one ends
        std::optional<LayoutReload> layout_reload_;
        scripting::Json layout_reloaded_; ///< null before the layout was first read again
        f32 advance_ = 0;
        std::vector<HeardMusic> ride_music_;
        std::map<std::string, u32> park_sounds_;
        std::map<std::string, u32> scenery_sounds_;
        render::Device* device_ = nullptr; ///< While a tick runs
        park::ParkScene* park_ = nullptr;
        FrontEndScene* front_ = nullptr;
        ui::Desktop* first_run_ = nullptr;
        const LayoutInspector* layout_inspector_ = nullptr;
        f32 first_run_scale_ = 1;
    };

} // namespace rct3::scene
