// SPDX-License-Identifier: GPL-3.0-or-later
//
// A zoo whose animals are poorly: as the next month begins, the park is fined for neglecting them, and told so.
// Saved and opened again, the park still has the message.
//
//   ./nob script scripts/tests/awards.ts -- --no-audio

export {};

const kWeek = 90; // Calendar units
const kMonth = 360;
const kWeekSeconds = 150; // Of park time
const kNeglected = 30; // The fine for neglected animals, as park files number it

await park.open("Campaigns/Base/Wild/RunDownZoo.dat", { sandbox: false });
await park.ready();
await frames(30);
const poorly = animals.list().filter((a) => !a.crated && a.health < 0.4).length;
log("animals", animals.list().length, "poorly", poorly);
expect(poorly > 4, "more than four poorly animals as the zoo opens");
expect(!park.messages().some((m) => m.award === kNeglected), "no fine before the month is out");

// The park notes the month it is in as the first week ends, and looks at the awards as a week ends in a later
// month. Weeks end only as time runs, and the animals mend meanwhile: run to this week's end (its graphs take a
// sample), then set the calendar just short of a week's end a month on and run over it.
const sampled = () => JSON.stringify(park.history().cashLessLoan);
let samples = sampled();
await park.advanceUntil(() => sampled() !== samples, kWeekSeconds + 2, "the week's end");
park.setDate(park.date() + kMonth + kWeek - 1);
samples = sampled();
await park.advanceUntil(() => sampled() !== samples, 5, "a week's end a month on");
log("poorly as the month is judged", animals.list().filter((a) => !a.crated && a.health < 0.4).length);
const told = park.messages().filter((m) => m.award !== undefined);
log("awards", JSON.stringify(told));
expect(
    told.some((m) => m.award === kNeglected && m.key === "Award_Fine"),
    "the fine for neglected animals",
);
await screenshot("awards_fined");

await ui.click("bar/Top_Pause");
// A challenge offered meanwhile is put off.
if (ui.find("challenge_offered") !== undefined) {
    const answers = must(ui.children("challenge_offered/content"), "the challenge's answers").filter(
        (n) => n !== "text" && n !== "hover",
    );
    await ui.click(`challenge_offered/content/${answers[1]}`);
    await until(() => ui.find("challenge_offered") === undefined, 120, "the challenge put off");
}
await frames(5);
await files_menu("File_SaveGame");
await until(() => ui.find("park_files") !== undefined, 120, "the save window");
await ui.click("park_files/content/open");
await until(() => ui.find("park_files") === undefined, 120, "the save window to close");
await files_menu("File_LoadGame");
// Loading asks first whether to save; the park was saved just now.
await until(() => ui.find("load_question") !== undefined, 120, "the question before loading");
await ui.click("load_question/content/answer1");
await until(
    () => ui.find("park_files/content/list/view/content/row0") !== undefined,
    120,
    "the save in the load window",
);
await ui.click("park_files/content/list/view/content/row0");
await ui.click("park_files/content/open");
await frames(5);
await until(() => park.loaded(), 1200, "the saved park");
const kept = park.messages().filter((m) => m.award !== undefined);
log("awards after loading", JSON.stringify(kept));
expect(
    kept.some((m) => m.award === kNeglected && m.key === "Award_Fine"),
    "the fine's message kept through a save and a load",
);
quit(0);
