// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Fliptastic design, a Reverser coaster: laid on the blank landscape and tested, its cars turn round as they
// go over each reverser piece and run on facing back the way they came, then turn again over the next; the test
// finishes its lap. Screenshots of a car halfway round on a reverser and of one running on facing back.
//
//   ./nob script scripts/tests/reverser.ts -- --no-audio

export {};

const kName = "Fliptastic";

/** Lays the saved design whose file holds `name` on a new blank landscape, and gives its place in rides.list() and
 * the lap time its file was saved with (0 for none). */
async function lay(name: string): Promise<[RideIndex, number]> {
    await park.open("Campaigns/Base/BlankLandscape.dat");
    await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined && build.flatRides() !== undefined, 1200, "tools");
    await until(() => build.designs() !== undefined, 1200, "the saved designs");
    const d = must(
        build.designs()!.find((d) => d.file.includes(name)),
        `the ${name} design`,
    );
    expect(build.pick(must(d.overlay, `${name}'s ride`), d.symbol, "designs"), `${name}'s kind to build`);
    await until(() => ui.find("design_browser") !== undefined, 600, "the designs window");
    await frames(3);
    const row = build.construction()!.designs.findIndex((f) => f.includes(name));
    expect(row >= 0, `${name} among ${build.construction()!.designs.join(", ")}`);
    const list = must(ui.find("design_browser/content/list"), "design_browser/content/list shown");
    const button = must(ui.find("design_browser/content/build"), "design_browser/content/build shown");
    const unit = (button.bottom - button.top) / 22; // A button is 22 of the window's units high
    // Under the column heads and the custom track's row, which stays first.
    await pointer.click(list.x, list.top + (18 + 16 * (row + 1) + 8) * unit);
    await frames(5);
    await ui.click("design_browser/content/build");
    await frames(10);
    const { width, height } = map.size();
    const middle = { col: Math.floor(width / 2), row: Math.floor(height / 2) };
    camera.look(middle, { col: middle.col, row: middle.row + 60, up: 90 });
    await frames(5);
    let here: [number, number] = [0.5, 0.5];
    let spot = false;
    for (let k = 0; k < 60 && !spot; ++k) {
        here = [0.2 + 0.05 * (k % 12), 0.3 + 0.1 * Math.floor(k / 12)];
        pointer.move(...here);
        await frames(3);
        const c = build.construction();
        spot = c !== undefined && c.ghost && c.refusal === "";
    }
    expect(spot, `clear ground for ${name}: ${build.construction()?.refusal}`);
    await pointer.click(...here);
    await frames(30);
    const ride = must(rides.list().at(-1), "the ride laid").index;
    expect(tracked(rides.list()[ride], name).pieces > 0, `${name} laid`);
    // The construction panel shut, as when the player tests from the ride's window.
    await ui.click("tools/Land/Land");
    await frames(3);
    await ui.click("tools/Land/Land_Brush_Height");
    await until(() => ui.find("land_panel/Land_Vertex") !== undefined, 60, "the land panel");
    await frames(5);
    await ui.click("tools/Land/Land_Brush_Height");
    await frames(5);
    return [ride, d.saved?.time ?? 0];
}

/** Looks at `car` from close by its side, paused so it stays there, and saves a screenshot named `name`. */
async function shoot(car: MapPoint, name: string): Promise<void> {
    await ui.click("bar/Top_Pause");
    const up = car.up ?? 0;
    const rise = 4;
    const eye = { col: car.col + 2, row: car.row + 3, up: up + rise };
    const past = up / rise;
    camera.look({ col: car.col - 2 * past, row: car.row - 3 * past, up: 0 }, eye);
    await frames(5);
    await screenshot(name);
    await ui.click("bar/Top_Pause");
}

const [ride, saved] = await lay(kName);
expect(rides.setState(ride, "testing") == null, "tested");
let turns = 0; // Times a car came off a reverser facing the other way
let backwards = 0; // Looks at a car under way facing back
let halfwayShot = false;
let backShot = false;
let lapTime = 0;
let last: boolean[] = [];
for (let k = 0; k < 400 * 10 && lapTime === 0; ++k) {
    await park.advance(1 / 10);
    const r = tracked(rides.list()[ride], "the ride");
    expect((r.crashes ?? 0) === 0, `${kName} not crashed`);
    let car = 0;
    for (const train of r.trainsAt ?? []) {
        for (const [c, turned] of train.turned.entries()) {
            const back = Math.abs(Math.cos(turned) + 1) < 1e-3;
            if (last[car + c] !== undefined && back !== last[car + c] && Math.abs(Math.sin(turned)) < 1e-3) ++turns;
            last[car + c] = back;
            if (back && train.speed > 1) ++backwards;
            const where = r.cars[car + c];
            if (!halfwayShot && where !== undefined && Math.abs(Math.sin(turned)) > 0.95) {
                halfwayShot = true;
                await shoot(where, "reverser_halfway_round");
            }
            if (!backShot && where !== undefined && back && train.speed > 3 && train.station === null) {
                backShot = true;
                await shoot(where, "reverser_running_back");
            }
        }
        car += train.turned.length;
    }
    if (r.graphSamples > 0) lapTime = r.lapTime ?? 0;
}
log(kName, "cars turned round", turns, "times; looks at a car facing back under way", backwards);
log(kName, "lap", lapTime.toFixed(2), "s, saved with", saved.toFixed(2), "s");
expect(turns >= 2, `${kName}'s cars turned round on its reversers, only ${turns} times`);
expect(backwards > 0, `${kName}'s cars ran on facing back`);
expect(halfwayShot && backShot, "a car seen halfway round and facing back");
expect(lapTime > 0, `${kName}'s test finished its lap`);
