// SPDX-License-Identifier: GPL-3.0-or-later
//
// The big cat shows: a lion show and a tiger show built beside the road in from the entrance of the game's blank
// landscape, each with a queue to its entrance and a path from its exit, and opened to guests dropped on the
// paths. Their performers are part of the ride's own model, so as each show runs, its cats do the show's tricks
// there, and between shows its idle. Pictured mid-trick and between shows, one picture of each per show.
//
//   ./nob script scripts/tests/show_lions.ts -- --no-intro --no-audio --seed 1

export {};

const kinds = ["LionShow", "TigerShow"];

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(
    () => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined,
    1200,
    "the tool row and the build lists",
);
const gate = map.paths().reduce((a, b) => (b.row > a.row ? b : a));
const road = gate.row + 2;

/** The path panel's styles, once read: the first of each page that the other page lacks. */
let styles: { path: string; queue: string } | undefined;

/** Lays a path, or a queue, from tile `a` to tile `b`, with the camera on them. */
async function route(a: [number, number], b: [number, number], queue: boolean): Promise<void> {
    if (ui.find("footpaths") === undefined) {
        await ui.click("tools/Paths/Obj_Paths");
        await until(() => ui.find("footpaths/route") !== undefined, 120, "the path panel");
        await ui.toggle("footpaths/follow", false);
    }
    if (styles === undefined) {
        await ui.click("footpaths/paths");
        await frames(5);
        const paths = ui.children("footpaths/body") ?? [];
        await ui.click("footpaths/queues");
        await frames(5);
        const queues = ui.children("footpaths/body") ?? [];
        styles = {
            path: must(
                paths.find((n) => !queues.includes(n)),
                "a path style",
            ),
            queue: must(
                queues.find((n) => !paths.includes(n)),
                "a queue style",
            ),
        };
    }
    const button = `footpaths/body/${queue ? styles.queue : styles.path}`;
    // A click on the page shown already shuts it, and the panel opens again on a page of its own: click till it shows.
    for (let tries = 0; tries < 3 && ui.find(button) === undefined; ++tries) {
        await ui.click(`footpaths/${queue ? "queues" : "paths"}`);
        await frames(5);
    }
    await ui.click(button);
    await frames(2);
    // The view is narrow, about 5 columns either side from 80 up.
    const span = Math.max(Math.abs(a[0] - b[0]), Math.abs(a[1] - b[1])) / 2 + 1;
    await look_down((a[0] + b[0]) >> 1, (a[1] + b[1]) >> 1, Math.max(60, 17 * span));
    const laid = () => map.paths().some((p) => p.col === b[0] && p.row === b[1]);
    await ui.toggle("footpaths/route", false);
    await pointer.click(...on_view(a[0], a[1]));
    await ui.toggle("footpaths/route", true);
    // The route shows once the pointer rests on the goal, which can take a few frames after the camera moved.
    for (let wait = 1; wait <= 96 && !laid(); wait *= 2) {
        pointer.move(...on_view(b[0], b[1]));
        await frames(wait);
        await pointer.click(...on_view(b[0], b[1]));
    }
    await ui.toggle("footpaths/route", false);
    expect(laid(), `a path laid to ${b}`);
}

// The road in from the entrance, and a road across the park's front from it.
await route([gate.col, gate.row + 1], [gate.col, road - 1], false);
await route([gate.col - 16, road], [gate.col + 16, road], false);

// Each show below the road, one either side of the entrance: its entrance over its first column with a queue up to
// the road, its exit beside its first row on the east with a path up to the road.
const built: { kind: string; ride: RideIndex; middle: { col: number; row: number } }[] = [];
for (const [i, kind] of kinds.entries()) {
    const item = must(
        build.flatRides()!.find((r) => r.symbol === kind),
        `the ${kind} in the build list`,
    );
    const first = road + 4;
    const col = i === 0 ? gate.col - 4 - item.width : gate.col + 3;
    const right = col + item.width - 1;
    await look_down(col + (item.width >> 1), first + (item.length >> 1), 60);
    const had = new Set(rides.list().map((r) => r.index));
    expect(build.pick(item.overlay, item.symbol), `the ${kind} picked`);
    await frames(2);
    for (const [step, c, r] of [
        ["ride", col + ((item.width - 1) >> 1), first + ((item.length - 1) >> 1)],
        ["entrance", col, first - 1],
        ["exit", right + 1, first],
    ] as const) {
        pointer.move(...on_view(c, r));
        await frames(2);
        expect(
            build.placing()?.step === step && build.placing()?.problem === "none",
            `the ${kind}'s ${step} placeable at ${c}, ${r}, not ${JSON.stringify(build.placing())}`,
        );
        await pointer.click(...on_view(c, r));
        await frames(2);
    }
    build.stop();
    if (ui.find("info") !== undefined) await ui.click("info/close");
    const ride = must(
        rides.list().find((r) => !had.has(r.index)),
        `the ${kind} built`,
    ).index;
    await route([col, first - 2], [col, road + 1], true);
    await route([right + 2, first], [right + 2, road + 1], false);
    built.push({ kind, ride, middle: { col: col + item.width / 2, row: first + item.length / 2 } });
}

await ui.click("tools/Paths/Obj_Paths");
await until(() => ui.find("footpaths") === undefined, 60, "the path panel shut");
for (const { ride } of built) rides.setState(ride, "open");
park.dropParties(60, 3);

for (const { kind, ride, middle } of built) {
    const show = () =>
        must(
            park.shows().find((s) => s.ride === ride),
            `the ${kind}'s show`,
        );
    log(kind, "tricks", show().tricks.join(", "), `(${show().seconds.toFixed(1)} s)`);
    expect(show().tricks.length > 0, `the ${kind} has tricks`);
    camera.look(middle, { col: middle.col, row: middle.row - 5, up: 7 });
    // From the start of a show: one may be on already.
    await park.advanceUntil(() => !show().running, 600, `the ${kind}'s show between shows`);
    await park.advanceUntil(() => show().running && show().trick !== null, 900, `the ${kind}'s show starting`);
    const trick = must(show().trick, "the trick playing");
    expect(trick === show().tricks[0], `the ${kind}'s show opens with its first trick`);
    await park.advanceUntil(() => show().into > 8, 60, `some way into ${trick}`);
    await frames(5);
    log(kind, "trick", trick, "at", show().into.toFixed(1));
    await screenshot(`${kind}_trick`);
    await park.advanceUntil(() => !show().running, 600, `the ${kind}'s show ending`);
    await park.advance(3);
    await frames(5);
    await screenshot(`${kind}_idle`);
}
