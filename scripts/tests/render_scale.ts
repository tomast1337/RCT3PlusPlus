// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 3D render scale lowers the pixels of the park's 3D view alone: at 50 the park shows softer (smooth) or in
// blocks (sharp), stretched over the whole window, while the top bar and the tool row stay as sharp as at 100. At
// 200 the whole picture draws at twice the pixels and shrinks to the window. With the developer windows open the
// park fills the space between them at every scale. Upscaling grows the park from its preset's share of the pixels
// following its edges and sharpens it (performance draws half the sides, as render scale 50), sharper than the
// plain stretch, with the interface as sharp as at 100.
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

// Upscaling against the plain stretch, closer in on the coaster's rails and supports.
options.set("smooth_scaling", 1);
const view = camera.view();
const at: [number, number, number] = [view.target[0] - 6, view.target[1], view.target[2] - 2];
const halfway = (i: number): number => at[i] + (view.eye[i] - view.target[i]) * 0.5;
const from: [number, number, number] = [halfway(0), halfway(1), halfway(2)];
await camera.fly([
    { time: 0, from, at, easing: "constant" },
    { time: 0.05, from, at },
]);
for (const [name, scale, preset] of [
    ["close_full", 100, 0],
    ["close_half_smooth", 50, 0],
    ["close_upscale_performance", 100, 4],
    ["close_upscale_quality", 100, 2],
    ["close_upscale_native", 100, 1],
] as const) {
    options.set("render_scale", scale);
    options.set("upscaling", preset);
    await frames(3);
    await screenshot(name);
}

// While upscaling is on, its sharpness is used and the render scale and its stretch cannot be.
await files_menu("File_GameOptions");
await until(() => ui.find("options") !== undefined, 120, "the options window");
await ui.click("options/content/File_GameOptions_Graphics");
await frames(5);
await screenshot("upscaling_options");
keys.press("Escape");
await until(() => ui.find("options") === undefined, 120, "the options window to close");
options.set("upscaling", 0);

options.set("render_scale", 50);
keys.press("F12");
await frames(3);
await screenshot("half_developer_windows");
