// SPDX-License-Identifier: GPL-3.0-or-later
//
// Predators and prey: a grown lion bought into a run-down zoo's zebra enclosure, hungry or not, runs down the prey
// in reach and kills it. The park posts a message, the kill bursts out, and the body lies where it fell, slowly sinking.
// Saved and loaded, the body is still there. Screenshots: the chase, the lion springing, the kill, and the body afterwards.
//
//   ./nob script scripts/tests/predators.ts -- --no-intro --no-audio --seed 1

export {};

const kKilled = "WildAnimalMessage_Killed";

await park.open("Campaigns/Base/Wild/RunDownZoo.dat");
await park.ready();
await until(() => ui.find("tools/Land/Land") !== undefined, 300, "the tool row");

const zebra = must(
    animals.list().find((a) => a.species.toLowerCase() === "zebra" && a.enclosure >= 0 && !a.crated),
    "a zebra in an enclosure",
);
log("zebra", JSON.stringify(zebra));
const col = Math.floor(zebra.at.col);
const row = Math.floor(zebra.at.row);
await look_down(col + 0.5, row + 0.5);
const had = new Set(animals.list().map((a) => a.id));
expect(build.pick("WildAnimals/WildAnimals", "lion", "adult male"), "the adult male lion in the animal list");
await pointer.click(...on_view(col + 0.5, row + 0.5));
await frames(3);
build.stop();
const lion = must(
    animals.list().find((a) => !had.has(a.id)),
    "the lion bought",
);
log("lion", JSON.stringify(lion));
expect(
    lion.enclosure === zebra.enclosure,
    `the lion in the zebra's enclosure ${zebra.enclosure}, not ${lion.enclosure}`,
);

const now = (id: number) => animals.list().find((a) => a.id === id);
// Out of its crate, the lion goes after the prey in reach in its enclosure: the zebra or the horses.
await park.advanceUntil(() => (now(lion.id)?.hunting ?? -1) >= 0, 900, "the lion hunting");
const quarry = must(now(must(now(lion.id), "the lion").hunting), "the lion's quarry");
log("hunting", JSON.stringify(quarry), "hunger", now(lion.id)?.hunger);
// Near its prey, the lion springs at it once.
let leapt = false;
for (let i = 0; i < 600 && !leapt && now(quarry.id) !== undefined; ++i) {
    await frames(1);
    const l = now(lion.id);
    if (l?.motion === "Leap") {
        leapt = true;
        camera.look({ col: l.at.col, row: l.at.row, up: 0.5 }, { col: l.at.col - 3, row: l.at.row - 1.5, up: 2.5 });
        await frames(1);
        await screenshot("predators_leap");
    }
}
expect(leapt, "the lion springing at its prey");
await frames(1);
log("lion", JSON.stringify(now(lion.id)), "quarry", JSON.stringify(now(quarry.id)));
const a = must(now(lion.id), "the lion");
const b = now(quarry.id) ?? quarry;
const mid = { col: (a.at.col + b.at.col) / 2, row: (a.at.row + b.at.row) / 2 };
camera.look({ col: mid.col, row: mid.row, up: 0.5 }, { col: mid.col - 3, row: mid.row - 1.5, up: 3 });
await frames(5);
await screenshot("predators_chase");

await park.advanceUntil(() => now(quarry.id) === undefined, 120, "the quarry caught");
const told = park.messages().filter((m) => m.key === kKilled);
log("messages", JSON.stringify(told));
expect(
    told.some((m) => m.name === quarry.name),
    `a message that ${quarry.name} was killed`,
);
const bodies = animals.carcasses();
log("carcasses", JSON.stringify(bodies));
expect(bodies.length === 1, `one body left, not ${bodies.length}`);
expect((now(lion.id)?.hunger ?? 1) < 0.2, "the lion fed");
const above = { col: bodies[0].col, row: bodies[0].row + 2, up: 5 };
camera.look({ col: bodies[0].col, row: bodies[0].row, up: 0.3 }, above);
await frames(3);
const bursts = map.effects().filter((e) => e.effect.toLowerCase().startsWith("animalkill"));
log("kill bursts", JSON.stringify(bursts));
expect(bursts.length === 2, "both kill bursts where the zebra fell");
await frames(15);
log(
    "kill bursts live",
    JSON.stringify(
        map
            .effects()
            .filter((e) => e.effect.toLowerCase().startsWith("animalkill"))
            .map((e) => e.live),
    ),
);
await screenshot("predators_kill");
// Fallen, it lies still.
await park.advance(15);
camera.look({ col: bodies[0].col, row: bodies[0].row, up: 0.3 }, above);
await frames(3);
await screenshot("predators_body");

// The body sinks slowly into the ground, and lies a good while before it is gone.
await park.advanceUntil(() => (animals.carcasses()[0]?.sunk ?? 0) > 0.2, 600, "the body sinking");
expect(animals.carcasses().length === 1, "the body still there, sinking");
log("sunk", animals.carcasses()[0].sunk);

// Saved and loaded, the body lies where it was, as far sunk.
const body = animals.carcasses()[0];
await files_menu("File_SaveGame");
await until(() => ui.find("park_files") !== undefined, 120, "the save window");
await ui.click("park_files/content/open");
await until(() => ui.find("park_files") === undefined, 120, "the save window to close");
await files_menu("File_LoadGame");
// Loading asks first whether to save; the park was saved just now.
await until(() => ui.find("load_question") !== undefined, 120, "the question before loading");
await ui.click("load_question/content/answer1");
const saved_row = "park_files/content/list/view/content/row0";
await until(() => ui.find(saved_row) !== undefined, 120, "the save in the load window");
await ui.click(saved_row);
await ui.click("park_files/content/open");
await until(() => animals.carcasses().length === 1, 1200, "the body back after loading");
const back = animals.carcasses()[0];
log("body back", JSON.stringify(back));
expect(
    Math.abs(back.col - body.col) < 0.01 &&
        Math.abs(back.row - body.row) < 0.01 &&
        Math.abs(back.sunk - body.sunk) < 0.05,
    `the body where it was, as far sunk: ${JSON.stringify(body)}, not ${JSON.stringify(back)}`,
);

quit();
