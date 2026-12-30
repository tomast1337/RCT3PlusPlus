// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/dialogs/about.hpp"

#include "core/types.hpp"
#include "ui/desktop.hpp"
#include "ui/game_style.hpp"

#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3;
using namespace rct3::ui;
using namespace rct3::ui::screens;
using namespace rct3::ui::screens::dialogs;

namespace
{
    StringTable sample_strings()
    {
        StringTable s;
        s.add("ProgramInfoDialog_Title", u"About the game");
        s.add("ProgramInfoDialog_ProgramInfoTabHelp", u"Info");
        s.add("ProgramInfoDialog_CreditsPanelTabHelp", u"Credits");
        s.add("ProgramInfo_Title", u"A Park Game");
        s.add("ProgramInfo_Copyright1", u"Made by someone.");
        s.add("ProgramInfo_Copyright2", u"All rights kept.");
        s.add("ProgramInfo_Copyright4", u"Never read: 3 is missing");
        s.add("RCT3_Name", u"The Game");
        s.add("ProgramInfoDialog_GeneralCredits0", u"Makers|Ann|Bob");
        s.add("ProgramInfoDialog_GeneralCredits1", u"Tester|Cy");
        s.add("ContentPackName_WildAddOn", u"Second pack");
        s.add("ProgramInfoDialog_GeneralCredits_AOP1_0", u"Pack maker|Di");
        s.add("ContentPackName_SoakedAddOn", u"First pack");
        return s;
    }
} // namespace

TEST_CASE("the info page has the game's name and the copyright lines up to the first missing")
{
    const StringTable s = sample_strings();
    CHECK(about_info_lines(&s) == std::vector<std::u16string> { u"A Park Game", u"Made by someone.", u"All rights kept." });
}

TEST_CASE("the game's credits and copyright lines are copied in, and nothing else")
{
    StringTable ours;
    ours.add("ProgramInfo_Title", u"Ours");
    const auto string_table = sample_strings();
    add_game_credits(&ours, &string_table);
    CHECK(ours.get("ProgramInfo_Title") == u"Ours");
    CHECK(ours.get("ProgramInfo_Copyright2") == u"All rights kept.");
    CHECK_FALSE(ours.contains("ProgramInfo_Copyright4"));
    CHECK(ours.get("ProgramInfoDialog_GeneralCredits1") == u"Tester|Cy");
    CHECK(ours.get("ProgramInfoDialog_GeneralCredits_AOP1_0") == u"Pack maker|Di");
    CHECK_FALSE(ours.contains("RCT3_Name"));
}

TEST_CASE("credits split into a role and its people, packs first, alternating sides")
{
    const StringTable s = sample_strings();
    random::RandomState r = random::seeded(random::Seed { 7 });
    const std::vector<i32> packs { 0, 1 }; // Pack 0 has no credits here, so it has no heading either
    const auto lines = credit_lines(&s, packs, &r);
    REQUIRE(lines.size() == 9);
    CHECK(lines[0].text == u"Second pack");
    CHECK(lines[0].kind == CreditLine::Kind::Heading);
    CHECK(lines[1].text == u"Pack maker");
    CHECK(lines[1].kind == CreditLine::Kind::Role);
    CHECK(lines[2].text == u"Di");
    CHECK(lines[2].kind == CreditLine::Kind::Name);
    CHECK(lines[3].text == u"The Game");
    CHECK(lines[4].text == u"Makers");
    CHECK(lines[4].align == Align::End);
    CHECK(lines[5].text == u"Ann");
    CHECK(lines[6].text == u"Bob");
    CHECK(lines[7].text == u"Tester");
    CHECK(lines[7].align == Align::Start);
    for (const CreditLine& l : lines)
    {
        CHECK(l.inset >= 0);
        CHECK(l.inset < 1);
    }
    // A credit's lines keep its side and inset, one row after another.
    CHECK(lines[5].inset == lines[4].inset);
    CHECK(lines[6].row == lines[5].row + 1);
    CHECK(lines[7].gaps == lines[6].gaps + 1);
}

TEST_CASE("the tabs pick the page and its caption; the credits roll and start over")
{
    const StringTable s = sample_strings();
    Desktop desktop;
    const AddOnPacks add_on_packs;
    const auto about_style = game_skins::about_window_style(&builtin_palette());
    auto& about = desktop.root().add<GameInfoBox>("about", &about_style, *build_about_window(&rct3::ui::builtin_layout(), &builtin_palette(), &s), &s, &add_on_packs, random::Seed { 1 });
    desktop.layout({ 0, 0, 1024, 768 });
    desktop.update({ });
    CHECK(about.page() == AboutPage::Info);
    CHECK(about.caption().text == u"Info");
    CHECK(about.info_lines().size() == 3);

    about.tab(AboutPage::Credits).click();
    desktop.update({ });
    CHECK(about.page() == AboutPage::Credits);
    CHECK(about.caption().text == u"Credits");
    CHECK(about.tab(AboutPage::Credits).on);
    CHECK_FALSE(about.tab(AboutPage::Info).on);
    // Without fonts nothing has a height, so nothing rolls.
    CHECK(about.credits().offset() == 0);
}

TEST_CASE("the layout file's about window puts the caption, the tabs and the pages where the window has them on a 1280 by 720 screen")
{
    const StringTable s = sample_strings();
    Desktop desktop;
    const AddOnPacks add_on_packs;
    const auto about_style = game_skins::about_window_style(&builtin_palette());
    auto& about = desktop.root().add<GameInfoBox>("about", &about_style, *build_about_window(&rct3::ui::builtin_layout(), &builtin_palette(), &s), &s, &add_on_packs, random::Seed { 1 });
    about.tab(AboutPage::Credits).click();
    desktop.layout({ 0, 0, 1280, 720 });
    desktop.update({ });
    desktop.layout({ 0, 0, 1280, 720 });

    const Rect in = about_style.window.content_inset;
    CHECK(about.rect().width() == 530 + in.x0 + in.x1);
    CHECK(about.rect().height() == 272 + in.y0 + in.y1);
    const Rect body = about.content().rect();
    struct Want
    {
        std::string_view name;
        Rect rect; ///< From the top-left corner of the window's inside
    };
    for (const Want& want : { Want { "caption", { 59, 0, 339, 20 } }, Want { "File_AboutRCT", { 490, 0, 510, 20 } }, Want { "File_Credits_Stars", { 510, 0, 530, 20 } }, Want { "ProgramInfoDialog_CreditsPanelTabHelp", { 0, 22, 530, 272 } } })
    {
        CAPTURE(want.name);
        const auto found = about.content().find(want.name);
        REQUIRE(found);
        CHECK(found->rect().x0 == body.x0 + want.rect.x0);
        CHECK(found->rect().y0 == body.y0 + want.rect.y0);
        CHECK(found->rect().x1 == body.x0 + want.rect.x1);
        CHECK(found->rect().y1 == body.y0 + want.rect.y1);
    }
    CHECK(about.tab(AboutPage::Info).tooltip == u"Info");
}

TEST_CASE("an about window part without a page's tab is an error")
{
    const auto without = rct3::ui::parse_layout(R"({ "dialogs.about": { "kind": "group", "size": [300, 200], "children": [ { "kind": "label", "name": "caption" } ] } })", rct3::ui::builtin_layout());
    REQUIRE(without);
    const auto held = build_about_window(&*without, &builtin_palette(), nullptr);
    REQUIRE(!held);
    CHECK(held.error() == "dialogs.about needs a button named File_AboutRCT");
}
