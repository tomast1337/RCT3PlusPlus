// SPDX-License-Identifier: GPL-3.0-or-later
//
// A Wild! scenario with a goal on a species' animals: the objectives window names the species and says whether
// bought animals count or only those bred in the park. Screenshot: the window on that goal's level.
//
//   ./nob script scripts/tests/zoo_goal_page.ts -- --no-intro --no-audio --seed 1

export {};

const kParks = ["ScrubGardens", "GeminiBasin", "OstrichFarm", "Pyramids"];
const kDay = 90 / 7;
const kWindow = "Objectives_DialogTitle";

let goal: ReturnType<typeof park.goals>[number] | undefined;
for (const name of kParks) {
    await park.open(`Campaigns/Base/Wild/${name}.dat`, { sandbox: false });
    await park.ready();
    goal = park.goals().find((g) => g.kind === "NumAnimalsOfSpeciesCondition" && g.challenge === null && g.level === 0);
    log(name, goal ? `${goal.species}: ${goal.target}` : "no apprentice goal on a species");
    if (goal) break;
}
const found = must(goal, "an apprentice goal on a species' animals");
await until(() => ui.find("tools/Management") !== undefined, 1200, "the tool row");
park.setDate(park.date() + kDay);
await frames(30);
if (ui.find("tools/Management/Man_Objectives") === undefined)
    await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
await until(() => ui.find("tools/Management/Man_Objectives") !== undefined, 120, "the management menu");
await ui.click("tools/Management/Man_Objectives");
await until(() => ui.find(kWindow) !== undefined, 120, "the objectives window");
await frames(10);
await screenshot("goal_on_species");
const species = must(
    ui.find(must(under(kWindow, "NumAnimalsOfSpeciesConditionSetup_Classification_value"), "the species line")),
    "species shown",
);
log("species", species.text);
expect(species.text !== "-", `${found.species} named`);
expect(
    (under(kWindow, "NumAnimalsOfSpeciesCondition_CountBredAnimals_label") ??
        under(kWindow, "NumAnimalsOfSpeciesCondition_CountBoughtBredAnimals_label")) !== undefined,
    `the goal on ${found.species} says which animals count`,
);
quit(0);
