// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge to catch escaped animals: taken on, the animals it counts are let loose about the park, outside the
// enclosures, and the challenges window shows the game's line for how many have been caught so far. Screenshots:
// the offer, one of the animals let loose, and the challenge running.
//
//   ./nob script scripts/tests/hunter_challenge.ts -- --no-intro --no-audio --seed 1

export {};

const kDay = 90 / 7;

await park.open("Campaigns/Base/Wild/OstrichFarm.dat", { sandbox: false });
await park.ready();
await until(() => ui.find("tools/Management") !== undefined, 1200, "the tool row");
await frames(30);

for (let day = 0; day < 120 && ui.find("challenge_offered") === undefined; ++day) {
    park.setDate(park.date() + kDay);
    await frames(10);
}
await until(() => ui.find("challenge_offered") !== undefined, 600, "the challenge offered");
await frames(30);
await screenshot("hunter_offer");

const loose = () => animals.list().filter((a) => a.escaped && !a.crated);
const before = loose().length;
const goal = must(
    park.goals().find((g) => g.kind === "EscapedAnimalsCondition" && g.challenge !== null),
    "an escaped-animals goal",
);
const answers = must(ui.children("challenge_offered/content"), "the answers").filter(
    (n) => n !== "text" && n !== "hover",
);
await ui.click(`challenge_offered/content/${answers[0]}`); // Yes
await until(() => ui.find("challenge_offered") === undefined, 120, "the box closed");
await frames(30);
while (ui.find("prize_won") !== undefined) {
    await ui.click(`prize_won/${must(ui.children("prize_won"), "prize_won shown").at(-1)!}`);
    await frames(10);
}

const out = loose();
log("let loose", JSON.stringify(out.map((a) => ({ species: a.species, name: a.name, at: a.at, job: a.job }))));
expect(out.length - before === goal.target, `as many let loose as the goal counts (${goal.target})`);
expect(
    out.every((a) => a.enclosure === -1 && a.adult),
    "grown animals, outside every enclosure",
);
const first = out[out.length - 1];
await look_down(Math.floor(first.at.col), Math.floor(first.at.row), 18);
await frames(30);
await screenshot("hunter_loose");

// A day on, none are let out again, and the challenges window counts those caught.
park.setDate(park.date() + kDay);
await frames(10);
expect(loose().length === out.length, "none let out again");
if (ui.find("tools/Management/Man_Challenges") === undefined)
    await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
await until(() => ui.find("tools/Management/Man_Challenges") !== undefined, 120, "the management menu");
await ui.click("tools/Management/Man_Challenges");
await until(() => under("", "ChallengeWindow_Title") !== undefined, 120, "the challenges window");
await frames(30);
await screenshot("hunter_running");
quit(0);
