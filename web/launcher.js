import {firmwareCache, openSessionCache} from "./firmware-cache.js";
import {importNeoManager} from "./manager-import.js";
import {runBrowser} from "./browser-runtime.js";
import {models} from "./models.js";

// Keep the loader and its WASM payload on the same cache revision.
function buildAsset(name) {
    const url = new URL(`dist/${name}`, import.meta.url);
    url.search = new URL(import.meta.url).search;
    return url.href;
}

const byId = id => document.getElementById(id);
const roms = Object.fromEntries(Object.entries(models).map(([id, profile]) => [id, profile.roms]));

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
const printerControls = byId("printer-controls");
const attachPrinter = byId("attach-printer");
const savePrintout = byId("save-printout");

const saveSession = byId("save-session");
const nvramFiles = Object.fromEntries(Object.entries(models).map(([id, profile]) => [id, profile.files]));

function hasLooseSelection(machine) {
    return roms[machine].some((_, index) => byId(romInputs[index]).files.length > 0);
}

function updateLabels() {
    const machine = byId("machine").value;
    byId("small-name").textContent = roms[machine][0][0];
    byId("system-name").textContent = roms[machine][1][0];
    const neo = machine !== "3000";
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
    byId("flash-size").textContent = models[machine].flashSize / 0x100000;
    byId("lcd-label").hidden = machine !== "3000";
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
    loose.open = model.value === "3000";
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
    if (!(Array.isArray(expectedHash) ? expectedHash : [expectedHash]).includes(hash))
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
                // Never discard a legacy cache merely because this version
                // cannot use it. Explicit Forget is the destructive action.
                continue;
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

const resetSession = byId("reset-session");
resetSession.addEventListener("click", async () => {
    if (start.disabled)
        return;
    const machine = model.value;
    const name = model.selectedOptions[0].textContent;
    if (!window.confirm(`Delete saved RAM and flash for ${name}, including its files, settings, and installed applets?`))
        return;
    start.disabled = true;
    resetSession.disabled = true;
    forget.disabled = true;
    model.disabled = true;
    try {
        const clearSavedSession = async () => {
            const session = await openSessionCache(machine);
            try {
                await session.clear();
            } finally {
                session.close();
            }
        };
        if (navigator.locks) {
            await navigator.locks.request(`alphasmart-emu:${models[machine].lockId}`, {ifAvailable: true}, async lock => {
                if (!lock)
                    throw new Error("Close the emulator for this model in the other tab first.");
                await clearSavedSession();
            });
        } else {
            await clearSavedSession();
        }
        status.textContent = `${name} reset. Start emulator to begin a new session.`;
    } catch (error) {
        status.textContent = `Could not reset the saved session. ${error.message}`;
    } finally {
        model.disabled = false;
        resetSession.disabled = false;
        forget.disabled = false;
        start.disabled = false;
    }
});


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
    const manager = machine !== "3000" && byId("manager").files[0];
    const flashFile = machine !== "3000" && byId("flash").files[0];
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
            if (flashFile.size !== models[machine].flashSize)
                throw new Error(`The ${machine} flash image must be exactly ${models[machine].flashSize / 0x100000} MiB.`);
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

    let savedSession;
    let session;
    let releaseSessionLock;
    let persistenceMessage = flash ? "Temporary session using the supplied flash image." : "";
    if (!persistenceMessage && navigator.locks) {
        try {
            await new Promise((resolve, reject) => {
                navigator.locks.request(`alphasmart-emu:${models[machine].lockId}`, {ifAvailable: true}, lock => {
                    if (!lock)
                        persistenceMessage = "Temporary session. This model is open in another tab.";
                    resolve();
                    if (lock)
                        return new Promise(release => { releaseSessionLock = release; });
                }).catch(reject);
            });
        } catch {
            persistenceMessage = "Browser session storage is unavailable.";
        }
    }

    let persistent = !persistenceMessage;
    if (persistent) {
        try {
            session = await openSessionCache(machine);
            savedSession = await session.load();
        } catch {
            persistent = false;
            session?.close();
            releaseSessionLock?.();
            persistenceMessage = "Browser session storage is unavailable.";
        }
    }

    let defaultApplets;
    if (!savedSession && !flash && !applet && byId("betawise-applets").checked) {
        try {
            const response = await fetch(buildAsset(`${machine}.os3kbundle`));
            if (!response.ok)
                throw new Error(`BetaWise bundle download failed (HTTP ${response.status}).`);
            defaultApplets = new Uint8Array(await response.arrayBuffer());
        } catch (error) {
            session?.close();
            releaseSessionLock?.();
            status.textContent = `Could not load BetaWise applets: ${error.message}`;
            start.disabled = false;
            start.textContent = "Start emulator";
            model.disabled = false;
            return;
        }
    }

    let machineRunning = false;
    async function checkpoint() {
        if (!persistent || !machineRunning)
            return;
        const wasm = window.Module;
        if (!wasm._alpha_checkpoint())
            throw new Error(wasm.UTF8ToString(wasm._alpha_error()));
        const [ram, flash] = nvramFiles[machine];
        const files = {[ram]: wasm.FS.readFile("/ram"), [flash]: wasm.FS.readFile("/flash")};
        await session.save(files);
    }

    function reportSaveError(error) {
        status.textContent = `Could not save session. ${error.message}`;
    }

    saveSession.onclick = async () => {
        saveSession.disabled = true;
        try {
            await checkpoint();
            status.textContent = "Session saved.";
        } catch (error) {
            reportSaveError(error);
        } finally {
            saveSession.disabled = false;
        }
    };
    restart.onclick = async () => {
        restart.disabled = true;
        try {
            await checkpoint();
            location.reload();
        } catch (error) {
            reportSaveError(error);
            restart.disabled = false;
        }
    };
    attachPrinter.onchange = () => {
        const wasm = window.Module;
        if (!wasm._alpha_attach_printer(attachPrinter.checked)) {
            attachPrinter.checked = !attachPrinter.checked;
            status.textContent = wasm.UTF8ToString(wasm._alpha_error());
        }
        canvas.focus();
    };
    savePrintout.onclick = () => {
        const wasm = window.Module;
        const size = wasm._alpha_printer_size();
        if (!size)
            return;
        const data = wasm._alpha_printer_data();
        const bytes = wasm.HEAPU8.slice(data, data + size);
        const url = URL.createObjectURL(new Blob([bytes], {type: "application/octet-stream"}));
        const link = document.createElement("a");
        link.href = url;
        link.download = "alphaword.prn";
        link.click();
        setTimeout(() => URL.revokeObjectURL(url), 1000);
    };
    function saveOnDeparture() {
        void checkpoint().catch(reportSaveError);
    }

    const started = performance.now();
    let nextSpeedUpdate = started;
    let speedTimeout;
    speed.textContent = "Waiting for Moira…";
    status.textContent = "Loading emulator…";
    window.Module = {
        canvas,
        locateFile: buildAsset,
        print,
        printErr: print,
        preRun: [wasm => {
            const fs = wasm.FS;
            for (let index = 0; index < files.length; ++index)
                fs.writeFile(["/small", "/system", "/font"][index], files[index][1]);
            if (applet)
                fs.writeFile("/applets", applet);
            else if (defaultApplets)
                fs.writeFile("/applets", defaultApplets);
            if (flash)
                fs.writeFile("/flash", flash);
            else if (savedSession) {
                fs.writeFile("/ram", savedSession[nvramFiles[machine][0]]);
                fs.writeFile("/flash", savedSession[nvramFiles[machine][1]]);
            }
        }],
        onBoardReady() {
            const wasm = window.Module;
            if (!wasm._alpha_start(models[machine].wasmId, !!savedSession, !!flash)) {
                this.onAbort(wasm.UTF8ToString(wasm._alpha_error()));
                return;
            }
            print(`WASM initialized in ${Math.round(performance.now() - started)} ms.`);
            byId("screen-placeholder").hidden = true;
            byId("runtime-info").hidden = false;
            byId("diagnostics").hidden = false;
            form.hidden = true;
            form.parentElement.classList.add("running");
            restart.hidden = false;
            attachPrinter.checked = false;
            printerControls.hidden = machine === "3000";
            status.textContent = persistenceMessage || "Click the display to type.";
            speedTimeout = setTimeout(() => {
                speed.textContent = "No speed samples received";
            }, 5000);
            canvas.focus();
            runBrowser(wasm, canvas, machine !== "3000",
                ratio => this.onSpeed(ratio, false), reason => this.onAbort(reason),
                machine === "3000" ? null : byId("print-key"));
        },
        onSpeed(ratio, paused) {
            clearTimeout(speedTimeout);
            const now = performance.now();
            if (!machineRunning) {
                machineRunning = true;
                saveSession.hidden = !persistent;
                if (persistent) {
                    document.addEventListener("visibilitychange", () => {
                        if (document.hidden)
                            saveOnDeparture();
                    });
                    window.addEventListener("pagehide", saveOnDeparture);
                }
            }
            if (now < nextSpeedUpdate)
                return;
            speed.textContent = paused ? "Paused" : `${ratio.toFixed(1)}× capacity`;
            nextSpeedUpdate = now + 500;
            if (machine !== "3000")
                savePrintout.disabled = !window.Module._alpha_printer_size();
        },
        onAbort(reason) {
            persistent = false;
            saveSession.hidden = true;
            printerControls.hidden = true;
            clearTimeout(speedTimeout);
            speed.textContent = "Unavailable";
            byId("diagnostics").hidden = false;
            restart.hidden = false;
            status.textContent = `Emulator stopped: ${reason}`;
        },
    };
    const script = document.createElement("script");
    script.src = buildAsset("alphasmartweb.js");
    script.onload = async () => {
        const options = window.Module;
        try {
            window.Module = await window.createAlphaSmart(options);
            options.onBoardReady();
        } catch (error) {
            options.onAbort(error.message);
        }
    };
    script.onerror = () => {
        session?.close();
        releaseSessionLock?.();
        speed.textContent = "Unavailable";
        status.textContent = "Could not load dist/alphasmartweb.js.";
        start.disabled = false;
        start.textContent = "Start emulator";
        model.disabled = false;
    };
    document.body.append(script);
});
