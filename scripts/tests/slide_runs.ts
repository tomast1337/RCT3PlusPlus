// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pool slides of a saved park running as saved, open, then each tested: every car's speed and swing up its trough's
// wall (or its part's swing, a car with no trough) by where it is along the track, each quarter second (SAMPLE
// lines: front, speed, swing), and each slide's tested lap time (LAP lines), to set beside the test results the park
// was saved with (ride-tests lists those, by the same ride index). Set the samples beside a run of the same park in
// the original game.
//
//   ./nob script scripts/tests/slide_runs.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

/** Park seconds the slides are watched running as saved. */
const kWatchSeconds = 90;
/** Park seconds a test may run before it counts as unfinished. */
const kTestSeconds = 300;

const kSlides = /^(BodySlide|RingSlide|ProSlide|MasterBlaster|Dingy)/;

await until(() => park.loaded(), 1200, "the park");
await frames(2);
const slides = rides
    .list()
    .flatMap((r) => (r.kind === "tracked" && !r.demolished && kSlides.test(r.symbol) ? [r.index] : []));
expect(slides.length > 0, "a pool slide in the park");
const info = (i: number) => tracked(rides.list()[i], "the slide");

for (let t = 0; t < kWatchSeconds * 4; ++t) {
    await park.advance(0.25);
    for (const s of slides)
        for (const [k, c] of (info(s).trainsAt ?? []).entries())
            if (c.speed > 0 && c.station === null)
                log(
                    "SAMPLE",
                    info(s).name,
                    k,
                    c.front.toFixed(2),
                    c.speed.toFixed(2),
                    (c.lean ?? c.swings[0] ?? 0).toFixed(3),
                );
}

// Each tested on its own, its lap set beside the saved one.
for (const s of slides) {
    rides.setState(s, "closed");
    await park.advance(30);
    const refused = rides.setState(s, "testing");
    // A run is done when the lap measured so far is begun again: the lap time is then the test's.
    let lap = 0;
    let measured = 0;
    for (let t = 0; t < kTestSeconds && refused == null; ++t) {
        await park.advance(1);
        const samples = info(s).lapSamples ?? 0;
        if (samples < measured) {
            lap = info(s).lapTime ?? 0;
            break;
        }
        measured = samples;
    }
    log("LAP", s, info(s).name, info(s).symbol, lap.toFixed(2), refused ?? "");
}
