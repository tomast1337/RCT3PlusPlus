// SPDX-License-Identifier: GPL-3.0-or-later
//
// Career scenarios' objectives windows: each goal reads as what is asked with its target, then what counts towards
// it (which coasters, which species, what a VIP wants and puts up with) and when it is checked. Screenshots: the
// window in each park, as goal_<park>. A goal not met yet that the game words its progress for shows that line too.
//
//   ./nob script scripts/tests/goal_texts.ts -- --no-intro --no-audio --seed 1

export {};

const kParks = [
    "BoxOffice",
    "BroomLake",
    "La-La-Land",
    "Soaked/FountainOfYouth",
    "Soaked/TreasureIsland",
    "Soaked/WorldOfTheSea",
    "Wild/LostLandOfTheDinosaurs",
    "Wild/RunDownZoo",
    "Wild/Pyramids",
];
const kWindow = "Objectives_DialogTitle";
const kDay = 90 / 7;

/** The text of every label in the window, top to bottom as made. */
function labels(): string[] {
    const out: string[] = [];
    const walk = (path: string) => {
        for (const child of ui.children(path) ?? []) {
            const at = `${path}/${child}`;
            const w = ui.find(at);
            if (w?.text && child.includes("label")) out.push(w.text);
            walk(at);
        }
    };
    walk(kWindow);
    return out;
}

for (const name of kParks) {
    await park.open(`Campaigns/Base/${name}.dat`, { sandbox: false });
    await park.ready();
    await until(() => ui.find("tools/Management") !== undefined, 1200, "the tool row");
    park.setDate(park.date() + kDay);
    await frames(30);
    if (ui.find(kWindow) === undefined) {
        if (ui.find("tools/Management/Man_Objectives") === undefined)
            await ui.click(`tools/Management/${must(ui.children("tools/Management"), "tools/Management shown")[0]}`);
        await until(() => ui.find("tools/Management/Man_Objectives") !== undefined, 120, "the management menu");
        await ui.click("tools/Management/Man_Objectives");
    }
    await until(() => ui.find(kWindow) !== undefined, 120, "the objectives window");
    await frames(10);
    const shown = labels();
    log(name, JSON.stringify(shown));
    const goals = park.goals().filter((g) => g.challenge === null && g.level === 0);
    expect(
        shown.some((t) => t.includes(":") || t.includes("(")),
        `${name}: a goal with its target`,
    );
    if (goals.some((g) => g.kind === "VIPCondition"))
        expect(
            shown.some((t) => /\(.+\)/.test(t)),
            `${name}: the VIP named`,
        );
    // A goal not yet met that the game words its progress for shows the game's own line for it.
    if (
        goals.some(
            (g) => !g.completed && (g.kind === "NumAnimalsOfSpeciesCondition" || g.kind === "MinAnimalHealthCondition"),
        )
    )
        expect(
            shown.some((t) => t.startsWith("Current: ")),
            `${name}: the game's progress line`,
        );
    await screenshot(`goal_${name.slice(name.indexOf("/") + 1)}`);
}
quit(0);
