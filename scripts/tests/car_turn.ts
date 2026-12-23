// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 4D Terror design's seats, which its track turns: each piece holds how far the player set the cars to turn
// on it, and a seat turns on to that by the time its car leaves the piece, whatever the car's motion. Laid on the
// blank landscape and tested, watched every twentieth of a second: the seats turn round under way, and stand as
// the station's pieces set them once the train stops there. Screenshots of seats turned over, and at the station.
//
//   ./nob script scripts/tests/car_turn.ts -- --no-audio

export {};

/** Lays the saved design whose file holds `name` (its kind in brackets first, where another kind has a design of
 * that name) on a new blank landscape, and gives its place in rides.list(). */
async function lay(name: string): Promise<RideIndex> {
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
    const row = build.construction()!.designs.findIndex((f) => f.includes(name.replace(/^\[.*\]/, "")));
    expect(row >= 0, `${name} among ${build.construction()!.designs.join(", ")}`);
    const list = must(ui.find("design_browser/content/list"), "design_browser/content/list shown");
    const button = must(ui.find("design_browser/content/build"), "design_browser/content/build shown");
    const unit = (button.bottom - button.top) / 22; // A button is 22 of the window's units high
    // Under the column heads and the custom track's row, which stays first.
    await pointer.click(list.x, list.top + (18 + 16 * (row + 1) + 8) * unit);
    await frames(5);
    await ui.click("design_browser/content/build");
    await frames(10);
    // Somewhere it may stand, looking down on the middle of the map.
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
    // The construction panel shut, as when the player tests from the ride's window: taking out the ground tool and
    // putting it away shuts it.
    await ui.click("tools/Land/Land");
    await frames(3);
    await ui.click("tools/Land/Land_Brush_Height");
    await until(() => ui.find("land_panel/Land_Vertex") !== undefined, 60, "the land panel");
    await frames(5);
    await ui.click("tools/Land/Land_Brush_Height");
    await frames(5);
    return ride;
}

/** Looks at `car` from close by its side, `rise` metres above it (higher to see into a trough), paused so it stays
 * there, and saves a screenshot named `name`. */
async function shoot(car: MapPoint, name: string, rise = 2): Promise<void> {
    await ui.click("bar/Top_Pause");
    // The camera looks at a point on the ground: one past the car on the line from the eye through it.
    const up = car.up ?? 0;
    const eye = { col: car.col + 2, row: car.row + 3, up: up + rise };
    const past = up / rise;
    camera.look({ col: car.col - 2 * past, row: car.row - 3 * past, up: 0 }, eye);
    await frames(5);
    await screenshot(name);
    await ui.click("bar/Top_Pause");
}

const ride = await lay("4D Terror");
expect(rides.setState(ride, "testing") == null, "tested");
let widest = 0; // The furthest a seat turned under way
let standing = 0; // The furthest a seat stood off upright while its train stood at the station
let stood = 0; // Looks at a train standing at the station
let turnedShot = false;
let standingShot = false;
for (let k = 0; k < 150 * 20; ++k) {
    await park.advance(1 / 20);
    const r = tracked(rides.list()[ride], "the ride");
    for (const [t, train] of (r.trainsAt ?? []).entries()) {
        const most = Math.max(0, ...train.swings.map(Math.abs));
        const car = r.cars[t * train.swings.length];
        if (train.station === null) {
            widest = Math.max(widest, most);
            if (!turnedShot && most > 2.5 && car !== undefined) {
                turnedShot = true;
                await shoot(
                    r.cars[t * train.swings.length + train.swings.findIndex((s) => Math.abs(s) === most)],
                    "car_turn_turned_over",
                    8,
                );
            }
        } else if (train.speed === 0) {
            ++stood;
            standing = Math.max(standing, most);
            if (!standingShot && car !== undefined && k > 60 * 20) {
                standingShot = true;
                await shoot(car, "car_turn_standing_at_the_station");
            }
        }
    }
}
log(
    "4D Terror: seats turned up to",
    widest.toFixed(3),
    "rad under way, stood up to",
    standing.toFixed(4),
    "rad off upright at the station in",
    stood,
    "looks",
);
expect(widest > 2.5, `4D Terror's seats turned over under way, only ${widest.toFixed(3)} rad`);
expect(stood > 0, "a 4D Terror train standing at the station");
expect(
    standing < 0.05,
    `4D Terror's seats upright at the station, as its pieces set them, not ${standing.toFixed(4)} rad off`,
);
