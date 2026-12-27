// SPDX-License-Identifier: GPL-3.0-or-later
//
// Coaster designs from the two earlier games (".td4", ".td6" files put in the player's folder of designs), each on a
// fresh blank landscape: picked from its kind's designs window, laid in the middle of the map, tested, and left
// running its test laps for a screenshot (their entrances and exits are not brought over, so they cannot open). Each
// must come over closed round and finish its test; one whose pieces could not all be matched is laid open and fails
// here, as its warning message says. Every design is tried, and the failures are listed at the end.
//
// Put the designs to try in the folder of designs first; the script tries every one it finds, or those whose file
// names hold one of the words given after a second `--`:
//
//   ./nob script scripts/tests/old_designs.ts -- --no-intro --no-audio --seed 1 -- "Loop" "Mouse"

export {};

/** Park seconds a test may run before it counts as unfinished. */
const kTestSeconds = 600;

const wanted = args();

async function blank(): Promise<void> {
    await park.open("Campaigns/Base/BlankLandscape.dat");
    await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
}

await blank();
await until(() => build.designs() !== undefined, 1200, "the saved designs");
const earlier = build
    .designs()!
    .filter((d) => /\.td[46]$/i.test(d.file))
    .sort((a, b) => a.file.localeCompare(b.file));
const chosen = wanted.length > 0 ? earlier.filter((d) => wanted.some((w) => d.file.includes(w))) : earlier;
expect(
    chosen.length > 0,
    `earlier games' designs in the folder of designs, among ${earlier.map((d) => d.file).join(", ")}`,
);
log("trying", chosen.map((d) => `${d.file} as ${d.symbol}`).join(", "));

/** Clicks row `row` of the open designs window (0 the custom track's). */
async function clickRow(row: number): Promise<void> {
    const list = must(ui.find("design_browser/content/list"), "design_browser/content/list shown");
    const button = must(ui.find("design_browser/content/build"), "design_browser/content/build shown");
    const unit = (button.bottom - button.top) / 22; // A button is 22 of the window's units high
    await pointer.click(list.x, list.top + (18 + 16 * row + 8) * unit);
    await frames(3);
}

let aimed = { x: 0.5, y: 0.5 };

/** Moves the pointer until the design in hand has its first piece on tile `goal`; whether it does. */
async function aim(goal: { col: number; row: number }): Promise<boolean> {
    let at = { ...goal };
    for (let i = 0; i < 4; ++i) {
        camera.look({ col: at.col, row: at.row }, { col: at.col, row: at.row + 30, up: 45 });
        await frames(4);
        aimed = must(map.screen(at.col, at.row), `tile ${at.col}, ${at.row} in sight`);
        pointer.move(aimed.x, aimed.y);
        await frames(4);
        const g = build.construction()?.ghostAt;
        if (!g) return false;
        if (g.col === goal.col && g.row === goal.row) return true;
        at = { col: at.col + goal.col - g.col, row: at.row + goal.row - g.row };
    }
    return false;
}

/** Lays, tests and opens design `d`, failing on the first thing that goes wrong. */
async function run(d: (typeof chosen)[number]): Promise<void> {
    const name = d.file.replace(/\.td[46]$/i, "");
    expect(d.overlay !== null, `a ride of kind ${d.symbol} for ${d.file}`);
    await blank();
    // ── 1. Picked from its kind's window and built ──
    expect(build.pick(d.overlay!, d.symbol, "designs"), `${d.symbol} to build`);
    await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
    await frames(3);
    const files = build.construction()!.designs;
    let found = false;
    for (let row = 1; row <= files.length && !found; ++row) {
        await clickRow(row);
        found = build.construction()?.shown === d.file;
    }
    expect(found, `${d.file} in its window, among ${files.join(", ")}`);
    await ui.click("design_browser/content/build");
    await frames(10);
    expect(ui.find("design_browser") === undefined, "the window closed by Build");

    // ── 2. Laid in the middle of the map, cutting the ground where it must ──
    const { width, height } = map.size();
    const middle = { col: Math.floor(width / 2), row: Math.floor(height / 2) };
    expect(await aim(middle), `${name}'s ghost in the middle of the map`);
    if (build.construction()!.refusal === "PlaceObject_IntersectsGround") {
        await ui.click("design_placing/TerrainFlattener_SmoothOff");
        await frames(3);
    }
    expect(build.construction()!.refusal === "", `${name} may stand, not ${build.construction()!.refusal}`);
    const ride = build.construction()!.ride;
    await pointer.click(aimed.x, aimed.y);
    await frames(30);
    const info = () => tracked(rides.list()[ride], "the ride");
    expect(info().pieces > 0, `${name} laid`);
    if (build.construction() !== undefined) build.stop();
    await frames(5);
    const leftOut = park.messages().some((m) => m.key === "Rct3pp_OldDesignPiecesLeftOut");
    expect(!leftOut, `every piece of ${name} matched`);

    // ── 3. Closed round: tested to the end of a lap ──
    const refused = rides.setState(ride, "testing");
    expect(refused == null, `${name} closed round and tested, not refused: ${refused}`);
    let finished = false;
    for (let t = 0; t < kTestSeconds && !finished; ++t) {
        await park.advance(1);
        expect((info().crashes ?? 0) === 0, `${name} tested without a crash`);
        finished = info().graphSamples > 0;
    }
    if (!finished) {
        const tr = info().trainsAt?.[0];
        log(
            name,
            "unfinished:",
            tr ? `${tr.front.toFixed(1)} m of ${(info().trackLength ?? 0).toFixed(1)}, speed ${tr.speed}` : "no train",
            JSON.stringify(park.messages().map((m) => m.key)),
        );
        const at = info().cars[0];
        if (at)
            log(
                "stopped on",
                JSON.stringify(
                    map
                        .objects()
                        .filter(
                            (o) =>
                                Math.abs(o.col - at.col) < 2 &&
                                Math.abs(o.row - at.row) < 2 &&
                                o.overlay.toLowerCase().startsWith("tracks/"),
                        )
                        .map((o) => `${o.symbol}@${o.col},${o.row}`),
                ),
                JSON.stringify(at),
            );
        if (at) camera.look({ col: at.col, row: at.row }, { col: at.col + 8, row: at.row + 10, up: (at.up ?? 0) + 8 });
        await frames(10);
        await screenshot(`old_design_unfinished_${name.replace(/[^A-Za-z0-9]+/g, "_")}`);
    }
    expect(finished, `${name}'s test finished in ${kTestSeconds} s`);
    log(name, "pieces", info().pieces, "ratings", JSON.stringify(info().ratings ?? null));

    // ── 4. Its train running on, from above: the doors are not brought over, so it stays testing ──
    await park.advance(20);
    expect(info().trainsAt?.some((tr) => Math.abs(tr.speed) > 0.5) ?? false, `${name}'s train still running`);
    const at = info().cars[0] ?? { col: middle.col, row: middle.row };
    camera.look(
        { col: at.col, row: at.row },
        { col: at.col + 10, row: at.row + 14, up: ("up" in at ? (at.up ?? 0) : 0) + 9 },
    );
    await frames(20);
    await screenshot(`old_design_${name.replace(/[^A-Za-z0-9]+/g, "_")}`);
}

const failed: string[] = [];
for (const d of chosen)
    try {
        await run(d);
    } catch (e) {
        failed.push(`${d.file}: ${e instanceof Error ? e.message : String(e)}`);
        log("FAILED", failed[failed.length - 1]);
    }
expect(failed.length === 0, `every design laid, closed and tested; not ${failed.join("; ")}`);
