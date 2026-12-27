// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trees sway in the wind, in Vanilla Hills: close to a stand of trees, two pictures a moment apart show the tops
// in other places, and a short clip shows them swaying, calm and then in a thunderstorm.
//
//   ./nob script scripts/tests/tree_sway.ts -- --no-intro --no-audio

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await frames(10);
const trees = map.objects().filter((o) => /tree/i.test(o.overlay) || /tree/i.test(o.symbol));
expect(trees.length > 0, "trees in the park");
// The tree with the most trees round it, so the view is full of them.
const near = (a: { col: number; row: number }) =>
    trees.filter((t) => Math.abs(t.col - a.col) <= 4 && Math.abs(t.row - a.row) <= 4).length;
const tree = trees.reduce((a, b) => (near(b) > near(a) ? b : a));
log("trees", trees.length, "looking at", tree.symbol, tree.col, tree.row, "with", near(tree), "round it");
park.setTime(0.5);
park.setWeather("sunny");
camera.look({ col: tree.col + 0.5, row: tree.row + 0.5, up: 4 }, { col: tree.col + 0.5, row: tree.row + 9.5, up: 14 });
await frames(10);
await screenshot("tree_sway_a");
await frames(25);
await screenshot("tree_sway_b");

record.start({ path: "tree_sway.mp4", fps: 30, size: { width: 960, height: 540 } });
await frames(150);
const calm = await record.stop();
log("recorded", JSON.stringify(calm));
expect(calm.problem === undefined, `no problem, not ${calm.problem}`);

// The wind rises towards a storm's over a few days, so the storm is left to blow a while first.
park.setWeather("thunderstorm");
await park.advance(600);
park.setWeather("thunderstorm");
await frames(10);
record.start({ path: "tree_sway_storm.mp4", fps: 30, size: { width: 960, height: 540 } });
await frames(150);
const storm = await record.stop();
log("recorded", JSON.stringify(storm));
expect(storm.problem === undefined, `no problem, not ${storm.problem}`);
await screenshot("tree_sway_storm");
