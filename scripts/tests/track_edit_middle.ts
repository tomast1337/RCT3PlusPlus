// SPDX-License-Identifier: GPL-3.0-or-later
//
// Edits a coaster's track in its middle, as the player does with the construction panel open: lays a station and
// a row of straights on the game's blank landscape, clicks a straight between two others, swaps it for another
// piece that fits both, then takes the next one out. A click on the far open end builds on there, one on the end
// at the gap goes back to it, and building into the gap joins the track up again.
//
//   ./nob script scripts/tests/track_edit_middle.ts -- --no-audio

export {};

await park.open("Campaigns/Base/BlankLandscape.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
expect(build.pick("tracks/coasters/LoopingRC/LoopingRC", "LoopingRC", "designs"), "a looping coaster to build");
await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
await frames(3);
await ui.click("design_browser/content/build");
await frames(10);
const ride = build.construction()!.ride;
const laid = () => tracked(rides.list()[ride], "the coaster").track;
const { width, height } = map.size();
const at = { col: Math.floor(width / 2) - 6, row: Math.floor(height / 2) };
camera.look({ col: at.col + 5, row: at.row + 0.5 }, { col: at.col + 5, row: at.row + 9, up: 8 });
await frames(5);
const start = must(map.screen(at.col, at.row), `tile ${at.col}, ${at.row} in sight`);
pointer.move(start.x, start.y);
await frames(10);
await pointer.click(start.x, start.y);
await frames(30);
expect(laid().length > 0, "the station laid");
for (let i = 0; i < 6; ++i) {
    const before = laid().length;
    for (let tries = 0; tries < 3 && laid().length === before; ++tries) {
        await ui.click("placing/body/construction/AttractionEditor_IconCurve0");
        await frames(10);
    }
    expect(laid().length > before, `straight ${i} laid`);
}
const pieces = laid().length;
log("laid:", laid().join(" "));
await screenshot("laid");

/** Clicks the tiles round the layout until the piece picked mid-track is a straight, at least `from` pieces in. */
async function pick_straight(from: number): Promise<number> {
    const picked = () => {
        const s = build.construction()?.selected;
        return typeof s === "number" && s >= from && /^straight/i.test(laid()[s] ?? "") ? s : null;
    };
    for (let i = 0; i < 60 && picked() === null; ++i) {
        const p = map.screen(at.col + (i % 20) - 4, at.row + Math.floor(i / 20) - 1);
        if (p === undefined) continue;
        await pointer.click(p.x, p.y);
        await frames(3);
    }
    return must(picked(), "a straight picked mid-track");
}

// 1. A straight picked between two others offers only pieces that fit both, starting with the one there.
const first = await pick_straight(2);
const was = laid()[first]!.replace(/:tks$/, ""); // The track names its pieces with their tag
expect(build.construction()?.piece === was, `the picked piece offered first, not ${build.construction()?.piece}`);
await screenshot("picked");

// 2. The chain lift switched on offers the lifted straight in its place, which building swaps in; the track keeps
// its length and the pick steps on.
await ui.click("placing/body/construction/toggle0");
await frames(5);
const other = build.construction()?.piece ?? null;
expect(other !== null && other !== was, `another piece offered over ${was}`);
expect(build.construction()?.ghost === true && build.construction()?.clashes === false, "the swap clear");
await ui.click("placing/body/construction/AttractionEditor_IconCurve0");
await frames(15);
expect(laid()[first] === `${other}:tks`, `${other} in place of ${was}, not ${laid()[first]}`);
expect(laid().length === pieces, "the track kept its length");
expect(build.construction()?.selected !== first, "the pick stepped on along the track");
log("swapped:", laid().join(" "));
await screenshot("swapped");

// 3. A straight taken out leaves a gap, with the piece offered again where it was.
await pick_straight(first + 1);
await ui.click("placing/body/construction/demolish");
await frames(10);
expect(laid().length === pieces - 1, "the picked piece taken out");
expect(build.construction()?.selected === null, "building on at the gap");
expect(
    build.construction()?.ghost === true && build.construction()?.clashes === false,
    "the gap's piece offered, clear",
);
const gap = must(build.construction()?.ghostAt ?? undefined, "the gap's piece shown");
await screenshot("gap");

/** Clicks along the layout's row until building goes on at an open end, at the gap or away from it as `at_gap`. */
async function click_end(at_gap: boolean): Promise<boolean> {
    const there = () => {
        const c = build.construction();
        const g = c?.ghostAt;
        return c?.selected === null && g != null && (g.col === gap.col && g.row === gap.row) === at_gap;
    };
    for (let col = at.col - 2; col < at.col + 14 && !there(); ++col) {
        const p = map.screen(col, at.row);
        if (p === undefined) continue;
        await pointer.click(p.x, p.y);
        await frames(5);
    }
    return there();
}

// 4. A click on the track's other open end, past the gap, builds on there instead; one on the end at the gap goes
// back to it.
expect(await click_end(false), "building on at the far open end");
await ui.click("placing/body/construction/AttractionEditor_IconCurve0");
await frames(10);
expect(laid().length === pieces, "a straight laid at the far end");
await screenshot("far_end");
expect(await click_end(true), "building on at the gap again");

// 5. The gap's piece built joins the track up, and building goes on at its far end.
for (let tries = 0; tries < 3 && laid().length <= pieces; ++tries) {
    await ui.click("placing/body/construction/AttractionEditor_IconCurve0");
    await frames(10);
}
expect(laid().length === pieces + 1, "the gap built on");
const after = build.construction()?.ghostAt;
expect(after != null && (after.col !== gap.col || after.row !== gap.row), "building on past the joined gap");
log("rebuilt:", laid().join(" "));
await screenshot("rebuilt");
build.stop();
