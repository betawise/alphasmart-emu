import {firmwareCache} from "./firmware-cache.js";
import {importNeoManager} from "./manager-import.js";

// Keep the loader and its WASM payload on the same cache revision.
function buildAsset(name) {
    const url = new URL(`dist/${name}`, import.meta.url);
    url.search = new URL(import.meta.url).search;
    return url.href;
}

const byId = id => document.getElementById(id);
const roms = {
    asneo: [
        ["smallos3kneorom.os3kos", "78a3bcbb81773335f69c8964ff8a114e0d7712cf"],
        ["os3kneorom.os3kos", "30ebd3be9da12186b8f8146b251f0e21b95e74ad"],
    ],
    asma3k: [
        ["smallos3krom.os3kos", "8c3e631e877b85f453f05905036735c89404a308"],
        ["os3krom.os3kos", "7d800836ca69479b9bb05612d138f9c10428a262"],
        ["ks0066_f05.bin", "0196e871584ee5d370856e7307c0f9d1466e3e51"],
    ],
};

const cachedFirmware = new Map();
const romInputs = ["small", "system", "lcd"];
let storageAvailable = true;
const remember = byId("remember-firmware");
const forget = byId("forget-firmware");
const cacheStatus = byId("firmware-cache-status");
const start = byId("start");
const model = byId("machine");
const loose = byId("loose-roms");
const form = byId("launch");
const restart = byId("restart");

restart.addEventListener("click", () => location.reload());

function hasLooseSelection(machine) {
    return roms[machine].some((_, index) => byId(romInputs[index]).files.length > 0);
}

function updateLabels() {
    const machine = byId("machine").value;
    byId("small-name").textContent = roms[machine][0][0];
    byId("system-name").textContent = roms[machine][1][0];
    const neo = machine === "asneo";
    const installerSelected = neo && byId("manager").files.length > 0;
    byId("manager-label").hidden = !neo;
    byId("manager-help").hidden = !neo;
    byId("as3000-help").hidden = neo;
    loose.hidden = installerSelected;
    byId("loose-summary").hidden = !neo;
    if (!neo)
        loose.open = true;
    byId("display-model").textContent = model.selectedOptions[0].textContent;
    const cached = cachedFirmware.has(machine);
    const looseSelected = hasLooseSelection(machine);
    const needsLoose = !installerSelected && (!neo || loose.open || looseSelected)
        && (!cached || looseSelected);
    byId("manager").required = neo && !cached && !loose.open && !looseSelected;
    byId("small").required = needsLoose;
    byId("system").required = needsLoose;
    byId("firmware-cache").hidden = false;
    remember.disabled = !storageAvailable;
    forget.hidden = !cached;
    byId("flash-label").hidden = !neo;
    byId("lcd-label").hidden = machine !== "asma3k";
    byId("lcd").required = !neo && needsLoose;
}
function updateCacheControls() {
    const cached = cachedFirmware.has(byId("machine").value);
    remember.checked = cached;
    cacheStatus.textContent = !storageAvailable ? "Browser firmware storage is unavailable."
        : cached ? "Saved firmware is ready. Click Start or choose another source." : "";
    updateLabels();
}
model.addEventListener("change", () => {
    loose.open = model.value === "asma3k";
    for (const id of romInputs)
        byId(id).value = "";
    updateCacheControls();
});
loose.addEventListener("toggle", updateLabels);
loose.addEventListener("invalid", () => { loose.open = true; }, true);
for (const id of ["manager", ...romInputs])
    byId(id).addEventListener("change", updateLabels);
updateLabels();

async function verifyRom(bytes, [name, expectedHash], source) {
    const digest = await crypto.subtle.digest("SHA-1", bytes);
    const hash = Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, "0")).join("");
    if (hash !== expectedHash)
        throw new Error(`${source} does not match the driver’s ${name}.`);
    return [name, bytes];
}

async function loadSavedFirmware() {
    try {
        for (const [machine, expected] of Object.entries(roms)) {
            const saved = await firmwareCache(machine, "get");
            if (!saved)
                continue;
            try {
                const files = await Promise.all(expected.map((rom, index) =>
                    verifyRom(saved[index][1], rom, "Saved firmware")));
                cachedFirmware.set(machine, files);
            } catch {
                await firmwareCache(machine, "delete");
            }
        }
    } catch {
        storageAvailable = false;
    }
    updateCacheControls();
    start.disabled = false;
}

forget.addEventListener("click", async () => {
    forget.disabled = true;
    const machine = byId("machine").value;
    const startWasDisabled = start.disabled;
    start.disabled = true;
    try {
        await firmwareCache(machine, "delete");
        cachedFirmware.delete(machine);
        if (byId("machine").value === machine) {
            updateCacheControls();
            cacheStatus.textContent = "Saved firmware removed.";
        }
    } catch {
        cacheStatus.textContent = "Could not remove saved firmware.";
    } finally {
        start.disabled = startWasDisabled;
        forget.disabled = false;
    }
});
void loadSavedFirmware();

