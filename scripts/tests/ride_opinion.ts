// SPDX-License-Identifier: GPL-3.0-or-later
//
// What guests think of rides: a campaign park whose rides start with no popularity and no satisfaction runs a
// while, and a coaster that took riders shows both above none on its customers page.
//
//   ./nob script scripts/tests/ride_opinion.ts -- --no-audio

export {};

/** The value shown beside the line of `key`, if the open page has it. */
function value(key: string): string | undefined {
    return ui.find(`info/body/${key}_value`)?.text;
}

/** The whole percent in `text`. */
function percent(text: string | undefined): number {
    return Number(must(text, "a percent").replace(/[^0-9]/g, ""));
}

await park.open("Campaigns/Base/Gunslinger.dat");
await until(() => ui.find("tools/Paths/Obj_Paths") !== undefined, 1200, "the park");
await ui.click("bar/Top_SuperFastForward");
await frames(2400);
await ui.click("bar/Top_Pause");
const coaster = must(
    rides.list().find((r) => r.kind === "tracked" && !r.demolished && (r.customers ?? 0) > 0),
    "a coaster that took riders",
);
rides.show(coaster.index);
await until(() => ui.find("info") !== undefined, 120, "the coaster's window");
await ui.click("info/Attraction_Customers");
await frames(70); // The ride's figures reach its window a little behind the park
const popularity = percent(value("AttractionCustomersDialogLabel_Popularity"));
const satisfaction = percent(value("AttractionCustomersDialogLabel_Satisfaction"));
log(`${coaster.name}: ${coaster.customers} riders, popularity ${popularity}%, satisfaction ${satisfaction}%`);
expect(popularity > 0 && popularity <= 100, `the coaster's popularity, not ${popularity}`);
expect(satisfaction > 0 && satisfaction <= 100, `the coaster's satisfaction, not ${satisfaction}`);
await screenshot("coaster_customers");

quit(0);
