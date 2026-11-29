// SPDX-License-Identifier: GPL-3.0-or-later
//
// The looks of a ride's fence and doors in the game's Vanilla Hills, picked from the round panel its window's fence,
// entrance and exit buttons open beside the window, the button held down: a fence picked and painted shows at once,
// the levelling tabs light one at a time and stay as they were for the doors, the fence button pressed again puts the
// panel away, the button beside it takes the fence away, and a door's look picked gives the ride's doors of that kind
// the new look, its placing going on in it.
//
//   ./nob script scripts/tests/ride_looks.ts -- --no-audio

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await park.ready();
await until(() => build.flatRides() !== undefined, 1200, "the build lists");
await ui.click("bar/Top_Pause");

const ride = must(
    rides
        .list()
        .find(
            (r) =>
                !r.demolished &&
                r.flat &&
                r.entrance !== null &&
                r.exit !== null &&
                r.fence !== "" &&
                r.entranceItem !== "",
        ),
    "a flat ride with a fence and both doors",
).index;
const now = () => rides.list()[ride];
log("ride", now().name, "fence", now().fence, now().fenceColours, "doors", now().entranceItem, now().exitItem);

/** The looks on the panel's strip, and the one held down. */
const looks = () => must(ui.children("placing/body"), "the looks on the panel").filter((n) => !n.endsWith("_label"));
const held = () => looks().filter((n) => ui.find(`placing/body/${n}`)?.on === true);

/** Opens the ride's window and presses its button `button`, which opens the panel. */
async function open(button: string) {
    rides.show(ride);
    await until(() => ui.find(`info/body/${button}`) !== undefined, 120, "the ride's window");
    // Laid out once it has been drawn.
    await until(() => (ui.find(`info/body/${button}`)?.right ?? 0) > 0, 60, `the ${button} button laid out`);
    await ui.click(`info/body/${button}`);
    await until(() => (ui.children("placing/body")?.length ?? 0) > 1, 120, `the looks of ${button}`);
    await frames(5);
}

/** Presses a look other than the one held and waits for `has` to change. */
async function pickOther(what: string, has: () => string): Promise<string> {
    const before = has();
    expect(held().length === 1, `one ${what} held down: ${JSON.stringify(held())} of ${looks().length}`);
    const other = must(
        looks().find((n) => ui.find(`placing/body/${n}`)?.on !== true),
        `another ${what}`,
    );
    await ui.click(`placing/body/${other}`);
    await until(() => has() !== before, 120, `the ${what} changed from ${before}`);
    log(what, before, "to", has());
    await until(() => ui.find(`placing/body/${other}`)?.on === true, 60, `the ${what} picked held down`);
    return has();
}

// 1. The fence: the panel beside the window, the ride's fence held down among those offered.
rides.show(ride);
await until(() => ui.find("info/body/Attraction_General_PickFence") !== undefined, 120, "the ride's window");
await screenshot("window");
await open("Attraction_General_PickFence");
await screenshot("fence");
expect(ui.children("info") !== undefined, "the window kept open beside the panel");
expect(ui.find("info/body/Attraction_General_PickFence")?.on === true, "the fence button held down");
expect(
    JSON.stringify(
        ui.children("placing")!.filter((n) => !["body", "title", "view_text", "close", "hide"].includes(n)),
    ) ===
        JSON.stringify(["Guest_Rides", "Attraction_Colour", "TerrainFlattener_SmoothOff", "TerrainFlattener_SharpOff"]),
    "the ride, paint and levelling tabs in turn",
);
log("fence looks", looks().length, "tabs", JSON.stringify(ui.children("placing")));
expect(looks().length > 5, "the park's fences offered");
// 2. Its paint: a colour from the palette repaints it at once.
const door = now().entrance!;
const coloursBefore = now().fenceColours;
await ui.click("placing/Attraction_Colour");
await until(() => ui.find("placing/palette") !== undefined, 60, "the palette");
await screenshot("fence_palette");
const colour = coloursBefore[0] === 5 ? 6 : 5;
await ui.click(`placing/palette/Flexicolour_${colour}`);
await until(() => now().fenceColours.includes(colour), 60, `the fence painted ${colour}, not ${now().fenceColours}`);
log("fence", now().fence, "colours", now().fenceColours);
camera.look({ col: door.col + 0.5, row: door.row + 0.5 }, { col: door.col + 5.5, row: door.row + 7.5, up: 5 });
await frames(10);
await screenshot("fence_painted");

