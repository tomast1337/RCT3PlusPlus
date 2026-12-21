// SPDX-License-Identifier: GPL-3.0-or-later
//
// A tour of a park's water, for comparing by eye: its biggest lake, its pools from above and close to the surface,
// a spa pool and a high diving board, its water rides, and swimmers swimming, diving in, climbing out, in a spa
// pool, on loungers, under showers, splashing one another and off diving boards, as many of those as the park
// shows within a few minutes. Each picture is close up on what it shows. Give it a park the game saved with water:
//
//   ./nob script scripts/tests/water_tour.ts -- --no-intro --no-audio --seed 1 --park PARK

export {};

const kWet = /flume|splash|rapid|watercoaster|dingy|slide|river|boat|canoe|rowing|jetski|aqua|dinghy/i;

await until(() => park.loaded(), 1200, "the park");
await frames(10);
park.setWeather("sunny");
park.setTemperature(28);
park.setTime(0.5);
// Free look, so the camera can come down close to the water.
options.set("camera_mode", 1);
// Climbing out, a swimmer starts in the water and ends on the paving: lower while climbing than once out. One
// climbing out from where they already stand on the paving shows on all fours there, away from the water.
const climbs = new Map<number, number>(); // Of those seen climbing out, by index: the lowest they were
let dryClimbs = 0;
const watchClimbs = () => {
    for (const p of people.list() as WalkedPerson[]) {
        if (p.state !== "swimming") continue;
        if (p.pool_edge === "climb out") climbs.set(p.index, Math.min(climbs.get(p.index) ?? p.up, p.up));
        else if (climbs.has(p.index) && p.in_water === false) {
            if ((climbs.get(p.index) ?? p.up) >= p.up) {
                if (dryClimbs++ < 10) log("climbed out from the paving", JSON.stringify(p));
            }
            climbs.delete(p.index);
        }
    }
};
// From the start: a park loaded with people standing at a pool's edge.
for (let i = 0; i < 20; ++i) {
    await frames(30);
    watchClimbs();
}
const shots: string[] = [];
const shoot = async (name: string, at: MapPoint, from: MapPoint) => {
    camera.look(at, from);
    await frames(8);
    await screenshot(name);
    shots.push(name);
};

// 1. The biggest lake: the water tiles joined side by side, its middle seen from a low slant.
{
    const { width, height } = map.size();
    const seen = new Set<number>();
    let best: { col: number; row: number; size: number; level: number } | undefined;
    for (let r = 0; r < height; ++r)
        for (let c = 0; c < width; ++c) {
            if (seen.has(r * width + c) || map.tile(c, r)?.water === undefined) continue;
            const todo = [[c, r]];
            seen.add(r * width + c);
            let n = 0;
            let sc = 0;
            let sr = 0;
            while (todo.length > 0) {
                const [x, y] = todo.pop()!;
                ++n;
                sc += x;
                sr += y;
                for (const [dx, dy] of [
                    [1, 0],
                    [-1, 0],
                    [0, 1],
                    [0, -1],
                ]) {
                    const nx = x + dx;
                    const ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= width || ny >= height || seen.has(ny * width + nx)) continue;
                    if (map.tile(nx, ny)?.water === undefined) continue;
                    seen.add(ny * width + nx);
                    todo.push([nx, ny]);
                }
            }
            if (best === undefined || n > best.size)
                best = { col: sc / n + 0.5, row: sr / n + 0.5, size: n, level: map.tile(c, r)!.water! };
        }
    log(
        "biggest lake",
        best === undefined ? "none" : `${best.size} tiles at ${best.col.toFixed(1)},${best.row.toFixed(1)}`,
    );
    if (best !== undefined) {
        // Snapped to a water tile near its middle, so a ring of a lake does not show its island.
        let { col, row } = best;
        for (let d = 0; d < 20 && map.tile(Math.floor(col), Math.floor(row))?.water === undefined; ++d) col += 1;
        await shoot("water_tour_lake", { col, row, up: 0 }, { col: col + 6, row: row + 6, up: 5 });
        await shoot("water_tour_lake_edge_above", { col, row }, { col: col, row: row + 0.2, up: 25 });
    }
}

