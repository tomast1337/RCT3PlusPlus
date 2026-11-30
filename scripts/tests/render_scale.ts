// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D render scale lowers the pixels of the park's 3D view alone: at 50 the park shows softer (smooth) or in
// blocks (sharp), stretched over the whole window, while the top bar and the tool row stay as sharp as at 100. At
// 200 the whole picture draws at twice the pixels and shrinks to the window. With the developer windows open the
// park fills the space between them at every scale.
//
//   ./nob script scripts/tests/render_scale.ts
//   ./nob script scripts/tests/render_scale.ts -- --renderer software

export {};

await park.open("Campaigns/Base/VanillaHills.dat");
await park.ready();
await frames(10);

for (const [name, scale, smooth] of [
    ["full", 100, 1],
    ["half_smooth", 50, 1],
    ["half_sharp", 50, 0],
    ["double", 200, 1],
] as const) {
    options.set("render_scale", scale);
    options.set("smooth_scaling", smooth);
    await frames(3);
    await screenshot(name);
}

options.set("render_scale", 50);
keys.press("F12");
await frames(3);
await screenshot("half_developer_windows");
