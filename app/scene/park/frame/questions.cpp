// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene/park/questions.hpp"

#include "core/types.hpp"
#include "save/model/park.hpp"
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
#include "scene/park/patrol.hpp"
#include "scene/park/people.hpp"
#include "scene/park/ride_camera.hpp"
#include "scene/park/setup.hpp"
#include "scene/park/view.hpp"
#include "scene/pool_tools.hpp"
#include "scene/track/building.hpp"
#include "scene/track/trains.hpp"
#include "scene/zoo_animals.hpp"
#include "simulation/actions/zoo.hpp"
#include "simulation/animals.hpp"
#include "simulation/challenges.hpp"
#include "ui/animal_names.hpp"
#include "ui/game_style.hpp"
#include "ui/screens/tutorial/guide.hpp"
#include "ui/string_format.hpp"
#include "ui/widgets/question_box.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace rct3::scene::park::frame
{

    namespace
    {

        namespace skins = ui::game_skins;

        constexpr std::string_view kOk = "SMB_Label_OK";
        constexpr std::string_view kYes = "SMB_Label_Yes";
        constexpr std::string_view kNo = "SMB_Label_No";
        constexpr std::string_view kPrizeName = "prize_won"; ///< The box telling a prize won, one at a time
        constexpr std::string_view kChallengeName = "challenge_offered";

    } // namespace

    void answer_questions(ParkScene* scene, const ui::InterfaceAssets* assets)
    {
        ui::Desktop& desktop = *scene->desktop;
        if (auto guide = desktop.root().find_as<ui::screens::tutorial::TutorialGuide>(kGuideName); guide && guide->take_quit())
            ask_leave(scene, &*assets->strings, &assets->palette);
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kQuestionName))
        {
            if (const auto answer = question->take_answer())
                scene->leave = scene->leave || *answer == 0;
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellPoolName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto room = std::exchange(scene->pool_complex_asked, std::nullopt); room && *room < scene->pools.rooms.size())
                {
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SellPoolComplex { .room = { scene->pools.rooms[*room].col, scene->pools.rooms[*room].row } });
                    if (auto info = desktop.root().find_as<ui::screens::info::InfoPanel>(kInfoName); info && scene->shown_prop)
                    {
                        scene->shown_prop.reset();
                        info->hide();
                    }
                }
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kSellAnimalName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene->animal_sale_asked, std::nullopt))
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::SellAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kLakeName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto tile = std::exchange(scene->land.lake_asked, std::nullopt))
                    remove_lake(scene, *tile);
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kFloodName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                remove_falls(scene, std::exchange(scene->land.falls_asked, { }));
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kReleaseName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                if (const auto animal = std::exchange(scene->release_asked, std::nullopt))
                    simulation::actions::ask(&scene->actions, &scene->sim, simulation::actions::ReleaseAnimal { .animal = *animal });
        }
        if (auto question = desktop.root().find_as<ui::widgets::QuestionBox>(kDemolishName))
        {
            if (const auto answer = question->take_answer(); answer && *answer == 0)
                for (const rct3::park::AttractionRef ref : std::exchange(scene->demolish_asked, { }))
                    demolish(scene, assets, ref);
        }
    }

    void show_prize_boxes(ParkScene* scene, const ui::InterfaceAssets* assets, const config::game::GameOptions* options)
    {
        ui::Desktop& desktop = *scene->desktop;
        // Prizes won are told in a box each, as the player closes the one before.
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
            (void)box->take_answer();
        else if (!scene->left_out.empty())
        {
            std::u16string groups;
            for (const std::string_view key : std::exchange(scene->left_out, { }))
                groups += u"\n- " + std::u16string(assets->strings->get(key));
            const std::array<ui::FormatArg, 1> args { { { u"groups", groups } } };
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(&assets->palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), &style, ui::format_string(assets->strings->get("Rct3pp_LeftOut"), args), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets->strings->get(kOk)), style.confirm_icon } });
        }
        else if (!scene->prizes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(&assets->palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), &style, std::u16string(assets->strings->get(scene->prizes.front())), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets->strings->get(kOk)), style.confirm_icon } });
            scene->prizes.erase(scene->prizes.begin());
        }
        else if (!scene->challenge_notes.empty())
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(&assets->palette);
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kPrizeName), &style, std::move(scene->challenge_notes.front()), std::vector<ui::widgets::QuestionAnswer> { { std::u16string(assets->strings->get(kOk)), style.confirm_icon } });
            scene->challenge_notes.erase(scene->challenge_notes.begin());
        }
        // A challenge offered asks in a box of its own: take it on, put it off (only once) or turn it down. Closing
        // the box gives the last answer.
        save::model::ObjectiveSet& goals = scene->park_model.objectives;
        const std::optional<usize> offered = simulation::challenge_offered(&goals);
        std::vector<simulation::ChallengeAnswer> answers { simulation::ChallengeAnswer::Accept };
        if (offered && simulation::may_postpone(&goals.challenges[*offered]))
            answers.push_back(simulation::ChallengeAnswer::Postpone);
        answers.push_back(simulation::ChallengeAnswer::Decline);
        if (auto box = desktop.root().find_as<ui::widgets::QuestionBox>(kChallengeName))
        {
            if (const auto answer = box->take_answer(); answer && offered && *answer < answers.size())
            {
                simulation::answer_challenge(&goals, *offered, answers[*answer]);
                if (answers[*answer] == simulation::ChallengeAnswer::Accept)
                {
                    simulation::actions::World world = action_world(scene);
                    simulation::actions::let_loose(&world, goals.challenges[*offered].challenge_id, [&](const rct3::park::BuildItem* kind) { return ui::animal_name_choices(&*assets->strings, kind->symbol, kind->age); });
                }
                // Taken on, some challenges give a hint.
                if (const std::u16string_view hint = assets->strings->get_ignoring_case(goals.challenges[*offered].acceptance_key); answers[*answer] == simulation::ChallengeAnswer::Accept && !hint.empty())
                    scene->challenge_notes.emplace_back(hint);
            }
        }
        else if (offered && !desktop.root().find_as<ui::widgets::QuestionBox>(kPrizeName))
        {
            const ui::widgets::QuestionBoxStyle style = skins::question_box_style(&assets->palette);
            const auto units = info_units(assets, options);
            std::u16string asked = std::u16string(assets->strings->get("ChallengeWindow_NewChallenge")) + u"\n\n" + ui::screens::management::challenge_text(&goals, *offered, &*assets->strings, &units) + u"\n\n" + std::u16string(assets->strings->get("ChallengeWindow_DoYouAccept"));
            if (!simulation::may_postpone(&goals.challenges[*offered]))
                asked += u"\n" + std::u16string(assets->strings->get("ChallengeWindow_PostponeOnce"));
            std::vector<ui::widgets::QuestionAnswer> named;
            for (const simulation::ChallengeAnswer a : answers)
                named.push_back(a == simulation::ChallengeAnswer::Accept ? ui::widgets::QuestionAnswer { std::u16string(assets->strings->get(kYes)), style.confirm_icon } : a == simulation::ChallengeAnswer::Postpone ? ui::widgets::QuestionAnswer { std::u16string(assets->strings->get("ChallengeWindow_Postpone")), { } } : ui::widgets::QuestionAnswer { std::u16string(assets->strings->get(kNo)), style.cancel_icon });
            desktop.root().add<ui::widgets::QuestionBox>(std::string(kChallengeName), &style, std::move(asked), named);
        }
    }

} // namespace rct3::scene::park::frame
