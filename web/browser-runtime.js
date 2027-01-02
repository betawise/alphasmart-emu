// The host owns pacing and input; the shared board owns guest behavior.
import {modelId} from "./models.js";

export function keyUsage(code, machine) {
    const neo = modelId(machine) !== "3000";
    if (/^Key[A-Z]$/.test(code)) return code.charCodeAt(3) - 65 + 4;
    if (/^Digit[1-9]$/.test(code)) return Number(code[5]) + 29;
    const keys = {
        Digit0: 39, Enter: 40, NumpadEnter: neo ? 40 : 88, Escape: 41,
        Backspace: 42, Tab: 43, Space: 44, Minus: 45, Equal: 46,
        BracketLeft: 47, BracketRight: 48, Backslash: 49, Semicolon: 51,
        Quote: 52, Backquote: 53, Comma: 54, Period: 55, Slash: 56, CapsLock: 57,
        Delete: 76, Home: 74, End: 77, ArrowRight: 79, ArrowLeft: 80,
        ArrowDown: 81, ArrowUp: 82, ControlLeft: 224, ControlRight: 224,
        ShiftLeft: 225, ShiftRight: 225, AltLeft: 226, AltRight: 226,
        MetaLeft: 227, MetaRight: 227,
    };
    if (/^F[1-8]$/.test(code)) return Number(code.slice(1)) + 57;
    if (/^F(9|1[0-4])$/.test(code)) {
        return (neo ? [88, 256, 67, 68, 69, 66] : [66, 67, 68, 69, 69, 66])[Number(code.slice(1)) - 9];
    }
    return keys[code] || 0;
}

export function runBrowser(wasm, canvas, machine, report, fail, printKey) {
    const width = wasm._alpha_width(), height = wasm._alpha_height();
    canvas.width = width;
    canvas.height = height;
    const context = canvas.getContext("2d");
    const image = context.createImageData(width, height);
    const pressed = new Map();
    let previous = performance.now(), guestTicks = 0, elapsed = 0, work = 0, fraction = 0, running = true;
    function press(usage, held) {
        if (!pressed.has(usage)) {
            pressed.set(usage, {until: guestTicks + 2458, held});
            wasm._alpha_key(usage, 1);
        }
    }
    if (printKey) {
        printKey.onclick = () => {
            canvas.focus();
            press(66, false);
        };
    }
    canvas.addEventListener("keydown", event => {
        const usage = keyUsage(event.code, machine);
        if (!usage) return;
        event.preventDefault();
        press(usage, true);
    });
    canvas.addEventListener("keyup", event => {
        const usage = keyUsage(event.code, machine);
        if (pressed.has(usage)) {
            event.preventDefault();
            pressed.get(usage).held = false;
        }
    });
    const release = () => { pressed.clear(); wasm._alpha_release(); };
    canvas.addEventListener("blur", release);
    document.addEventListener("visibilitychange", () => {
        if (document.hidden) release();
        previous = performance.now();
    });
    function tick(now) {
        if (!running) return;
        try {
            const seconds = document.hidden ? 0 : Math.min((now - previous) / 1000, 0.05);
            previous = now;
            const budget = seconds * 32768 + fraction;
            const ticks = Math.floor(budget);
            fraction = budget - ticks;
            const begin = performance.now();
            for (let left = ticks; left > 0;) {
                const step = Math.min(left, 256);
                if (!wasm._alpha_run(step)) throw new Error(wasm.UTF8ToString(wasm._alpha_error()));
                guestTicks += step;
                left -= step;
                for (const [usage, key] of pressed) {
                    if (!key.held && guestTicks >= key.until) {
                        wasm._alpha_key(usage, 0);
                        pressed.delete(usage);
                    }
                }
            }
            const pointer = wasm._alpha_frame();
            const pixels = wasm.HEAPU8.subarray(pointer, pointer + width * height);
            for (let i = 0; i < pixels.length; ++i) {
                const ink = pixels[i] !== 0, offset = i * 4;
                image.data[offset] = ink ? 29 : 195;
                image.data[offset + 1] = ink ? 46 : 208;
                image.data[offset + 2] = ink ? 48 : 166;
                image.data[offset + 3] = 255;
            }
            context.putImageData(image, 0, 0);
            work += performance.now() - begin;
            elapsed += ticks / 32768;
            if (elapsed >= 0.5) {
                report(elapsed / Math.max(work / 1000, 0.000001));
                work = elapsed = 0;
            }
            requestAnimationFrame(tick);
        } catch (error) {
            running = false;
            fail(error.message);
        }
    }
    requestAnimationFrame(tick);
    return () => { running = false; release(); };
}
