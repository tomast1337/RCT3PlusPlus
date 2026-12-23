// SPDX-License-Identifier: GPL-3.0-or-later
//
// The graphics options that change how the park looks, each pictured off and on from the same view: the imposter
// distance on walls and fences a way off, environment-mapped flowing water on a water ride, lasers stopped by the
// ground and scenery, particles reflected in a lake, and simple terrain textures on a campaign park's ground. A part
// the park has nothing for is left out with a word. Give it a park the game saved with walls, a water ride and a
// laser display:
//
//   ./nob script scripts/tests/graphics_options.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

await until(() => park.loaded(), 1200, "the park");
await frames(10);
park.setWeather("sunny");
park.setTime(0.5);

// The same view with `name` set to each of `values`, a picture for each.
const pictured = async (name: string, values: number[], picture: string) => {
    for (const value of values) {
        options.set(name, value);
        // Objects are built again a few times a second, off the frame.
        await frames(40);
        await screenshot(`${picture}_${name}_${value}`);
    }
};

// 1. Walls and fences seen from a way off: past the imposter distance they take their coarsest look.
{
    const walls = map.objects().filter((o) => /wall|fence/i.test(o.symbol));
    if (walls.length === 0) log("no walls or fences: imposter distance left out");
    else {
        const wall = walls[Math.floor(walls.length / 2)];
        log("wall", wall.symbol, wall.col, wall.row);
        camera.look({ col: wall.col, row: wall.row, up: 2 }, { col: wall.col + 10, row: wall.row + 10, up: 12 });
        await frames(30);
        await pictured("imposter_distance", [1500, 20], "walls");
        options.set("imposter_distance", 500);
    }
}

// 2. A water ride's flowing water, with the sky mirrored in it and as its picture alone.
{
    const kWet = /flume|splash|rapid|watercoaster|dingy|slide/i;
    const ride = rides.list().find((r) => (kWet.test(r.overlay) || kWet.test(r.symbol)) && r.entrance !== null);
    // A piece of track a few tiles from its entrance, away from the station, where the water runs.
    const away = (o: { col: number; row: number }) =>
        ride?.entrance ? Math.hypot(o.col - ride.entrance.col, o.row - ride.entrance.row) : Infinity;
    const piece = map
        .objects()
        .filter((o) => /trackedrides/i.test(o.overlay) && !/station/i.test(o.symbol) && away(o) >= 3 && away(o) < 12)
        .sort((a, b) => away(a) - away(b))[0];
    if (piece === undefined) log("no water ride: flowing water left out");
    else {
        log("water ride", ride?.symbol, "piece", piece.symbol, piece.col, piece.row, piece.height);
        await look_down(Math.floor(piece.col), Math.floor(piece.row), 40);
        await frames(30);
        await pictured("flowing_water_environment", [1, 0], "flow");
    }
}

// 3. Lasers of the park's first laser display at night, running through what is in their way or stopped by it,
// and the display's other effects in the water nearby, if any.
{
    const index = park.displays().findIndex((d) => d.lasers > 0);
    if (index < 0) log("no laser display: laser occlusion left out");
    else {
        park.setDayMode("night");
        park.setTime(0);
        await frames(5);
        expect(park.startDisplay(index), "the display starts");
        const centre = must(park.displays()[index].centre, "the middle of the launchers");
        camera.look({ ...centre, up: 20 }, { col: centre.col + 15, row: centre.row + 15, up: 35 });
        await until(() => park.displays()[index].shining > 0, 60 * 120, "a laser shining");
        await frames(30);
        await pictured("laser_occlusion", [1, 0], "lasers");
        options.set("laser_occlusion", 1);
        park.stopDisplay();
        park.setDayMode("day");
        park.setTime(0.5);
        await frames(5);
    }
}

// 4. Particles over a lake, with and without their reflection: from low over the water beside them.
{
    // Tiles under a lake's open water, over all four corners; pools are not lakes.
    const size = map.size();
    const pooled = new Set(map.pools().squares.map((q) => `${q.col},${q.row}`));
    const lake: { col: number; row: number; level: number }[] = [];
    for (let col = 0; col < size.width; ++col)
        for (let row = 0; row < size.height; ++row) {
            const tile = map.tile(col, row);
            const wet = (c: number, r: number) => map.tile(c, r)?.water !== undefined;
            if (
                tile?.water !== undefined &&
                !pooled.has(`${col},${row}`) &&
                Math.max(...tile.corners) < tile.water &&
                [wet(col + 1, row), wet(col - 1, row), wet(col, row + 1), wet(col, row - 1)].every(Boolean)
            )
                lake.push({ col: col + 0.5, row: row + 0.5, level: tile.water });
        }
    // The busiest effect with water a few tiles off, the water seen from over it.
    const spots = map
        .effects()
        .flatMap((effect) =>
            lake
                .map((w) => ({ effect, w, d: Math.hypot(w.col - effect.col, w.row - effect.row) }))
                .filter(({ d }) => d >= 2 && d <= 6),
        );
    const spot = spots.sort((a, b) => b.effect.live - a.effect.live || a.d - b.d)[0];
    if (spot === undefined) log("no effect beside open water: reflected particles left out");
    else {
        const { effect, w } = spot;
        log("effect", effect.effect, effect.col, effect.row, effect.up, "water", w.col, w.row, w.level);
        options.set("reflective_water", 1);
        await look_down(Math.floor(w.col), Math.floor(w.row), 10);
        await frames(30);
        await pictured("reflect_particles", [0, 1], "particles");
    }
}
// 5. The ground of a park opened with simple terrain textures and without: one colour for each surface, or its
// picture. The option is read as a park loads.
for (const simple of [0, 1]) {
    options.set("simple_terrain", simple);
    await park.open("Campaigns/Base/VanillaHills.dat");
    await frames(10);
    const size = map.size();
    const col = Math.floor(size.width / 2);
    const row = Math.floor(size.height / 2);
    camera.look({ col, row }, { col: col + 10, row: row + 10, up: 20 });
    await frames(30);
    await screenshot(`ground_simple_terrain_${simple}`);
}
options.set("simple_terrain", 0);
quit();
