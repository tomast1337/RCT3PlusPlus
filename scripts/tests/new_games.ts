// SPDX-License-Identifier: GPL-3.0-or-later
//
// The front screen's ways into a game, clicked as a player would: the tutorial list of each game shows every
// tutorial with its picture, a new sandbox opens on the blank landscape with the day's mode to choose, the
// coaster designer opens its park of coasters, and the building designer opens the same park as a sandbox where
// every ride is offered. Leaving each goes back to the front screen. Custom scenarios
// and careers have their own scripts (custom_scenario, career_scenario).
//
//   ./nob script scripts/tests/new_games.ts -- --no-audio

export {};

/** Clicks a front screen button once it has flown in and stopped; buttons come in from off the screen. */
async function click_front(path: string): Promise<void> {
    let last = { left: -1, top: -1 };
    await until(
        () => {
            const at = ui.find(path);
            const settled =
                at !== undefined &&
                at.top >= 0 &&
                at.left >= 0 &&
                Math.abs(at.top - last.top) < 1e-4 &&
                Math.abs(at.left - last.left) < 1e-4;
            last = { left: at?.left ?? -1, top: at?.top ?? -1 };
            return settled;
        },
        3000,
        path,
    );
    await ui.click(path);
}

/** Leaves the park open, answering yes, and goes back to the front screen's first menu. */
async function leave(): Promise<void> {
    await click_tool("Leave");
    await until(() => ui.find("leave_tutorial") !== undefined, 120, "the question");
    await ui.click("leave_tutorial/content/GUI2MiniDialog_Confirm");
    await until(() => ui.find("front") !== undefined, 600, "the front screen");
    await frames(120);
    // It comes back on the menu the game was started from; the back button shows until the first menu.
    for (let step = 0; step < 3 && ui.find("front/back") !== undefined; ++step) {
        await click_front("front/back");
        await frames(60);
    }
}

await until(() => ui.find("front") !== undefined, 1200, "the front screen");
await click_front("front/FrontScreen_MainMenu/FrontScreen_Icon_Play");
await frames(60);
await screenshot("play_menu");

// 1. Each game's tutorials: one picture each, the game's text naming as many as the list shows.
await click_front("front/FrontScreen_PlayMenu/FrontScreen_Icon_Tutorial");
const packs: [string, string][] = [
    ["FrontScreen_Icon_RCT3", "Tutorial"],
    ["FrontScreen_Icon_AOP0", "Tutorial_AOP0_"],
    ["FrontScreen_Icon_AOP1", "Tutorial_AOP1_"],
];
for (const [icon, start] of packs) {
    await click_front(`front/FrontScreen_SelectTutorial/${icon}`);
    await until(() => (ui.children("tutorials")?.length ?? 0) > 1, 300, `the tutorials of ${icon}`);
    await frames(60);
    const pictures = must(ui.children("tutorials"), "the tutorial list").filter((name) => name !== "start");
    let named = 0;
    while (ui.text(`${start}List_Name${named + 1}`)) named++;
    // The original game's last one, its extras, is left out once the second expansion is in.
    expect(
        pictures.length === named || (start === "Tutorial" && pictures.length === named - 1),
        `${pictures.length} tutorials of ${named} named for ${icon}`,
    );
    for (const picture of pictures)
        expect(ui.find(`tutorials/${picture}`)?.disabled === undefined, `the park of ${picture} found`);
    await screenshot(`tutorials_${icon.replace("FrontScreen_Icon_", "").toLowerCase()}`);
}
await click_front("front/back");

// 2. A new sandbox: the blank landscape, where the player picks how the day goes.
await click_front("front/FrontScreen_PlayMenu/FrontScreen_Icon_Sandbox");
await frames(60);
await screenshot("sandbox_menu");
await click_front("front/FrontScreen_SandboxMenu/FrontScreen_Icon_NewScenario");
await park.ready();
await until(() => ui.find("tools/Files") !== undefined, 300, "the tool row");
await until(() => ui.find("bar/day_mode") !== undefined, 60, "a day mode button in a new sandbox");
await screenshot("new_sandbox");
await leave();

// 3. The coaster designer, from the tools.
await click_front("front/FrontScreen_MainMenu/FrontScreen_Icon_Designers");
await frames(180); // Their names show once the buttons have arrived
await screenshot("tools_menu");
await click_front("front/FrontScreen_ToolMenu/FrontScreen_Icon_CoasterEditor");
await park.ready();
await until(() => ui.find("tools/Files") !== undefined, 300, "the tool row");
await screenshot("coaster_designer");
await leave();

// 4. The building designer: the designers' park again, but a sandbox where more than coasters is offered.
await click_front("front/FrontScreen_MainMenu/FrontScreen_Icon_Designers");
await frames(180);
await click_front("front/FrontScreen_ToolMenu/FrontScreen_Icon_BuildingDesigner");
await park.ready();
await until(
    () => ui.find("tools/Files") !== undefined && build.flatRides() !== undefined,
    1200,
    "the tool row and build lists",
);
await until(() => ui.find("bar/day_mode") !== undefined, 60, "a day mode button in the building designer");
const flat = build.flatRides()!.find((r) => build.offers(r.symbol) !== undefined);
expect(flat !== undefined && build.offers(flat.symbol) === true, `a flat ride offered (${flat?.symbol})`);
await screenshot("building_designer");
await leave();
