// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/info/animal.hpp"

#include "core/types.hpp"
#include "strings/unicode.hpp"
#include "ui/screens/build/rows.hpp"
#include "ui/screens/info/attraction.hpp"
#include "ui/screens/info/person.hpp"
#include "ui/thought_text.hpp"
#include "units/units.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace rct3::ui::screens::info
{

    namespace
    {
        constexpr f32 kWidePageWidth = 440; ///< Chosen by eye, as a ride's maintenance page: room for a bar and its percent, or a fact

        std::u16string text(const StringTable* strings, std::string_view key)
        {
            return std::u16string(strings->get(key));
        }

        /// The text of `key` with `field` in it put as `value`.
        std::u16string filled(const StringTable* strings, std::string_view key, std::string_view field, std::u16string_view value)
        {
            std::u16string out = text(strings, key);
            if (const auto at = out.find(strings::to_utf16(field)); at != std::u16string::npos)
                out.replace(at, field.size(), value);
            return out;
        }

        InfoLine bar(const StringTable* strings, std::string_view label, units::Share share)
        {
            const f32 fraction = std::clamp(share.value, 0.0f, 1.0f);
            const std::string percent = std::format("{} %", std::lround(fraction * units::kPercent));
            return { .label = text(strings, label), .value = strings::to_utf16(percent), .half = false, .name = std::string(label), .bar = fraction };
        }

        /// What the animal is doing, as the game's states call it.
        std::string_view doing(const simulation::Animal* a)
        {
            using simulation::AnimalJob;
            if (a->escaped)
                return "WildAnimalState_Escaped";
            switch (a->job)
            {
                case AnimalJob::Crated:
                    return "WildAnimalState_Crate";
                case AnimalJob::Idle:
                    return "WildAnimalState_Decision";
                case AnimalJob::Strolling:
                    return "WildAnimalState_Move";
                case AnimalJob::Feeding:
                    return a->hunger.value >= a->thirst.value ? "WildAnimalState_Eat" : "WildAnimalState_Drink";
                case AnimalJob::Sleeping:
                    return "WildAnimalState_Sleep";
                case AnimalJob::Birthing:
                    // Her wait for the next young starts only once she is where she gives birth.
                    return a->busy.value < simulation::kAnimalRates.birth_gap.value ? "WildAnimalState_GiveBirth" : "WildAnimalState_GiveBirth_Move";
                case AnimalJob::Playing:
                    // Likewise their time together runs only once both stand.
                    return a->busy.value < simulation::kAnimalRates.playing.value ? "WildAnimalState_Playing" : "WildAnimalState_PlayWithAnimals_MoveTo";
                case AnimalJob::PlayingWithToy:
                    return "WildAnimalState_Item_Play";
                case AnimalJob::Tranquilised: // Escaped still, above, till carried home
                case AnimalJob::AwaitingPickup:
                    return "WildAnimalState_Escaped";
            }
            return { };
        }

        void details(InfoPage* page, const AnimalFacts* f, const simulation::Animal* a, const StringTable* strings)
        {
            page->heading = text(strings, a->male ? "Male" : "Female") + u' ' + text(strings, a->adult ? "Adult" : "Baby");
            if (a->rescued)
                page->heading += u' ' + text(strings, "WildAnimal_Rescued");
            if (a->due && a->litter > 0)
            {
                // Months left counted from one, each count with its own wording for the languages that need it.
                const i64 months = 1 + std::lround(a->due->value / simulation::kAnimalMonth.value);
                constexpr std::array<std::string_view, 5> kMonths { "ZeroMonths", "OneMonth", "TwoMonths", "ThreeMonths", "FourMonths" };
                const std::string_view wording = months < std::ssize(kMonths) ? kMonths[static_cast<usize>(months)] : "ManyMonths";
                const std::u16string due = filled(strings, "WildAnimal_PregnantDueDate", "%NUMMONTHS%", filled(strings, wording, "#", strings::to_utf16(std::to_string(months))));
                page->heading += (a->rescued ? u", " : u" ") + text(strings, "WildAnimal_Pregnant") + u' ' + due;
            }
            page->lines.push_back({ .label = text(strings, "WildAnimal_Species"), .value = std::u16string(strings->get_ignoring_case(f->species_text)), .name = "WildAnimal_Species" });
            page->controls.push_back({ .id = animal_control(AnimalControl::Name), .name = "AnimalName", .kind = InfoControlKind::Text, .maximum = kLongestName, .text = strings::to_utf16(a->name), .width = kNameWidth });
            page->controls.push_back({ .name = "AnimalDoing", .kind = InfoControlKind::Words, .label = text(strings, doing(a)) });
            page->controls.push_back({ .id = animal_control(AnimalControl::Locate), .name = "CenterInViewIcon", .kind = InfoControlKind::Button, .icon = "CenterInViewIcon", .help = text(strings, "TT_AttractionDialogIconFocusCameraButton") });
            page->controls.push_back({ .id = animal_control(AnimalControl::Camera), .name = "AnimalCam", .kind = InfoControlKind::Button, .icon = "RideCamGUI_Enabled", .beside = true, .help = text(strings, "AnimalCamButtonTT") });
            page->controls.push_back({ .id = animal_control(AnimalControl::Release), .name = "ReleaseAnimalButtonIcon", .kind = InfoControlKind::Button, .icon = "ReleaseAnimalButtonIcon", .beside = true, .help = text(strings, "TT_ReleaseWildAnimalButton") });
            page->controls.push_back({ .id = animal_control(AnimalControl::Sell), .name = "SellAnimal", .kind = InfoControlKind::Button, .icon = "SellAnimalButtonIcon", .beside = true, .help = text(strings, "TT_SellWildAnimalButton") });
            page->controls.push_back({ .id = animal_control(AnimalControl::Move), .name = "MoveAnimal", .kind = InfoControlKind::Button, .icon = "Staff_MovePincerLarge", .beside = true, .help = text(strings, "TT_MoveWildAnimalButton") });
        }

        void stats(InfoPage* page, const AnimalFacts* f, const simulation::Animal* a, const StringTable* strings)
        {
            page->width = kWidePageWidth;
            page->lines.push_back(bar(strings, "WildAnimalStat_Health", a->health));
            page->lines.push_back(bar(strings, "WildAnimalStat_Enclosure", units::Share { a->escaped ? 0.0f : f->habitat.value }));
            page->lines.push_back(bar(strings, "WildAnimalStat_Hunger", a->hunger));
            page->lines.push_back(bar(strings, "WildAnimalStat_Thirst", a->thirst));
            page->lines.push_back(bar(strings, "WildAnimalStat_Social", units::Share { 1 - a->loneliness.value }));
            page->lines.push_back(bar(strings, "WildAnimalStat_Cleanliness", f->cleanliness));
        }

        void species(InfoPage* page, const AnimalFacts* f, const StringTable* strings)
        {
            if (f->species_own_name.empty())
                return;
            // The data spells the species' own name in any case.
            const auto species_text = [&](std::string key) { return std::u16string(strings->get_ignoring_case(key)); };
            page->heading = species_text(std::format("{}Info_Name", f->species_own_name));
            page->width = kWidePageWidth;
            // A fact is a sentence, longer than the value column holds: it follows its label on one line.
            const auto fact = [&](std::string_view label, std::string key) { page->lines.push_back({ .label = text(strings, label) + u' ' + species_text(std::move(key)), .value = { }, .name = std::string(label) }); };
            fact("AnimalInfo_HabitatLabel", std::format("{}Info_Habitat", f->species_own_name));
            fact("AnimalInfo_DietLabel", std::format("{}Info_Diet", f->species_own_name));
            fact("AnimalInfo_SizeLabel", std::format("{}Info_Size", f->species_own_name));
            fact("AnimalInfo_WeightLabel", std::format("{}Info_Weight", f->species_own_name));
            page->lines.push_back({ .label = text(strings, "AnimalInfo_Rarity"), .value = text(strings, build::rarity_text(f->rarity)), .name = "AnimalInfo_Rarity" });
            if (f->space > 0)
                page->lines.push_back({ .label = filled(strings, "AnimalInfo_MinSpace", "#MINSPACE#", strings::to_utf16(std::to_string(f->space))), .value = { }, .name = "AnimalInfo_MinSpace" });
            if (!f->house_text.empty())
                page->lines.push_back({ .label = filled(strings, "AnimalInfo_House", "#SHELTERNAME#", strings->get_ignoring_case(f->house_text)), .value = { }, .name = "AnimalInfo_House" });
        }

    } // namespace

    InfoPage animal_page(AnimalTab tab, const AnimalFacts* facts, const StringTable* strings)
    {
        InfoPage page;
        if (!facts->animal)
            return page;
        const simulation::Animal& a = *facts->animal;
        page.title = strings::to_utf16(a.name);
        switch (tab)
        {
            case AnimalTab::Details:
                details(&page, facts, &a, strings);
                break;
            case AnimalTab::Stats:
                stats(&page, facts, &a, strings);
                break;
            case AnimalTab::Thoughts:
                for (const simulation::AnimalThought& t : facts->thoughts)
                    page.lines.push_back(animal_thought_line(&t, page.title, strings));
                if (facts->thoughts.empty())
                    page.note = text(strings, "Rct3pp_AnimalNoThoughts");
                break;
            case AnimalTab::Adoptions:
            {
                page.lines.push_back({ .label = text(strings, "WildAnimalAdoptersLabel"), .value = strings::to_utf16(std::format("{}", facts->adopters.size())), .name = "WildAnimalAdoptersLabel" });
                for (const std::string& name : facts->adopters)
                    page.lines.push_back({ .label = strings::to_utf16(name), .value = { } });
                const auto& k = simulation::kAnimalLookRates;
                page.controls.push_back({ .id = animal_control(AnimalControl::Fee), .name = "WildAnimalAdoptPriceLabel", .kind = InfoControlKind::Number, .label = text(strings, "WildAnimalAdoptPriceLabel"), .value = static_cast<i32>(facts->fee.value), .minimum = static_cast<i32>(k.fee_least.value), .maximum = static_cast<i32>(k.fee_most.value), .step = static_cast<i32>(k.fee_step.value), .decimals = 2 });
                break;
            }
            case AnimalTab::Species:
                species(&page, facts, strings);
                break;
        }
        return page;
    }

    InfoLine animal_thought_line(const simulation::AnimalThought* thought, std::u16string_view animal, const StringTable* strings)
    {
        const i32 id = std::to_underlying(thought->kind);
        const std::u16string said = u"\"" + thought_text(strings, id, thought->variant, animal, strings::to_utf16(thought->like)) + u"\"";
        // shortcut: guests arriving after load have no stored name, so only their words show; name them once arrivals get names.
        return { .label = thought->guest.empty() ? said : strings::to_utf16(thought->guest) + u": " + said, .value = { }, .icon = mood_icon(thought_mood(id)) };
    }

    InfoPage toy_page(const ToyFacts* facts, const StringTable* strings)
    {
        InfoPage page;
        page.title = std::u16string(strings->get_ignoring_case(facts->name_text));
        page.width = kWidePageWidth;
        page.lines.push_back(bar(strings, "WildAnimalItem_Condition", facts->condition));
        if (facts->played_with)
            page.controls.push_back({ .name = "ToyPlayedWith", .kind = InfoControlKind::Words, .label = text(strings, "WildAnimalState_Item_Play") });
        page.controls.push_back({ .id = animal_control(AnimalControl::Locate), .name = "CenterInViewIcon", .kind = InfoControlKind::Button, .icon = "CenterInViewIcon", .help = text(strings, "TT_AttractionDialogIconFocusCameraButton") });
        page.controls.push_back({ .id = animal_control(AnimalControl::Remove), .name = "RemoveToy", .kind = InfoControlKind::Button, .icon = "PathEditor_IconDeleteOn", .beside = true });
        return page;
    }

} // namespace rct3::ui::screens::info
