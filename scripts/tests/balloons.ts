// SPDX-License-Identifier: GPL-3.0-or-later
//
// Balloons: a campaign park with a balloon stall runs a while, so guests buy balloons and walk about holding them
// up on their strings. Then every guest holding one lets it go (the developer tool), and the loose balloons float
// up and drift off, swaying, till they are gone.
//
//   ./nob script scripts/tests/balloons.ts -- --no-intro --no-audio --seed 1

export {};

await park.open("Campaigns/Base/La-La-Land.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
const stall = must(
    stalls.list().find((s) => !s.demolished && s.site !== null && s.items.some((i) => /balloon/i.test(i.item))),
    "a balloon stall",
);
log(`${stall.name}: ${stall.items.map((i) => i.item).join(", ")}`);
/** The guests the simulation walks who hold a balloon. */
const holding = () =>
    people
        .list()
        .filter((p) => "state" in p && p.state !== undefined)
        .map((p) => walked(p, "a walking guest"))
        .filter((p) => p.balloon !== undefined);
await ui.click("bar/Top_SuperFastForward");
await until(() => holding().length >= 6, 12000, "guests with balloons");
await ui.click("bar/Top_Play");
const holders = holding();
log(`holding balloons: ${holders.length} (${[...new Set(holders.map((p) => p.balloon))].join(", ")})`);
const holder = holders[0];
await look_down(holder.col, holder.row, 14);
await frames(10);
await screenshot("balloons_held");
const let_go = debug.use("let_balloons_go");
log(`balloons let go: ${let_go}`);
expect(let_go === holders.length, "every holder letting go");
expect(holding().length === 0, "no one holding a balloon after");
await frames(10);
await screenshot("balloons_floating");
await frames(60);
await screenshot("balloons_drifting_off");
quit(0);
