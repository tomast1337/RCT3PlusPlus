// SPDX-License-Identifier: GPL-3.0-or-later
//
// Animated scenery heard by its own sounds: the camera goes to each placed ride event (a volcano, a T-rex, a
// shark, a rock slide...) of the game's Box Office, or of the park given with --park, waits a loop of its
// motion and logs the sounds it started, with a picture of it moving. Each should be heard by sounds its item
// names, and nothing heard once the camera is far from all of them.
//
//   ./nob script scripts/tests/scenery_sounds.ts -- --no-intro --audio --seed 1 [--park PARK]

export {};

if (!park.loaded()) await park.open("Campaigns/Base/BoxOffice.dat");
await park.ready();
await frames(10);
park.setWeather("sunny");
park.setTime(0.5);

// The ride events the game ships with a sound table, and sounds of theirs that the game's sound packs hold.
const kEvents: Record<string, string[]> = {
    SharkAttack: ["WhaleBlow1", "WhaleBlow2", "WhaleBlow3"],
    Trex: ["TRex1", "TRex2", "TRex3"],
    Volcano: ["LavaFlow", "RigExplode", "BoulderRumble", "TRex1", "TRex2", "TRex3"],
    OilDerrick: [
        "Boulder1",
        "Boulder2",
        "Boulder3",
        "Boulder4",
        "BoulderRumble",
        "MetalSqueakLong1",
        "MetalSqueakLong2",
        "RigExplode",
    ],
    RockSlide: [
        "Boulder1",
        "Boulder2",
        "Boulder3",
        "Boulder4",
        "BoulderRumble",
        "MetalSqueakLong1",
        "MetalSqueakLong2",
        "RigExplode",
    ],
    TempleBoulder: ["Boulder1", "Boulder2", "Boulder3", "Boulder4", "BoulderRumble", "StoneMove", "Eject", "Pendulum"],
    Canyon: [
        "Boulder1",
        "Boulder2",
        "Boulder3",
        "Boulder4",
        "BoulderRumble",
        "MetalSqueakLong1",
        "MetalSqueakLong2",
        "RigExplode",
    ],
};
const placed = map.objects().filter((o) => kEvents[o.symbol] !== undefined);
log("ride events placed", placed.length, placed.map((o) => o.symbol).join(" "));
expect(placed.length > 0, "the park has a ride event");

// What was started since `before`, by name.
const since = (before: Record<string, number>) => {
    const now = park.scenerySounds();
    return Object.fromEntries(
        Object.entries(now)
            .filter(([name, times]) => times > (before[name] ?? 0))
            .map(([name, times]) => [name, times - (before[name] ?? 0)]),
    );
};

// Far from them all first (past the hearing distance, about 30 tiles), then at each in turn; the longest motion
// runs about 16 s.
const size = map.size();
const corners = [
    { col: 1, row: 1 },
    { col: size.width - 2, row: 1 },
    { col: 1, row: size.height - 2 },
    { col: size.width - 2, row: size.height - 2 },
];
const away = (c: { col: number; row: number }) =>
    Math.min(...placed.map((o) => Math.hypot(o.col - c.col, o.row - c.row)));
const far = corners.reduce((best, c) => (away(c) > away(best) ? c : best));
if (away(far) > 40) {
    camera.look({ ...far, up: 2 }, { col: far.col + 4, row: far.row + 4, up: 10 });
    const before = park.scenerySounds();
    await frames(600);
    const heard = since(before);
    log("far from them all, at", far.col, far.row, ":", JSON.stringify(heard));
    expect(Object.keys(heard).length === 0, "nothing heard far from every ride event");
} else log("no corner far from every ride event: the far check left out");
for (const [i, o] of placed.entries()) {
    camera.look({ col: o.col, row: o.row, up: 2 }, { col: o.col + 6, row: o.row + 6, up: 12 });
    const before = park.scenerySounds();
    await frames(600);
    await screenshot(`scenery_sounds_${i}_${o.symbol}`);
    await frames(600);
    const heard = since(before);
    log(o.symbol, "at", o.col, o.row, "started", JSON.stringify(heard));
    expect(
        Object.keys(heard).some((name) => kEvents[o.symbol].includes(name)),
        `${o.symbol} heard by its own sounds`,
    );
}
