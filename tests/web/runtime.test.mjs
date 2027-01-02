import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";
import test from "node:test";

const url = text => `data:text/javascript;base64,${Buffer.from(text).toString("base64")}`;
const models = await readFile(new URL("../../web/models.js", import.meta.url), "utf8");
const source = await readFile(new URL("../../web/browser-runtime.js", import.meta.url), "utf8");
const {keyUsage, runBrowser} = await import(url(source.replace("./models.js", url(models))));

test("map physical keys for canonical and legacy models", () => {
    for (const machine of ["Neo", "Neo2", "3000", "asmaneo2", "asma3k"]) {
        const neo = machine !== "3000" && machine !== "asma3k";
        assert.equal(keyUsage("KeyA", machine), 4);
        assert.equal(keyUsage("KeyZ", machine), 29);
        assert.equal(keyUsage("Digit1", machine), 30);
        assert.equal(keyUsage("Digit0", machine), 39);
        assert.equal(keyUsage("ArrowLeft", machine), 80);
        assert.equal(keyUsage("ShiftRight", machine), 225);
        assert.equal(keyUsage("F9", machine), neo ? 88 : 66);
        assert.equal(keyUsage("NumpadEnter", machine), neo ? 40 : 88);
        assert.equal(keyUsage("Unknown", machine), 0);
    }
});

["Neo", "Neo2", "3000"].forEach(machine => test(`pace ${machine} ticks, release keys and stop after an error`, () => {
    const events = new Map(), documentEvents = new Map();
    let next, runs = 0, released = 0, error = "", valid = true;
    const keys = [];
    const previous = {
        document: globalThis.document, requestAnimationFrame: globalThis.requestAnimationFrame,
    };
    globalThis.document = {hidden: false, addEventListener: (name, fn) => documentEvents.set(name, fn)};
    globalThis.requestAnimationFrame = fn => { next = fn; };
    const canvas = {
        addEventListener: (name, fn) => events.set(name, fn),
        getContext: () => ({
            createImageData: () => ({data: new Uint8Array(16)}),
            putImageData() {},
        }),
    };
    try {
        const wasm = {
            _alpha_width: () => 2, _alpha_height: () => 2,
            _alpha_run: ticks => { assert(ticks <= 256); runs += ticks; return valid; },
            _alpha_key: (...args) => keys.push(args), _alpha_release: () => ++released,
            _alpha_frame: () => 0, HEAPU8: new Uint8Array([0, 1, 1, 0]),
            _alpha_error: () => 0, UTF8ToString: () => "guest fault",
        };
        const begin = performance.now();
        const stop = runBrowser(wasm, canvas, machine, () => {}, reason => { error = reason; });
        const event = {code: "KeyA", preventDefault() {}};
        events.get("keydown")(event);
        events.get("keydown")(event);
        events.get("keyup")(event);
        next(begin + 40);
        assert.equal(keys.length, 1, "retain a short keypress until its guest-time deadline");
        next(begin + 80);
        assert.deepEqual(keys, [[4, 1], [4, 0]]);
        const before = runs;
        next(begin + 100000);
        assert(runs - before <= 1639, "bound catch-up after suspension");
        globalThis.document.hidden = true;
        documentEvents.get("visibilitychange")();
        assert.equal(released, 1);
        const hidden = runs;
        next(performance.now());
        assert.equal(runs, hidden);
        globalThis.document.hidden = false;
        events.get("keydown")({code: "F9", preventDefault() {}});
        assert.deepEqual(keys.at(-1), [machine === "3000" ? 66 : 88, 1]);
        events.get("keydown")({code: "NumpadEnter", preventDefault() {}});
        assert.deepEqual(keys.at(-1), [machine === "3000" ? 88 : 40, 1]);
        valid = false;
        next(performance.now() + 40);
        assert.equal(error, "guest fault");
        stop();
    } finally {
        Object.assign(globalThis, previous);
    }
}));
