globalThis.until = async (check, limit = 300, what = "the wait") => {
    for (let i = 0; i < limit; ++i) {
        if (check()) return;
        await frames(1);
    }
    if (!check()) throw new Error(`${what} timed out after ${limit} frames`);
};
pointer.drag = async (from, to, count = 10, button) => {
    pointer.move(from[0], from[1]);
    await frames(1);
    pointer.press(button);
    for (let i = 1; i <= count; ++i) {
        await frames(1);
        pointer.move(from[0] + ((to[0] - from[0]) * i) / count, from[1] + ((to[1] - from[1]) * i) / count);
    }
    await frames(1);
    pointer.release(button);
    await frames(1);
};
pointer.click = async (x, y, button) => {
    pointer.move(x, y);
    await frames(1);
    pointer.press(button);
    await frames(1);
    pointer.release(button);
    await frames(1);
};
ui.toggle = async (path, on) => {
    const at = ui.find(path);
    if (!at) throw new Error(`no widget ${path} is shown`);
    if (at.on !== on) await ui.click(path);
};
ui.click = async (path) => {
    // Waits for the widget to stop moving, as menus slide open.
    let at = ui.find(path);
    for (let i = 0; i < 60; ++i) {
        await frames(1);
        const now = ui.find(path);
        if (now && at && now.x === at.x && now.y === at.y) break;
        at = now;
    }
    if (!at) throw new Error(`no widget ${path} is shown`);
    pointer.move(at.x, at.y);
    await frames(1);
    pointer.press();
    await frames(1);
    pointer.release();
    await frames(1);
};
{
    // The files are read as the next frame starts.
    const ask = ui.reloadLayout;
    ui.reloadLayout = async (files) => {
        ask(files ?? {});
        await frames(2);
        return ui.layoutResult();
    };
}
{
    // Read from the screen as the frame ends and written a frame later.
    const take = screenshot;
    globalThis.screenshot = async (name = "shot") => {
        take(name);
        await frames(3);
    };
}
{
    // The recording ends, and its file is joined, as the frame goes on.
    const stop = record.stop;
    record.stop = async () => {
        stop();
        await frames(1);
        return record.result();
    };
}
{
    // The park asked for loads as the frame ends.
    const open = park.open;
    park.open = async (path, settings) => {
        open(path, settings ?? {});
        await frames(1);
        await park.ready();
    };
}
{
    // The flight moves on as each frame's park update runs, and ends by itself at its last key.
    const fly = camera.fly;
    camera.fly = async (keys, options) => {
        fly(keys, options ?? {});
        while (camera.flying()) await frames(1);
    };
}
park.ready = async () => {
    while (!park.loaded()) await frames(1);
};
{
    // The park runs on as the frame starts, before it is drawn.
    const run = park.advance;
    park.advance = async (seconds) => {
        run(seconds);
        await frames(1);
    };
}
park.advanceUntil = async (check, seconds = 60, what = "the wait") => {
    for (let i = 0; i < seconds; ++i) {
        if (check()) return;
        await park.advance(1);
    }
    if (!check()) throw new Error(`${what} timed out after ${seconds} park seconds`);
};
// What the test scripts share: checks, widget lookups and looks at the map.
globalThis.expect = (ok, what) => {
    if (!ok) throw new Error(`expected ${what}`);
};
globalThis.must = (value, what) => {
    if (value === undefined || value === null) throw new Error(`expected ${what}`);
    return value;
};
globalThis.walked = (person, what) => {
    if (person === undefined || person === null || person.state === undefined) throw new Error(`expected ${what}`);
    return person;
};
globalThis.tracked = (ride, what) => {
    if (ride === undefined || ride === null || ride.kind !== "tracked") throw new Error(`expected ${what}`);
    return ride;
};
globalThis.under = (path, name) => {
    for (const child of ui.children(path) ?? []) {
        const at = `${path}/${child}`;
        if (child === name) return at;
        const found = under(at, name);
        if (found !== undefined) return found;
    }
    return undefined;
};
globalThis.on_view = (col, row) => {
    const at = map.screen(col, row);
    if (!at) throw new Error(`tile ${col}, ${row} is not in sight`);
    return [at.x, at.y];
};
globalThis.look_down = async (col, row, up = 30) => {
    camera.look({ col: col + 0.5, row: row + 0.5 }, { col: col + 0.5, row: row + 0.5 + up / 3, up });
    await frames(3);
};
globalThis.click_tool = async (tool) => ui.click(`tools/${tool}/${ui.children(`tools/${tool}`)[0]}`);
globalThis.files_menu = async (item) => {
    if (ui.find(`tools/Files/${item}`) === undefined) await ui.click(`tools/Files/${ui.children("tools/Files")[0]}`);
    await until(() => ui.find(`tools/Files/${item}`) !== undefined, 120, "the files menu");
    await ui.click(`tools/Files/${item}`);
};
globalThis.info_tab = (part) => ui.children("info").find((t) => t.toLowerCase().includes(part));
globalThis.has_path = (col, row) => map.paths().some((p) => p.col === col && p.row === row);
globalThis.staff = () => people.list().filter((p) => p.staff);
globalThis.swimmers = () => people.list().filter((p) => p.state === "swimming");
// Turns the wheel over the list holding the row `key` until the row is in its view, as a player scrolls to it.
globalThis.scroll_to = async (key) => {
    const at = key.indexOf("/view/content/");
    if (at < 0) return;
    for (let k = 0; k < 60; ++k) {
        const list = ui.find(key.slice(0, at));
        const row = ui.find(key);
        if (!list || !row || (row.top >= list.top && row.bottom <= list.bottom)) return;
        pointer.move(list.x, list.y);
        pointer.wheel(row.top < list.top ? 1 : -1);
        await frames(2);
    }
};
// Moves the pointer across the middle of the view and clicks wherever what is being placed (a ride, its door,
// a track piece) may go, until `done`.
globalThis.place_in_view = async (done) => {
    for (let k = 0; k < 625 && !done(); ++k) {
        const x = 0.26 + 0.02 * (k % 25);
        const y = 0.2 + 0.02 * Math.floor(k / 25);
        pointer.move(x, y);
        await frames(1);
        const c = build.construction();
        if (
            build.placing()?.problem === "none" ||
            (c?.ghost && c.refusal === "" && c.cost <= (park.cash() ?? Infinity))
        ) {
            await pointer.click(x, y);
            await frames(3);
        }
    }
};
// Plays a tutorial as a player following it would: Continue where it is offered, else the control the step
// waits on, the one flashing, then those it leaves usable, then the park (see place_in_view), until the step
// moves on. Continue on a step that
// still waits (a control we lack, or none left usable) is pressed and logged. It stops at the step `last`, at
// the end, or where none of that moves it on. `at` gives steps (from 0) their own action for what the park itself must take, such as a
// click on a ride; `shots` the steps to take a screenshot of.
globalThis.walk_tutorial = async ({ last = Infinity, shots = [], at = {} } = {}) => {
    const shown = async (key) => {
        if (ui.find(key) !== undefined) return true;
        const parts = key.split("/");
        if (parts[0] === "tools" && parts.length > 2 && ui.find(`tools/${parts[1]}`) !== undefined) {
            await click_tool(parts[1]);
            await frames(10);
        }
        return ui.find(key) !== undefined;
    };
    for (;;) {
        const s = tutorial.step();
        if (!s) return -1;
        if (shots.includes(s.index)) await screenshot(`step_${s.index + 1}`);
        if (s.index >= last || s.index + 1 >= s.count) return s.index;
        const moved = () => tutorial.step()?.index !== s.index;
        if (s.continue && s.waits.length === 0 && !at[s.index]) {
            await ui.click("tutorial/content/continue");
            await until(moved, 60, `step ${s.index + 1} to move on`);
            continue;
        }
        if (at[s.index]) {
            await at[s.index]();
            await until(moved, 300, `step ${s.index + 1} to move on after its action`);
            continue;
        }
        const opened = s.waits.filter((w) => w.kind === "opened").map((w) => w.key);
        // Not a build list's filters, which would hide rows later steps ask for.
        const filter = (key) => /^build_list\/content\/[^/]+$/.test(key);
        // Read again each pass: what a click opened may have lit other controls.
        const tries_now = () => {
            const now = tutorial.step() ?? s;
            const tries = [];
            for (const w of now.waits) {
                if (w.kind === "pressed" && w.key) tries.push(w.key);
                // A control closes with the window or panel holding it.
                if (w.kind === "closed" && w.key) tries.push(`${w.key.split("/")[0]}/close`);
            }
            if (now.flashing) tries.push(now.flashing);
            for (const key of now.usable)
                if (key && key.includes("/") && !opened.includes(key) && !filter(key)) tries.push(key);
            return [...new Set(tries)];
        };
        // A wait for a control to show opens the tool menu that holds it.
        for (const key of opened) if (key && !moved()) await shown(key);
        // Some steps ask for a control pressed many times over. A step offering Continue while it waits (on a
        // control we lack, or with none left usable) is tried a little first, then Continue.
        const offered = () => tutorial.step()?.continue === true;
        for (let pass = 0; pass < 15 && !moved() && (s.continue ? pass < 3 : !offered()); ++pass) {
            for (const key of tries_now()) {
                if (moved()) break;
                if (!(await shown(key))) continue;
                await scroll_to(key);
                await ui.click(key);
                await frames(5);
            }
            // Escape closes the top window; with none open it would ask to leave the tutorial.
            if (!moved() && s.waits.some((w) => w.kind === "closed" && w.key && ui.find(w.key) !== undefined)) {
                keys.press("Escape");
                await frames(5);
            }
        }
        // Last, as a player would: set down in the park what is being placed, where it may go.
        if (!moved() && !offered() && (s.parkView || !s.limited || s.waits.some((w) => w.kind === "placed"))) {
            await place_in_view(moved);
            // A show on water: over the middle of the park's water, as a player would look for it.
            const water = [];
            if (!moved() && build.placing()?.problem === "off water") {
                const { width, height } = map.size();
                for (let row = 0; row < height; ++row)
                    for (let col = 0; col < width; ++col) {
                        const t = map.tile(col, row);
                        if (t?.owned && t.water !== undefined) water.push({ col, row });
                    }
            }
            if (water.length > 0) {
                const mid = (f) => water.reduce((sum, q) => sum + f(q), 0) / water.length;
                camera.look({ col: mid((q) => q.col) + 0.5, row: mid((q) => q.row) + 0.5 });
                await frames(3);
                await place_in_view(moved);
            }
            if (!moved())
                log(
                    `tutorial: nothing set down moved it on: ${JSON.stringify({ placing: build.placing(), construction: build.construction()?.refusal })}`,
                );
        }
        if (!moved() && offered()) {
            log(`tutorial: step ${s.index + 1} offers Continue while it waits on ${JSON.stringify(s.waits)}`);
            await ui.click("tutorial/content/continue");
            await until(moved, 60, `step ${s.index + 1} to move on`);
            continue;
        }
        if (!moved()) {
            log(
                `tutorial: step ${s.index + 1} did not move on; it waits on ${JSON.stringify(s.waits)}, usable ${JSON.stringify(s.usable)}${s.parkView ? " and the park" : ""}`,
            );
            return s.index;
        }
    }
};