// Another fence, in the colours the ride's had.
const painted = now().fenceColours;
const fence = await pickOther("fence", () => now().fence);
expect(
    JSON.stringify(now().fenceColours) === JSON.stringify(painted),
    `the fence keeps the ride's colours ${painted}, not ${now().fenceColours}`,
);
expect(
    map
        .objects()
        .some(
            (o) =>
                o.symbol.toLowerCase() === fence.toLowerCase() &&
                Math.abs(o.col - door.col) <= 1 &&
                Math.abs(o.row - door.row) <= 1,
        ),
    `${fence} panels beside the entrance`,
);
await frames(10);
await screenshot("fence_picked");

// 3. The levelling tabs: at most one lit.
await ui.click("placing/TerrainFlattener_SmoothOff");
await until(() => ui.find("placing/TerrainFlattener_SmoothOn") !== undefined, 60, "smooth levelling lit");
await ui.click("placing/TerrainFlattener_SharpOff");
await until(
    () =>
        ui.find("placing/TerrainFlattener_SharpOn") !== undefined &&
        ui.find("placing/TerrainFlattener_SmoothOff") !== undefined,
    60,
    "sharp levelling lit in its place",
);
await screenshot("fence_levelling");

// 4. The tabs on the ring, in order; the fence button pressed again puts the panel away.
const tabs = must(ui.children("placing"), "the panel's tabs").filter(
    (n) => !["body", "title", "view_text", "close", "hide"].includes(n),
);
expect(
    JSON.stringify(tabs) === JSON.stringify(["Guest_Rides", "TerrainFlattener_SmoothOff", "TerrainFlattener_SharpOn"]),
    `the ride, then the levelling tabs on a fence that takes no paint, not ${JSON.stringify(tabs)}`,
);
await ui.click("info/body/Attraction_General_PickFence");
await until(() => (ui.children("placing/body")?.length ?? 0) === 0, 60, "the panel put away");
expect(ui.find("info/body/Attraction_General_PickFence")?.on !== true, "the fence button let go");

// The button beside it takes the fence away.
await ui.click("info/body/Attraction_General_NoFence");
await until(() => now().fence === "", 60, `the fence taken away, not ${now().fence}`);
await frames(5);
await screenshot("no_fence");

// 5. The entrance: its looks shown while it is placed, the levelling kept from the fence's panel.
await open("Attraction_General_Entrance");
expect(build.placing()?.step === "entrance", `placing the entrance, not ${build.placing()?.step}`);
expect(build.placing()?.flatten === "sharp", `the levelling kept, not ${build.placing()?.flatten}`);
await screenshot("entrance");
// Every set the park's themes hold: the plain one and two of each of four themes.
expect(looks().length === 9, `nine entrances offered, not ${looks().length}: ${JSON.stringify(looks())}`);
expect(ui.find("info/body/Attraction_General_Entrance")?.on === true, "the entrance button held down");
const entrance = await pickOther("entrance", () => now().entranceItem);
await frames(5);
await screenshot("entrance_picked");
keys.press("Escape");
await frames(5);

// 6. The exit, the same way.
await open("Attraction_General_Exit");
expect(build.placing()?.step === "exit", `placing the exit, not ${build.placing()?.step}`);
await screenshot("exit");
expect(looks().length === 9, `nine exits offered, not ${looks().length}: ${JSON.stringify(looks())}`);
const exit = await pickOther("exit", () => now().exitItem);
await frames(5);
await screenshot("exit_picked");
keys.press("Escape");
await frames(5);
log("now fence", now().fence, now().fenceColours, "doors", entrance, exit);
expect(now().entranceItem === entrance && now().exitItem === exit, "both doors in their new looks");
quit(0);
