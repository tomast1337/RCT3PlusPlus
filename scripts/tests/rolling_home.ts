// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reverse coasters rolling home: Escape From Planet Earth and Force 9, each laid from its saved design on the blank
// landscape and tested. After its train tops out on the tower and falls back, the launch stretch slows it the harder
// the nearer it comes to the station, once it is faster than the station's speed; the station takes it once its tail
// is on the platform, and over the last few metres it is eased in, slower the less room is left, to stand where it
// set off. Watched at every step of the park's simulation, the speed against the distance left is logged, and the train is
// shot as it backs onto the platform and as it stands.
//
//   ./nob script scripts/tests/rolling_home.ts -- --no-audio

export {};

/** Lays the saved design whose file holds `name` on a new blank landscape, and gives its place in rides.list(). */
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
    return ride;
}

/** Looks at `car` from its side, a few metres off and up, paused so it stays there, and saves a screenshot `name`. */
async function shoot(car: MapPoint, name: string): Promise<void> {
    await ui.click("bar/Top_Pause");
    const up = car.up ?? 0;
    const rise = 4;
    const eye = { col: car.col + 4, row: car.row + 6, up: up + rise };
    const past = up / rise; // The camera looks at a point on the ground, on the line from the eye through the car
    camera.look({ col: car.col - 4 * past, row: car.row - 6 * past, up: 0 }, eye);
    await frames(5);
    await screenshot(name);
    await ui.click("bar/Top_Pause");
}

for (const design of ["Escape From Planet Earth", "Force 9"]) {
    const ride = await lay(design);
    expect(rides.setState(ride, "testing") == null, "tested");
    const trains = () => tracked(rides.list()[ride], design).trainsAt ?? [];
    await park.advanceUntil(() => trains().length > 0, 30, `${design}'s train`);
    const first = () => must(trains()[0], `${design}'s train`);
    expect(first().speed === 0, `${design}'s train standing in the station first`);
    const rest = first().front; // Where it sets off from, and stands again once home
    const length = first().length;
    const stationSpeed = 8; // A reverse coaster's station takes trains at, as its ride's file has it
    const way: string[] = []; // Within 40 m of home on the way back, each step's distance left and speed
    let fell = false; // Topped out and falling back
    let home = false; // At rest where it set off
    let seconds = 0; // From top-out to rest
    let hardest = 0; // The hardest it was slowed on the way back, metres a second each second
    let hardestAt = 0; // How far from home that was
    let overRamp = 0; // Inside the last four metres, the furthest over the station's ramp it went
    let last = first();
    let lastLeft = 0;
    let onPlatform = false;
    const step = 1 / 4; // A step of the park's simulation
    for (let k = 0; k < 120 / step && !home; ++k) {
        await park.advance(step);
        const t = first();
        const left = t.front - rest;
        if (!fell && left > length && t.speed < 0) fell = true;
        if (fell) {
            seconds += step;
            const slowed = (t.speed - last.speed) / step;
            if (slowed > hardest) {
                hardest = slowed;
                hardestAt = left;
            }
            if (left < 40) way.push(`${left.toFixed(2)} m ${(-t.speed).toFixed(2)} m/s`);
            // Over the last four metres no faster than a quarter of the station's speed for each metre left as the
            // step began, a fifth of it at the least.
            if (lastLeft < 4 && left > 0.05)
                overRamp = Math.max(overRamp, -t.speed - stationSpeed * Math.max(lastLeft / 4, 0.2));
            if (!onPlatform && left < length) {
                onPlatform = true;
                const car = tracked(rides.list()[ride], design).cars.at(-1);
                if (car !== undefined) await shoot(car, `rolling_home_${design.replaceAll(" ", "_")}_backing_in`);
            }
            home = t.speed === 0 && Math.abs(left) < 0.05;
        }
        last = t;
        lastLeft = left;
    }
    log(`${design}: train ${length.toFixed(2)} m; on the way home ${way.join(", ")}`);
    log(
        `${design}: home ${seconds.toFixed(2)} s after topping out; slowed hardest ${hardest.toFixed(1)} m/s each second`,
        `${hardestAt.toFixed(2)} m out; over the station's ramp by up to ${overRamp.toFixed(2)} m/s`,
    );
    expect(fell, `${design}'s train topped out and fell back`);
    expect(home, `${design}'s train home and standing where it set off`);
    expect(overRamp < 0.05, `${design} eased in over its last metres, not ${overRamp.toFixed(2)} m/s over`);
    const car = tracked(rides.list()[ride], design).cars.at(-1);
    if (car !== undefined) await shoot(car, `rolling_home_${design.replaceAll(" ", "_")}_home`);
}
