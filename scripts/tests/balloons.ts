// SPDX-License-Identifier: GPL-3.0-or-later
//
// Balloons: a campaign park with a balloon stall runs a while by day, so guests buy balloons and walk about holding
// them up on their strings. Stalls of crocodile, UFO and wild animal balloons go in beside its paths first, so each
// kind is seen held: a flat picture of the balloon facing the eye. Then every guest holding one lets it go (the
// developer tool) and the loose balloons float up, drifting and swaying; a click on one pops it, and the guests near
// it turn to look.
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
// The themed balloon stalls, each on grass east of a path near the balloon stall, turned to face it (west), selling
// balloons only, opened.
await until(() => build.stalls() !== undefined, 1200, "the build lists");
const themed = ["SafariHatStall", "UFOBallonStall", "CrocodileBalloonStall"];
const site = must(stall.site, "the balloon stall's site");
const pathTiles = map.paths();
const isPath = (col: number, row: number) => pathTiles.some((p) => p.col === col && p.row === row);
const beside = pathTiles
    .filter((p) => !p.raised && !p.queue && !isPath(p.col + 1, p.row))
    .sort((a, b) => Math.hypot(a.col - site.col, a.row - site.row) - Math.hypot(b.col - site.col, b.row - site.row));
// Apart from each other, so each draws guests of its own.
const taken: { col: number; row: number }[] = [site];
for (const symbol of themed) {
    const kind = must(
        build.stalls()!.find((s) => s.symbol === symbol),
        `the ${symbol} to pick`,
    );
    expect(build.pick(kind.overlay, kind.symbol), `${symbol} picked`);
    await frames(2);
    let placed = false;
    for (const road of beside) {
        if (placed || taken.some((t) => Math.hypot(t.col - road.col - 1, t.row - road.row) < 4)) continue;
        camera.look(
            { col: road.col + 1.5, row: road.row + 0.5 },
            { col: road.col + 1.5, row: road.row + 10.5, up: 25 },
        );
        await frames(2);
        const spot = map.screen(road.col + 1, road.row);
        if (spot === undefined) continue;
        pointer.move(spot.x, spot.y);
        await frames(3);
        for (let turn = 0; turn < 4 && build.placing()?.site?.turns !== 1; ++turn) {
            await ui.click("placing/IconAttractionEditorRotate");
            pointer.move(spot.x, spot.y);
            await frames(3);
        }
        if (build.placing()?.problem !== "none") continue;
        await pointer.click(spot.x, spot.y);
        await frames(3);
        placed = true;
        taken.push({ col: road.col + 1, row: road.row });
    }
    expect(placed, `a place for the ${symbol}`);
    build.stop();
    await frames(2);
    const built = must(
        stalls.list().find((s) => s.symbol === `${symbol}:sta` && !s.demolished),
        `the ${symbol} in the park`,
    );
    await until(() => stalls.list()[built.index].joined, 60, `the park running the ${symbol}`);
    // Anything but balloons goes off its menu: a click on its handle, then on the bin at the menu's bottom-left.
    if (built.items.some((i) => !/balloon/i.test(i.item))) {
        stalls.show(built.index);
        await until(() => ui.find("info") !== undefined, 120, `the ${symbol}'s window`);
        await ui.click("info/Stall_ItemsIcon");
        await frames(2);
        const pane = must(ui.find("info/body/StallMenu"), "its menu");
        const tick = must(ui.find("info/body/StallMenu/Stall_Synchronize"), "its synchronise tick");
        const bin = [pane.left + (tick.right - tick.left) / 2, pane.bottom - (tick.bottom - tick.top) / 2] as const;
        const others = () => stalls.list()[built.index].items.some((i) => !/balloon/i.test(i.item));
        for (let tries = 0; tries < 4 && others(); ++tries) {
            const row = stalls.list()[built.index].items.findIndex((i) => !/balloon/i.test(i.item));
            const name = must(ui.find(`info/body/StallMenu/menu/view/content/ItemName${row}`), `its item ${row}`);
            await pointer.click(name.left - (tick.right - tick.left) / 2, name.y);
            await frames(1);
            await pointer.click(bin[0], bin[1]);
            await frames(2);
        }
        expect(!others(), `the ${symbol} selling balloons only`);
    }
    await ui.click("info/close");
    await frames(2);
    const opened = stalls.setState(built.index, "open");
    expect(opened == null, `the ${symbol} open, not ${opened}`);
    log(
        `${built.name}: ${stalls
            .list()
            [built.index].items.map((i) => i.item)
            .join(", ")}`,
    );
}
/** The guests the simulation walks who hold a balloon. */
const holding = () =>
    people
        .list()
        .filter((p) => "state" in p && p.state !== undefined)
        .map((p) => walked(p, "a walking guest"))
        .filter((p) => p.balloon !== undefined);
/** The kinds of balloon held: the plain one, the stalls' themed ones and one of the wild animals. */
const kinds = [/^Balloon:/, /^CrocodileBalloon:/, /^UFOBalloon:/, /^(Tiger|Elephant|Rhino|Monkey)Balloon:/];
await ui.click("bar/Top_SuperFastForward");
const everyKind = () => holding().length >= 6 && kinds.every((k) => holding().some((p) => k.test(p.balloon!)));
for (let wait = 0; wait < 10 && !everyKind(); ++wait) {
    await frames(2000);
    const sold = stalls
        .list()
        .filter((s) => s.items.some((i) => /balloon/i.test(i.item)))
        .map((s) => `${s.symbol} ${s.joined ? s.customers : "-"}`);
    log(
        `held: ${holding()
            .map((p) => p.balloon!.split(":")[0])
            .join(" ")}; sold: ${sold.join(", ")}`,
    );
}
expect(everyKind(), "guests with balloons of every kind");
await ui.click("bar/Top_Play");
// By day, so the balloons are seen in sunlight.
park.setDayMode("day");
park.setTime(0.5);
const holders = holding();
log(`holding balloons: ${holders.length} (${[...new Set(holders.map((p) => p.balloon))].join(", ")})`);
/** A narrow view from a little above a balloon `up` over the ground at `col`, `row`. The camera looks at a point on
 *  the ground, so it looks at the one beyond the balloon on the line from the eye. */
async function closeUp(col: number, row: number, up: number, shot: string): Promise<void> {
    const fov = camera.fov();
    const back = 1.5;
    const eyeUp = up + 1.2;
    camera.fov(0.35);
    camera.look({ col, row: row + back * (1 - eyeUp / (eyeUp - up)) }, { col, row: row + back, up: eyeUp });
    await frames(3);
    await screenshot(shot);
    camera.fov(fov);
}
// Each kind close up, held by one guest.
for (const kind of kinds) {
    const one = must(
        holding().find((p) => kind.test(p.balloon!)),
        `a guest holding a ${kind.source} balloon`,
    );
    await closeUp(one.col, one.row, 2.3, `balloon_${one.balloon!.split(":")[0]}`);
}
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
// One of them close up, a few metres up by now.
const loose = must(people.balloons()[0], "a floating balloon");
await closeUp(loose.col, loose.row, loose.up - holder.up, "balloon_floating_close");
camera.look({ col, row, up: 3 }, { col, row: row + 2.5, up: 7 });
await frames(2);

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