// 2. The pools: from above over the middle of their water, low over the surface, a spa pool and a high board.
const pools = map.pools();
const water = pools.squares.filter((s) => s.kind === "water");
log("pool squares", pools.squares.length, "water", water.length, "rooms", pools.rooms.length);
if (water.length > 0) {
    const mid = {
        col: water.reduce((s, w) => s + w.col, 0) / water.length,
        row: water.reduce((s, w) => s + w.row, 0) / water.length,
    };
    const near = (kind: string) =>
        pools.squares
            .filter((s) => s.kind === kind)
            .sort(
                (a, b) => Math.hypot(a.col - mid.col, a.row - mid.row) - Math.hypot(b.col - mid.col, b.row - mid.row),
            )[0];
    // Map points' heights count from the ground under them, and a pool can stand raised over it.
    const ground = (col: number, row: number) => (camera.look({ col, row }), camera.view().target[1]);
    const over = (col: number, row: number, height: number) => ({ col, row, up: height - ground(col, row) });
    const centre = near("water")!;
    const [cc, cr] = [centre.col + 0.5, centre.row + 0.5];
    await shoot("water_tour_pool_above", over(cc, cr, centre.surface), over(cc, cr + 0.1, centre.surface + 30));
    await shoot("water_tour_pool_low", over(cc, cr, centre.surface), over(cc + 4, cr + 4, centre.surface + 2));
    for (const [kind, name, high] of [
        ["spa", "water_tour_spa", 2.5],
        ["high dive", "water_tour_high_dive", 8],
        ["steps", "water_tour_steps", 2.5],
    ] as const) {
        const s = near(kind);
        if (s !== undefined)
            await shoot(
                name,
                over(s.col + 0.5, s.row + 0.5, s.surface),
                over(s.col + 3.5, s.row + 3.5, s.surface + high),
            );
    }
}

// 3. The water rides, each over its site.
const wet = rides
    .list()
    .filter((r) => !r.demolished && r.site !== null && (kWet.test(r.overlay) || kWet.test(r.symbol)));
log("water rides", wet.map((r) => r.symbol).join(", "));
for (const [i, r] of wet.slice(0, 6).entries())
    await shoot(
        `water_tour_ride_${i}`,
        { col: r.site!.col + 0.5, row: r.site!.row + 0.5 },
        { col: r.site!.col + 8, row: r.site!.row + 8, up: 10 },
    );

// 4. Swimmers at what they do, each pictured once, close and low, while the park runs a few minutes.
const kinds: [string, (p: WalkedPerson) => boolean][] = [
    ["swimming", (p) => p.state === "swimming" && p.in_water === true && p.pool_edge === undefined],
    ["dive_in", (p) => p.pool_edge === "dive in"],
    ["climb_out", (p) => p.pool_edge === "climb out" || p.pool_edge === "ladder out"],
    [
        "in_spa",
        (p) =>
            p.in_water === true &&
            pools.squares.some((s) => s.kind === "spa" && s.col === Math.floor(p.col) && s.row === Math.floor(p.row)),
    ],
    ["lounger", (p) => p.pool_extra === "lounger"],
    ["shower", (p) => p.pool_extra === "shower"],
    ["splashing", (p) => p.splash === "splashing"],
    ["board", (p) => p.diving === "walk" || p.diving === "jump"],
    ["sliding", (p) => p.state === "riding" && p.climbing === "sliding"],
    ["river", (p) => p.state === "riding" && p.floating !== undefined],
];
const left = new Map(kinds);
if (water.length > 0)
    for (let frame = 0; frame < 60 * 60 * 4 && left.size > 0; frame += 30) {
        await frames(30);
        if (frame % 3600 === 0) log("swimmers", swimmers().length, "people", people.list().length);
        watchClimbs();
        for (const [name, test] of [...left]) {
            const i = people.list().findIndex((p) => p.state !== undefined && test(p as WalkedPerson));
            if (i < 0) continue;
            const p = people.list()[i] as WalkedPerson;
            await ui.click("bar/Top_Pause");
            const ground = (col: number, row: number) => (camera.look({ col, row }), camera.view().target[1]);
            const from = { col: p.col + 1.6, row: p.row + 1.6 };
            camera.look(
                { col: p.col, row: p.row, up: p.up + 0.6 - ground(p.col, p.row) },
                { ...from, up: p.up + 1.6 - ground(from.col, from.row) },
            );
            await frames(4);
            await screenshot(`water_tour_${name}`);
            shots.push(`water_tour_${name}`);
            await ui.click("bar/Top_Pause");
            log("pictured", name, p.col.toFixed(2), p.row.toFixed(2), p.up.toFixed(2));
            left.delete(name);
        }
    }
log("not seen", [...left.keys()].join(" "));
report("water_tour.txt", `${shots.join("\n")}\nnot seen: ${[...left.keys()].join(" ")}\n`);
expect(shots.length > 0, "some water in the park to picture");
expect(dryClimbs === 0, `every climb out from the water (${dryClimbs} from the paving)`);
