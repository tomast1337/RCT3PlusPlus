// SPDX-License-Identifier: GPL-3.0-or-later
//
// Balloons: a campaign park with a balloon stall runs a while by day, so guests buy balloons and walk about holding
// them up on their strings. Then every guest holding one lets it go (the developer tool) and the loose balloons
// float up, drifting and swaying; a click on one pops it, and the guests near it turn to look.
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
// By day, so the balloons are seen in sunlight.
park.setDayMode("day");
park.setTime(0.5);
const holders = holding();
log(`holding balloons: ${holders.length} (${[...new Set(holders.map((p) => p.balloon))].join(", ")})`);
// The holder with the most others holding one near them, looked at from close by.
const near = (a: (typeof holders)[number], b: (typeof holders)[number]) => Math.hypot(a.col - b.col, a.row - b.row) < 4;
const holder = holders.reduce((a, b) =>
    holders.filter((h) => near(h, b)).length > holders.filter((h) => near(h, a)).length ? b : a,
);
// From about 10 m off, a little above the heads of those round them, once the light is that of midday.
const group = holders.filter((h) => near(h, holder));
const col = group.reduce((sum, h) => sum + h.col, 0) / group.length + 0.5;
const row = group.reduce((sum, h) => sum + h.row, 0) / group.length + 0.5;
camera.look({ col, row, up: 3 }, { col, row: row + 2.5, up: 7 });
await frames(150);
await screenshot("balloons_held");

const let_go = debug.use("let_balloons_go");
log(`balloons let go: ${let_go}`);
expect(let_go === holders.length, "every holder letting go");
expect(holding().length === 0, "no one holding a balloon after");
await frames(30);
await screenshot("balloons_floating");

// A click on a floating balloon in sight pops it, and the guests near it turn to look.
const turning = () => people.list().filter((p) => "gesture" in p && p.gesture === "turnlook").length;
const floating = people.balloons();
// The one nearest the middle of the view, clear of the bar and messages at the top.
const middle = (at: { x: number; y: number }) => Math.hypot(at.x - 0.5, at.y - 0.5);
const target = must(
    floating
        .map((b) => map.screen(b.col, b.row, b.up))
        .filter((at) => at !== undefined && at.y > 0.15)
        .reduce<{ x: number; y: number } | undefined>(
            (a, b) => (a === undefined || middle(b!) < middle(a) ? b : a),
            undefined,
        ),
    "a floating balloon in sight",
);
log(`clicking a balloon at ${target.x.toFixed(2)}, ${target.y.toFixed(2)}`);
const turned = turning();
await pointer.click(target.x, target.y);
// The pop is asked for with the click and done on the next step.
await until(() => people.balloons().length < floating.length, 60, "the clicked balloon popping");
log(
    `balloons floating: ${floating.length}, after the click: ${people.balloons().length}; turning to look: ${turned} then ${turning()}`,
);
expect(people.balloons().length === floating.length - 1, "the clicked balloon popped");
expect(turning() > turned, "guests near it turning to look");
await screenshot("balloon_popped");
await frames(90);
await screenshot("balloons_drifting_off");
quit(0);
