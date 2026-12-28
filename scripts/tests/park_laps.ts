// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every tracked ride of a saved park that is rated from a measured lap, closed and tested again, all at once: its
// lap time, length and runs between stations, written as one row of park_laps.json in the report, to set beside
// the test results the park was saved with (ride-tests lists those, by the same ride index).
//
//   ./nob script scripts/tests/park_laps.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

/** Park seconds a test may run before it counts as unfinished. */
const kTestSeconds = 600;
/** Park seconds a closed ride is given to bring its trains in before its test. */
const kEmptySeconds = 120;

interface Row {
    index: RideIndex;
    name: string;
    symbol: string;
    trains: number;
    test: string; // "finished", "unfinished", or why it did not run
    lapTime: number;
    length: number; // Of the course
    where?: string; // Of a test unfinished: its trains
    legs: { time: number; length: number; exit: boolean; entrance: boolean }[];
}

await until(() => park.loaded(), 1200, "the park");
await frames(2);
// All tested at once, each closed first and its trains brought in.
const rows: Row[] = [];
const watched: { row: Row; before: number | undefined; most: number }[] = [];
const info = (i: number) => tracked(rides.list()[i], "the ride");
for (const r of rides.list()) {
    if (r.kind !== "tracked" || r.demolished || !r.measured || !r.tested || !r.joined) continue;
    const row: Row = {
        index: r.index,
        name: r.name,
        symbol: r.symbol,
        trains: r.trains,
        test: "",
        lapTime: 0,
        length: 0,
        legs: [],
    };
    rows.push(row);
    rides.setState(r.index, "closed");
}
await park
    .advanceUntil(() => {
        const all = rides.list();
        return rows.every((row) =>
            (tracked(all[row.index], "the ride").trainsAt ?? []).every((t) => t.station !== null && t.riders === 0),
        );
    }, kEmptySeconds)
    .catch(() => undefined);
for (const row of rows) {
    const before = info(row.index).lapTime;
    const refused = rides.setState(row.index, "testing");
    row.test = refused ?? "unfinished";
    if (refused == null) watched.push({ row, before, most: 0 });
}
// A lap the same as the one measured before the test is told by its samples: counted up on the way, begun again
// once back at the first station.
for (let t = 0; t < kTestSeconds && watched.some((w) => w.row.test === "unfinished"); ++t) {
    await park.advance(1);
    const all = rides.list();
    for (const w of watched) {
        if (w.row.test !== "unfinished") continue;
        const now = tracked(all[w.row.index], "the ride");
        const samples = now.lapSamples ?? 0;
        const home = now.trainsAt?.[0]?.station === 0 && samples < w.most;
        w.most = Math.max(w.most, samples);
        if (now.lapTime !== undefined && now.lapTime > 0 && (now.lapTime !== w.before || home)) {
            w.row.test = "finished";
            w.row.lapTime = now.lapTime;
            w.row.length = now.trackLength ?? 0;
            w.row.legs = now.lapLegs ?? [];
            rides.setState(w.row.index, "closed");
            log("LAP", JSON.stringify(w.row));
        }
    }
}
for (const w of watched.filter((w) => w.row.test === "unfinished")) {
    const now = info(w.row.index);
    w.row.where = (now.trainsAt ?? [])
        .map((t) => `${t.front.toFixed(1)} m ${t.speed.toFixed(2)} m/s ${t.station ?? "-"} ${t.held ?? "-"}`)
        .join("; ");
}
report("park_laps.json", JSON.stringify(rows, null, 1));
