// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/files_menu.hpp"

#include "career/career_file.hpp"
#include "core/types.hpp"
#include "logging/log.hpp"
#include "parkfile/structure_file.hpp"
#include "scene/track/design_file.hpp"
#include "ui/game_style.hpp"
#include "ui/language.hpp"
#include "ui/screens/dialogs/about.hpp"
#include "ui/screens/dialogs/files.hpp"
#include "ui/widgets/question_box.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::scene::park
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr std::string_view kAboutName = "about";
        constexpr std::string_view kFilesName = "park_files";
        constexpr std::string_view kStructureFilesName = "structure_files";
        constexpr std::string_view kDesignFilesName = "design_files";
        constexpr std::string_view kLoadQuestionName = "load_question"; ///< Asks whether to save before another game is loaded
        constexpr std::string_view kLoadQuestionTitle = "FSM_SaveBeforeLoad_Title";
        constexpr std::string_view kLoadQuestionText = "FSM_SaveBeforeLoad_Message";
        constexpr std::array<std::string_view, 3> kLoadAnswers { "SMB_Label_Yes", "SMB_Label_No", "SMB_Label_Cancel" };
        constexpr std::u16string_view kStructureName = u"MyBuilding"; ///< Offered for a new structure, as in the game
        /// A new sandbox starts from the blank landscape in the game's folder; its first save is offered this name.
        constexpr std::string_view kBlankLandscape = "BlankLandscape";
        constexpr std::u16string_view kNewSandbox = u"New Sandbox";
        /// An add-on pack is installed when its files are; numbered as the game numbers them.
        constexpr std::array<std::string_view, 2> kPackFiles = { "ContentPacks/ContentPack0000.common.ovl", "ContentPacks/ContentPack0001.common.ovl" };

        void open_about(ParkScene* park, const FrontEndScene* front)
        {
            ui::Widget& root = park->desktop->root();
            if (auto shown = root.find(kAboutName))
            {
                root.raise(&*shown);
                return;
            }
            ui::screens::dialogs::AddOnPacks packs;
            for (usize i = 0; i < kPackFiles.size(); ++i)
            {
                if (front->assets.install && front->assets.install->find(kPackFiles.at(i)))
                    packs.push_back(static_cast<i32>(i));
            }
            const auto about_style = skins::about_window_style(&front->assets.palette);
            // The layout was checked when the program started.
            auto held = ui::screens::dialogs::build_about_window(park->layout, &front->assets.palette, &*front->assets.strings);
            if (!held)
                return;
            root.add<ui::screens::dialogs::GameInfoBox>(std::string(kAboutName), &about_style, std::move(*held), &*front->assets.strings, &packs, park->seed);
        }

        void open_options(ParkScene* park, FrontEndScene* front)
        {
            if (!park->options)
            {
                // What the front end's window offers, its keys and screen size as they are now.
                ui::screens::options::OptionsChoices choices = front->live->front->options().choices();
                choices.language_locked = true;
                park->options = std::make_unique<ui::screens::options::OptionsSession>(&*park->desktop, skins::options_dialog_style(&front->assets.palette), park->layout, &*front->assets.strings, &front->live->options, std::move(choices));
            }
            park->options->open();
        }

        std::optional<ui::screens::dialogs::FileDialog&> file_dialog(const ParkScene* park)
        {
            return park->desktop->root().find_as<ui::screens::dialogs::FileDialog>(kFilesName);
        }

        void open_files(ParkScene* park, const FrontEndScene* front, ui::screens::dialogs::FileDialogMode mode)
        {
            ui::Widget& root = park->desktop->root();
            if (auto shown = file_dialog(park))
            {
                if (shown->mode() == mode && !shown->closing())
                {
                    root.raise(&*shown);
                    return;
                }
                root.remove(&*shown);
            }
            park->saves.data = front->saves.data;
            park->saves.game_saves = front->saves.game_saves;
            ++park->file_windows_opened;
            const auto dialog_style = skins::file_dialog_style(&front->assets.palette);
            auto& dialog = root.add<ui::screens::dialogs::FileDialog>(std::string(kFilesName), &dialog_style, *ui::screens::dialogs::build_file_dialog(park->layout, mode, &*front->assets.strings), &*front->assets.strings, mode, front->assets.fonts.language == ui::kDefaultLanguage);
            dialog.set_file_name(park->file.stem() == kBlankLandscape ? std::u16string(kNewSandbox) : park->file.filename().u16string());
        }

        std::optional<ui::screens::dialogs::FileDialog&> structure_dialog(const ParkScene* park)
        {
            return park->desktop->root().find_as<ui::screens::dialogs::FileDialog>(kStructureFilesName);
        }

        /// The window that saves the structure picked out, or lists the structures to place one, in place of
        /// another such window.
        /// shortcut: the window shows a structure's file name only, without a picture or its size; give the
        /// rows those once structure files carry a picture.
        void open_structure_files(ParkScene* park, const FrontEndScene* front, ui::screens::dialogs::FileDialogMode mode)
        {
            ui::Widget& root = park->desktop->root();
            if (auto shown = structure_dialog(park))
                root.remove(&*shown);
            park->structures.browser.data = front->saves.data;
            park->structures.browser.game_saves = front->saves.game_saves;
            ++park->structures.windows_opened;
            const auto dialog_style = skins::file_dialog_style(&front->assets.palette);
            auto& dialog = root.add<ui::screens::dialogs::FileDialog>(std::string(kStructureFilesName), &dialog_style, *ui::screens::dialogs::build_file_dialog(park->layout, mode, &*front->assets.strings), &*front->assets.strings, mode, front->assets.fonts.language == ui::kDefaultLanguage);
            dialog.set_file_name(kStructureName);
        }

        std::optional<ui::screens::dialogs::FileDialog&> design_dialog(const ParkScene* park)
        {
            return park->desktop->root().find_as<ui::screens::dialogs::FileDialog>(kDesignFilesName);
        }

        /// The window that saves a ride's design, in place of another such window, its name offered as the game
        /// names a design.
        void open_design_files(ParkScene* park, const FrontEndScene* front, save::model::RideIndex ride)
        {
            ui::Widget& root = park->desktop->root();
            if (auto shown = design_dialog(park))
                root.remove(&*shown);
            park->designs.browser.data = front->saves.data;
            park->designs.browser.game_saves = front->saves.game_saves;
            park->designs.ride = ride;
            ++park->designs.windows_opened;
            const auto dialog_style = skins::file_dialog_style(&front->assets.palette);
            auto& dialog = root.add<ui::screens::dialogs::FileDialog>(std::string(kDesignFilesName), &dialog_style, *ui::screens::dialogs::build_file_dialog(park->layout, ui::screens::dialogs::FileDialogMode::Save, &*front->assets.strings), &*front->assets.strings, ui::screens::dialogs::FileDialogMode::Save, front->assets.fonts.language == ui::kDefaultLanguage);
            dialog.set_save_extension(u".trk");
            dialog.set_file_name(track::design_file_name(&park->rides.rides.at(ride.value), &*front->assets.strings));
        }

    } // namespace

    void update_park_windows(render::Device* device, ParkScene* park, FrontEndScene* front)
    {
        if (const auto mode = std::exchange(park->structures.asked, std::nullopt))
            open_structure_files(park, front, *mode);
        const ParkGame structures { .folder = config::UserFolder::Structures };
        if (const auto picked = update_save_browser(device, &park->structures.browser, structure_dialog(park), park->structures.windows_opened, &structures, [park](const std::filesystem::path& path) {
                save::model::Structure s = park->structures.structure.value_or(save::model::Structure { });
                s.name = path.stem().string();
                return parkfile::write_structure_file(&s);
            }))
            (void)start_structure_placing(park, &*picked, &front->assets);
        if (const auto ride = std::exchange(park->designs.asked, std::nullopt); ride && ride->value < park->rides.rides.size())
            open_design_files(park, front, *ride);
        const ParkGame designs { .folder = config::UserFolder::Coasters };
        (void)update_save_browser(device, &park->designs.browser, design_dialog(park), park->designs.windows_opened, &designs, [&](const std::filesystem::path&) {
            const auto ride = park->designs.ride;
            std::vector<std::byte> bytes = ride && ride->value < park->rides.rides.size() ? track::ride_design_file(park, *ride, &front->assets) : std::vector<std::byte> { };
            // The build lists read the designs again, the new one among them.
            if (!bytes.empty())
                park->build.designs = { };
            return bytes;
        });
        for (const ui::screens::park_view::ToolItem item : std::exchange(park->window_requests, { }))
        {
            if (item == ui::screens::park_view::ToolItem::About)
                open_about(park, front);
            else if (item == ui::screens::park_view::ToolItem::Options)
                open_options(park, front);
            else if (item == ui::screens::park_view::ToolItem::Save)
                open_files(park, front, ui::screens::dialogs::FileDialogMode::Save);
            else if (item == ui::screens::park_view::ToolItem::Load && !park->desktop->root().find(kLoadQuestionName))
            {
                // Loading drops the park as it is, so it asks first whether to save it.
                const ui::StringTable& strings = *front->assets.strings;
                std::vector<ui::widgets::QuestionAnswer> answers;
                for (const std::string_view answer : kLoadAnswers)
                    answers.push_back({ std::u16string(strings.get(answer)), { } });
                const auto question_style = skins::question_box_style(&front->assets.palette);
                auto& box = park->desktop->root().add<ui::widgets::QuestionBox>(std::string(kLoadQuestionName), &question_style, std::u16string(strings.get(kLoadQuestionText)), answers);
                box.title = std::u16string(strings.get(kLoadQuestionTitle));
            }
        }
        // Yes opens the save window, and the load window once it closes, saved or not; no the load window at once,
        // and cancel neither.
        if (auto question = park->desktop->root().find_as<ui::widgets::QuestionBox>(kLoadQuestionName))
            if (const auto answer = question->take_answer(); answer && *answer < 2)
            {
                open_files(park, front, *answer == 0 ? ui::screens::dialogs::FileDialogMode::Save : ui::screens::dialogs::FileDialogMode::Load);
                park->load_after_save = *answer == 0;
            }
        if (auto picked = update_save_browser(device, &park->saves, file_dialog(park), park->file_windows_opened, &park->game, [park](const std::filesystem::path& path) {
                // Saved again, it is offered under this name.
                park->file = path;
                // In a career, the game the scenario resumes from.
                if (!park->game.career.empty())
                {
                    const std::string last_save = path.lexically_relative(park->game.games.parent_path()).generic_string();
                    if (auto changed = career::change_career(
                            &park->game.career,
                            [&](career::Career& c) {
                                if (const auto s = std::ranges::find(c.scenarios, park->game.scenario, &career::ScenarioProgress::id); s != c.scenarios.end())
                                    s->last_save = last_save;
                            });
                        !changed)
                        logging::logger("ui").warning("careers: {}", changed.error());
                }
                return save_park(park);
            }))
            park->park_to_load = std::move(picked);
        // A load window put in the save window's place takes the load waiting with it.
        if (const auto shown = file_dialog(park); park->load_after_save && (!shown || shown->closing() || shown->mode() != ui::screens::dialogs::FileDialogMode::Save))
        {
            park->load_after_save = false;
            if (!shown || shown->closing())
                open_files(park, front, ui::screens::dialogs::FileDialogMode::Load);
        }
        if (const auto follow = std::exchange(park->footpaths.follow_changed, std::nullopt))
        {
            front->live->options.set(config::game::GameOption::PathCameraFollow, *follow ? 1.0f : 0.0f);
            save_front_end_options(front);
        }
        if (!park->options)
            return;
        park->options->update();
        if (park->options->take_closed())
            save_front_end_options(front);
    }

    FrontEndRequests take_park_window_requests(ParkScene* park, FrontEndScene* front)
    {
        FrontEndRequests r;
        r.park = std::exchange(park->park_to_load, std::nullopt);
        r.game = park->game;
        if (park->options)
        {
            ui::screens::options::OptionsChoices& shared = front->live->front->options().choices();
            r.screen_size = park->options->take_screen_size();
            if (r.screen_size)
                shared.screen_size = r.screen_size;
            r.keys = park->options->take_keys();
            if (r.keys)
                shared.keys = *r.keys;
        }
        const bool fullscreen = front->live->options.flag(config::game::GameOption::Fullscreen);
        if (fullscreen != front->fullscreen)
        {
            front->fullscreen = fullscreen;
            r.fullscreen = fullscreen;
        }
        return r;
    }

    bool park_waiting_for_keys(const ParkScene* park)
    {
        return park->options != nullptr && park->options->waiting_for_keys();
    }

    void close_park_windows(render::Device* device, ParkScene* park, const FrontEndScene* front)
    {
        destroy_save_browser(device, &park->saves);
        destroy_save_browser(device, &park->structures.browser);
        destroy_save_browser(device, &park->designs.browser);
        if (!park->options)
            return;
        park->options->close();
        if (park->options->take_closed())
            save_front_end_options(front);
        park->options.reset();
    }

} // namespace rct3::scene::park
