// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/find_game.hpp"

#include "imgui.h"
#include "platform/folder_picker.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <string_view>

namespace rct3::scene
{

    namespace fs = std::filesystem;

    namespace
    {

        // The folder in the text field, checked again.
        void check_typed(FindGameScreen* screen)
        {
            const std::string_view typed(screen->typed.data());
            const fs::path folder(std::u8string(typed.begin(), typed.end()));
            screen->checked = typed.empty() ? std::unexpected(config::game::InstallProblem { }) : config::game::open_game_install(&folder);
        }

    } // namespace

    FindGameScreen create_find_game_screen(const config::game::InstallPlaces* places, std::optional<config::game::InstallProblem> problem, const fs::path* folder)
    {
        FindGameScreen screen { .looked_in = config::game::install_candidates(places), .search_problem = std::move(problem) };
        const std::u8string text = folder->u8string();
        std::memcpy(screen.typed.data(), text.data(), std::min(text.size(), screen.typed.size() - 1));
        check_typed(&screen);
        return screen;
    }

    std::optional<config::game::GameInstall> draw_find_game_screen(FindGameScreen* screen)
    {
        if (screen->picking.valid() && screen->picking.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            auto picked = screen->picking.get();
            screen->picker_problem.reset();
            if (!picked)
                screen->picker_problem = std::move(picked.error());
            else if (*picked)
            {
                const std::u8string text = (*picked)->u8string();
                screen->typed.fill('\0');
                std::memcpy(screen->typed.data(), text.data(), std::min(text.size(), screen->typed.size() - 1));
                check_typed(screen);
            }
        }

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, { 0.5f, 0.5f });
        ImGui::SetNextWindowSize({ std::min(viewport->Size.x - 40, 720.0f), std::min(viewport->Size.y - 40, 480.0f) }, ImGuiCond_Always);
        std::optional<config::game::GameInstall> accepted;
        if (ImGui::Begin("Find RollerCoaster Tycoon 3", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::TextWrapped("rct3++ plays with the files of the original RollerCoaster Tycoon 3 (Complete Edition, Platinum or the first release)%s", screen->search_problem ? ", and could not find them." : ".");
            if (screen->search_problem && !screen->search_problem->path.empty())
                ImGui::TextWrapped("%s", config::game::describe(&*screen->search_problem).c_str());
            ImGui::Spacing();
            ImGui::TextUnformatted("Where the game is looked for:");
            if (ImGui::BeginChild("looked_in", { 0, -ImGui::GetFrameHeightWithSpacing() * 5 }, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
            {
                for (const auto& candidate : screen->looked_in)
                    ImGui::Text("%s  (%s)", reinterpret_cast<const char*>(candidate.path.u8string().c_str()), candidate.source.c_str());
            }
            ImGui::EndChild();

            ImGui::TextUnformatted("The game's folder, the one that holds gui and Style:");
            const bool picking = screen->picking.valid();
            ImGui::BeginDisabled(picking);
            if (ImGui::Button(picking ? "Choosing..." : "Choose folder..."))
            {
                static const std::string kTitle = "The folder RollerCoaster Tycoon 3 is installed in";
                screen->picking = std::async(std::launch::async, [] { return platform::pick_folder(&kTitle); });
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##folder", "or type or paste its path here", screen->typed.data(), screen->typed.size()))
                check_typed(screen);
            if (screen->picker_problem)
                ImGui::TextWrapped("%s", screen->picker_problem->c_str());
            if (screen->checked)
                ImGui::TextColored({ 0.5f, 0.9f, 0.5f, 1 }, "The game is in this folder.");
            else if (screen->typed[0] != '\0')
            {
                const config::game::InstallProblem& problem = screen->checked.error();
                std::string why = "This folder does not exist.";
                if (problem.error == config::game::InstallError::NotADirectory)
                    why = "This is a file, not a folder.";
                else if (problem.error == config::game::InstallError::MissingContent)
                    why = std::format("This folder has no {} folder, so it is not the game's: choose the one that holds gui and Style.", problem.detail);
                ImGui::TextColored({ 1, 0.6f, 0.4f, 1 }, "%s", why.c_str());
            }
            else
                ImGui::NewLine();

            ImGui::BeginDisabled(!screen->checked);
            if (ImGui::Button("Play"))
                accepted = *screen->checked;
            ImGui::EndDisabled();
        }
        ImGui::End();
        return accepted;
    }

} // namespace rct3::scene
