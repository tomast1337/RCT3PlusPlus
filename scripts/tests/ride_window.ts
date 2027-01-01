// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ride window's pages on real rides: a coaster, a flat ride and a stall of a campaign park run a while, each
// page opened, its lines logged and checked against the running park, and a screenshot of each. The stall is one the
// park runs, and has sold to guests by the end.
//
//   ./nob script scripts/tests/ride_window.ts -- --no-audio

export {};

/** Every label and value shown on the open page, as "label = value" lines. */
function page_lines(): string[] {
    const out: string[] = [];
    for (const name of ui.children("info/body") ?? []) {
        if (!name.endsWith("_label")) continue;
        const key = name.slice(0, -"_label".length);
        const label = ui.find(`info/body/${name}`)?.text ?? "";
        const value = ui.find(`info/body/${key}_value`)?.text;
        out.push(value === undefined ? `${key}: ${label}` : `${key}: ${label} = ${value}`);
    }
    return out;
}

/** The value shown beside the line of `key`. */
function value(key: string): string {
    return must(ui.find(`info/body/${key}_value`)?.text, `the ${key} line`);
}

await park.open("Campaigns/Base/Gunslinger.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
// Run a while so the rides take riders.
await ui.click("bar/Top_SuperFastForward");
await frames(1800);
// Paused, so the pages and the park agree while they are read.
await ui.click("bar/Top_Pause");

const list = rides.list();
const coaster = must(
    list.find((r) => r.kind === "tracked" && !r.demolished && (r.customers ?? 0) > 0),
    "a coaster that took riders",
);
const flat = must(
    list.find((r) => r.kind === "flat" && !r.demolished),
    "a flat ride",
);
// A stall the park runs: one joined to the path in front of it, which has sold to guests by now. Guests come in
// fed and get hungry only over hours, so the food stalls may not have sold yet; a drink or souvenir stall will.
const stall = must(
    stalls.list().find((s) => !s.demolished && s.joined && s.customers > 0),
    "a stall on the paths that has sold",
);
log(`stalls joined: ${stalls.list().filter((s) => s.joined).length} of ${stalls.list().length}`);
// A facility, which the park runs with no trains or goes: measured as it takes customers, as a stall is.
const facility = must(
    list.find((r) => r.kind === "facility" && !r.demolished && r.joined),
    "a facility on the paths",
);

/** The open page's picture buttons all sit on its strip, none under the ring's tabs. */
function buttons_fit(what: string): void {
    const body = must(ui.tree("info/body"), `${what}'s page`);
    const tabs = (ui.tree("info")?.children ?? []).filter(
        (t) => /^(Attraction|Guest|Stall)_/.test(t.name) && !t.hidden,
    );
    const buttons = (body.children ?? []).filter((b) => b.kind === "button" && !b.hidden);
    for (const b of buttons) {
        const [l, t, r, bottom] = b.rect;
        expect(
            l >= body.rect[0] && r <= body.rect[2],
            `${what}'s ${b.name} [${b.rect}] inside its page [${body.rect}]`,
        );
        const under = tabs.find((tab) => l < tab.rect[2] && r > tab.rect[0] && t < tab.rect[3] && bottom > tab.rect[1]);
        expect(under === undefined, `${what}'s ${b.name} clear of the ${under?.name} tab`);
    }
    log(`${what}: ${buttons.length} buttons fit`);
}

async function every_tab(what: string): Promise<void> {
    // The window opens on its general page, with its row of picture buttons.
    await frames(10);
    buttons_fit(what);
    for (const tab of ui.children("info") ?? []) {
        if (!tab.startsWith("Attraction_") && !tab.startsWith("Guest_") && !tab.startsWith("Stall_")) continue;
        if (tab === "Attraction_Construction" || tab.startsWith("Attraction_General")) continue;
        await ui.click(`info/${tab}`);
        await frames(10);
        log(`${what} ${tab}:\n  ${page_lines().join("\n  ")}`);
        await screenshot(`${what}_${tab}`);
    }
}

/** The digits of `text` as a number: hundredths of a sum of money, or a count. */
function digits(text: string): number {
    return Number(text.replace(/[^0-9-]/g, ""));
}

// The texts the pages are worded with, as the game has them.
const per_hour = must(ui.text("AttractionNumberArea_PerHour"), "the per hour text");
expect(per_hour.includes("#"), `an amount mark in "${per_hour}"`);
const hourly = per_hour.replace("#", "").trim();
const ages = ["ZeroYearsAgo", "OneYearAgo", "ManyYearsAgo"].map((k) => must(ui.text(k), k));
expect(
    ages.every((a) => a !== ""),
    "the age texts",
);

rides.show(coaster.index);
await until(() => ui.find("info") !== undefined, 120, "the coaster's window");
await every_tab("coaster");

// Vehicles: beside the track's pots, the button that paints all of the track in their colours.
await ui.click("info/Attraction_Vehicles");
await frames(10);
const paint_all = "info/body/AttractionVehicleDialogHelpPaintAll";
expect(ui.find(paint_all) !== undefined, "the paint all button beside the track's pots");
await ui.click(paint_all);
await frames(10);
await screenshot("coaster_vehicles_painted_all");

// Finances: the projections an hour while it runs, and the total it took (the scenario starts at none).
const run = rides.list()[coaster.index];
const customers = must(run.customers, "the coaster's customers");
expect(customers > 0, "the coaster to have had riders");
await ui.click("info/Attraction_Finances");
await frames(10);
for (const key of ["Income", "RunningCost", "Profit"])
    expect(value(`AttractionFinancesDialogLabel_${key}`).includes(hourly), `${key} an hour`);
// No line for the cost of an inspection, as the game shows none: the mechanics' wages pay for it.
expect(ui.find("info/body/AttractionFinancesDialogLabel_CostPerInspection_label") === undefined, "no inspection line");
const total = digits(value("AttractionFinancesDialogLabel_TotalProfit"));
const taken = rides.list()[coaster.index];
expect(
    total === must(taken.customers, "customers") * must(taken.price, "price"),
    `total profit ${total} from ${taken.customers} riders at ${taken.price}`,
);
// Customers: riders an hour, the total, its age and the guests whose favourite it is.
await ui.click("info/Attraction_Customers");
await frames(10);
expect(value("AttractionCustomersDialogLabel_Customers").includes(hourly), "customers an hour");
expect(
    digits(value("AttractionCustomersDialogLabel_TotalCustomers")) === rides.list()[coaster.index].customers,
    "the total customers",
);
const age = value("AttractionCustomersDialogLabel_AgeYears");
expect(
    ages.some((a) => (a.includes("#") ? age.includes(a.replace("#", "").trim()) : age === a)),
    `an age, not "${age}"`,
);
// The guests whose favourite it is, in the game's words for a count of guests.
expect(/^[0-9]+ \S/.test(value("AttractionCustomersDialogLabel_FavouriteRide")), "a count of favourites in words");
await screenshot("coaster_customers_checked");
// Running, the details and finances pages follow the park without being opened again: the projected income moves
// with the hour however the ride fares (it may break down and take no one).
await ui.click("info/Attraction_Finances");
await frames(10);
const income_before = value("AttractionFinancesDialogLabel_Income");
await ui.click("bar/Top_Pause"); // Running again, still super fast
await until(
    () => value("AttractionFinancesDialogLabel_Income") !== income_before,
    3600,
    "the projected income to follow the park",
);
await ui.click("info/Guest_Rides");
await frames(10);
await ui.click("bar/Top_Pause");
await frames(70); // A page follows the park a second behind
const now = rides.list()[coaster.index];
const status = must(ui.find("info/body/status_label")?.text, "the coaster's status line");
log(`coaster status: ${status} (open ${now.open}, broken ${now.broken}, riders ${now.riders}, queue ${now.queue})`);
const counted = now.open && !now.broken && ((now.riders ?? 0) > 0 || (now.queue ?? 0) > 0);
expect(status.includes(",") === counted, `how many ride or queue only while it runs, not "${status}"`);
await ui.click("bar/Top_Pause");
// Tested, its lap is measured again: the test results and the ratings they earn.
await ui.click("info/Attraction_TestResults");
await frames(10);
const tested_before = page_lines().join("\n  ");
// A broken down coaster runs no test, and this park's mechanics are slow to come: mended at once.
debug.use("reset_rides");
expect(rides.setState(coaster.index, "testing") == null, "the coaster tested");
// A whole lap of its first train: tested, it runs on through the station, so a lap ends where its front comes round
// to the start of the track again. The first may have begun before the test.
let front = 0;
let laps = 0;
const came_round = () => {
    const now = must(rides.list()[coaster.index].trainsAt?.[0], "the coaster's first train").front;
    if (now < front) ++laps;
    front = now;
    return laps >= 2;
};
await until(came_round, 7200, "a whole test lap");
await frames(10);
await ui.click("bar/Top_Pause");
await frames(10);
log(`coaster tested, before:\n  ${tested_before}\nafter:\n  ${page_lines().join("\n  ")}`);
expect(
    ui.find("info/body/AttractionResultsDialogLabel_Excitement_value") !== undefined,
    "its excitement after the test",
);
await screenshot("coaster_tested");
// The speed, force and drop results, each picked from the list of sections.
for (const section of [1, 2, 3]) {
    await ui.click("info/body/sections");
    await until(() => ui.find("sections.menu") !== undefined, 60, "the list of results");
    keys.press("Home");
    for (let k = 0; k < section; ++k) keys.press("Down");
    keys.press("Enter");
    await frames(10);
    log(`coaster tested, section ${section}:\n  ${page_lines().join("\n  ")}`);
    await screenshot(`coaster_tested_${section}`);
}
expect(rides.setState(coaster.index, "open") == null, "the coaster open again");
rides.show(flat.index);
await frames(10);
await every_tab("flat");
// A flat ride's and a stall's riders an hour, measured as the park takes them.
await ui.click("info/Attraction_Customers");
await frames(10);
expect(value("AttractionCustomersDialogLabel_Customers").includes(hourly), "the flat ride's customers an hour");
// Its queue's wait, told by what it takes before its goes are measured.
expect(value("AttractionCustomersDialogLabel_QueueTime") !== "?", "the flat ride's queue time");
rides.show(facility.index);
await frames(10);
await ui.click("info/Attraction_Customers");
await frames(10);
log(`facility Attraction_Customers:\n  ${page_lines().join("\n  ")}`);
expect(value("AttractionCustomersDialogLabel_Customers").includes(hourly), "the facility's customers an hour");
await ui.click("info/Attraction_Finances");
await frames(10);
log(`facility Attraction_Finances:\n  ${page_lines().join("\n  ")}`);
expect(value("AttractionFinancesDialogLabel_Income").includes(hourly), "the facility's income an hour");
await screenshot("facility_Attraction_Finances");
stalls.show(stall.index);
await frames(10);
await every_tab("stall");
// A stall's takings an hour and its customers, measured as the park takes them: none where the park does not run it.
await ui.click("info/Attraction_Finances");
await frames(10);
for (const key of ["Income", "Profit"])
    expect(value(`AttractionFinancesDialogLabel_${key}`).includes(hourly), `the stall's ${key} an hour`);
await ui.click("info/Attraction_Customers");
await frames(10);
expect(value("AttractionCustomersDialogLabel_Customers").includes(hourly), "the stall's customers an hour");
const sold = stalls.list()[stall.index];
log(`stall ${stall.name}: ${sold.joined ? sold.customers : "not joined"} customers`);
expect(sold.joined && sold.customers > 0, "the stall to have sold to guests");
await screenshot("stall_sold");
quit(0);
