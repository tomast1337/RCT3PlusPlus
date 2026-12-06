// SPDX-License-Identifier: GPL-3.0-or-later
//
// The park's displays on their schedule: before their start time none plays; at it, every display due then
// starts together, each on its own clock; guests near the shots stop to watch, a party at a time; when a display ends
// its watchers walk on thinking of what they saw most of. A display does not start again the same day, and does the
// next. A park saved during a show goes on with it, and guests it saved watching one watch on, or walk on let down
// when it no longer plays. Give it a park the game saved with displays (one with several set for one hour shows them together):
//
//   ./nob script scripts/tests/show_schedule.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await frames(10);
const shows = park.displays();
log(
    "displays",
    shows.map(
        (d) =>
            `${d.name} (${d.kind}) at ${d.start} min, ${d.length.toFixed(1)} s${d.playing ? `, saved playing at ${d.seconds.toFixed(1)} s` : ""}${d.played ? ", played today" : ""}`,
    ),
);
must(shows[0], "a display in the park");
// A park saved during its displays goes on with them, the lasers still shining that were then.
const resumed = shows.filter((d) => d.playing);
log(
    "resumed",
    resumed.length,
    "shining",
    resumed.map((d) => d.shining),
);
expect(
    resumed.length === 0 || resumed.some((d) => d.shining > 0),
    "a display loaded part way through goes on with its lasers",
);
// Guests the park saved watching a display stand on watching it; when it is not playing they walk on let down a
// few seconds later.
const watching = () =>
    people.list().filter((p) => !p.staff && "state" in p && (p as WalkedPerson).lingering === "sight").length;
const kBad = [37, 186, 188]; // Boring fireworks, lasers bad, water show bad, as guests' windows number them
const letDown = () => people.list().filter((p) => !p.staff && p.thoughts.some((t) => kBad.includes(t))).length;
const savedWatching = watching();
log("saved watching", savedWatching);
if (savedWatching > 0 && resumed.length === 0) {
    const thoughtBefore = letDown();
    await park.advance(12);
    log("watching then", watching(), "let down", thoughtBefore, "then", letDown());
    expect(watching() < savedWatching && letDown() > thoughtBefore, "saved watchers of no show walk on let down");
}

const month = Math.floor(park.date() / 360) % 8; // Eight months a year
const runs = (d: (typeof shows)[number]) => ((d.months >> month) & 1) !== 0;
must(shows.find(runs), "a display that runs this month");

// The park kept at night, so the clock comes round to the evening displays; past midnight, so none has played
// today yet.
park.setDayMode("night");
park.stopDisplay();
park.setTime(1 / 24);
await park.advance(1);
const unplayed = () => park.displays().every((d) => d.start < 60 + 5 || !d.played);
expect(
    park.displays().every((d) => !d.playing),
    "none before its time",
);
expect(unplayed(), "a new day lets them play again");
const before = watching();

await park.advanceUntil(() => park.displays().some((d) => d.playing), 600, "the first display starting");
const startedAt = park.dayClock().time;
await park.advance(1);
const playing = park.displays().filter((d) => d.playing);
// The first the night comes to; an always-night park's evening starts at 22:00, so earlier ones wait for it.
const first = must(playing[0], "the display started");
const together = shows.filter((d) => runs(d) && d.start === first.start).length;
log("first start", first.start, "min, displays starting then", together);
log(
    "playing together",
    playing.length,
    playing.map((d) => `${d.name} ${d.seconds.toFixed(1)} s`),
);
expect(playing.length === together, "every display due at that time starts together");
expect(
    park.displays().every((d) => !d.playing || d.played),
    "a display playing has played today",
);

const index = park.displays().findIndex((d) => d.playing);
const centre = must(park.displays()[index].centre, "the middle of its launchers");
camera.look({ ...centre, up: 4 }, { col: centre.col + 10, row: centre.row + 10, up: 14 });
await park.advance(8);
await frames(60);
const during = watching();
log("watching", before, "then", during);
expect(during > before, "guests stop to watch");
// A watcher seen from just behind, by the guest camera (started by its cheat name), facing the show.
const watcher = must(
    people.list().find((p) => !p.staff && "state" in p && (p as WalkedPerson).lingering === "sight"),
    "a watcher",
).index;
people.rename(watcher, must(ui.text("CheatPeepName_PeepCam"), "the guest camera's cheat name"));
await until(() => camera.riding()?.eye !== undefined, 60, "the view from the watcher");
await ui.click("ride_camera/RidecamGUI_Type");
await frames(2);
pointer.move(0.5, 0.5);
pointer.wheel(-1);
await frames(60 * 2);
await screenshot("schedule_watching");
await ui.click("ride_camera/RidecamGUI_Exit");
await frames(5);

// The shortest of them ends first; its watchers walk on thinking of what they saw most of.
const shortest = park
    .displays()
    .reduce((best, d, i, all) => (d.playing && (best < 0 || d.length < all[best].length) ? i : best), -1);
await park.advanceUntil(
    () => !park.displays()[shortest].playing,
    park.displays()[shortest].length + 60,
    "the shortest display ending",
);
await park.advance(2);
const kGood = [36, 185, 187]; // Great fireworks, lasers good, water show good, as guests' windows number them
const thought = people.list().filter((p) => !p.staff && p.thoughts.some((t) => kGood.includes(t))).length;
log("watching after", watching(), "good thoughts", thought);
expect(thought > 0, "watchers think well of the show");

// Not again the same day, still within its start window: the time it started, which the night keeps.
park.setTime(startedAt);
await park.advance(2);
expect(!park.displays()[shortest].playing && park.displays()[shortest].played, "a display plays once a day");
// The next day it does again.
park.setTime(1 / 24);
await park.advance(1);
expect(unplayed(), "the next day lets them play again");
await park.advanceUntil(() => park.displays()[shortest].playing, 600, "the display starting the next day");
quit();