const status = byId("status");
const canvas = byId("canvas");
const log = byId("log");
const speed = byId("speed");

function print(line) {
    log.textContent = (log.textContent + line + "\n").slice(-16000);
}

byId("launch").addEventListener("submit", async event => {
    event.preventDefault();
    if (start.disabled)
        return;
    start.disabled = true;
    start.textContent = "Starting…";
    model.disabled = true;
    forget.disabled = true;
    const machine = byId("machine").value;
    const shouldRemember = storageAvailable && remember.checked;
    const cachedRoms = cachedFirmware.get(machine);
    const manager = machine === "asneo" && byId("manager").files[0];
    const flashFile = machine === "asneo" && byId("flash").files[0];
    const appletFile = byId("applet").files[0];
    let files, flash, applet;
    try {
        const expected = roms[machine];
        if (manager) {
            status.textContent = "Extracting Neo Manager firmware…";
            const extracted = await importNeoManager(manager, expected.map(([name]) => name));
            files = await Promise.all(expected.map((rom, index) =>
                verifyRom(extracted[index], rom, manager.name)));
        } else if (cachedRoms && !hasLooseSelection(machine)) {
            files = cachedRoms;
        } else {
            files = await Promise.all(expected.map(async (rom, index) => {
                const file = byId(romInputs[index]).files[0];
                return verifyRom(new Uint8Array(await file.arrayBuffer()), rom, file.name);
            }));
        }
        if (flashFile) {
            if (flashFile.size !== 0x400000)
                throw new Error("The Neo flash image must be exactly 4 MiB.");
            flash = new Uint8Array(await flashFile.arrayBuffer());
        }
        if (appletFile)
            applet = new Uint8Array(await appletFile.arrayBuffer());
    } catch (error) {
        status.textContent = error.message;
        start.disabled = false;
        start.textContent = "Start emulator";
        model.disabled = false;
        forget.disabled = false;
        return;
    }

    if (shouldRemember && files !== cachedRoms) {
        try {
            await firmwareCache(machine, "put", files);
            cachedFirmware.set(machine, files);
            if (byId("machine").value === machine) {
                cacheStatus.textContent = "Firmware saved on this browser.";
                updateLabels();
            }
        } catch {
            cacheStatus.textContent = "Could not save firmware. Starting with the selected files.";
        }
    }
    forget.disabled = false;

    const started = performance.now();
    let nextSpeedUpdate = started;
    let speedTimeout;
    speed.textContent = "Waiting for MAME…";
    status.textContent = "Loading emulator…";
    const args = [machine, "-noreadconfig", "-rompath", "/roms", "-nvram_directory", "/nvram",
        "-window", "-video", "soft", "-sound", "none", "-skip_gameinfo"];
    if (applet)
        args.push("-applet", "/startup.os3kapp");
    window.Module = {
        canvas,
        arguments: args,
        locateFile: buildAsset,
        print,
        printErr: print,
        preRun: [() => {
            const fs = window.Module.FS;
            fs.mkdirTree(`/roms/${machine}`);
            for (const [name, bytes] of files)
                fs.writeFile(`/roms/${machine}/${name}`, bytes);
            if (applet)
                fs.writeFile("/startup.os3kapp", applet);
            if (flash) {
                fs.mkdirTree("/nvram/asneo");
                fs.writeFile("/nvram/asneo/flashnv", flash);
            }
        }],
        onRuntimeInitialized() {
            print(`WASM initialized in ${Math.round(performance.now() - started)} ms.`);
            byId("screen-placeholder").hidden = true;
            byId("runtime-info").hidden = false;
            byId("diagnostics").hidden = false;
            form.hidden = true;
            form.parentElement.classList.add("running");
            restart.hidden = false;
            status.textContent = "Click the display to type.";
            speedTimeout = setTimeout(() => {
                speed.textContent = "No speed samples received";
            }, 5000);
            canvas.focus();
        },
        onMameSpeed(ratio, paused) {
            clearTimeout(speedTimeout);
            const now = performance.now();
            if (now < nextSpeedUpdate)
                return;
            speed.textContent = paused ? "Paused" : `${(100 * ratio).toFixed(1)}%`;
            nextSpeedUpdate = now + 500;
        },
        onAbort(reason) {
            clearTimeout(speedTimeout);
            speed.textContent = "Unavailable";
            byId("diagnostics").hidden = false;
            restart.hidden = false;
            status.textContent = `MAME stopped: ${reason}`;
        },
    };
    const script = document.createElement("script");
    script.src = buildAsset("alphasmartweb.js");
    script.onerror = () => {
        speed.textContent = "Unavailable";
        status.textContent = "Could not load dist/alphasmartweb.js.";
        start.disabled = false;
        start.textContent = "Start emulator";
        model.disabled = false;
    };
    document.body.append(script);
});
