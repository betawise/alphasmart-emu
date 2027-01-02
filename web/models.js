// Public model IDs describe hardware, independently of the selected SmallROM.
const system = ["os3kneorom.os3kos", "30ebd3be9da12186b8f8146b251f0e21b95e74ad"];
const neoSmall = ["smallos3kneorom.os3kos", [
    "78a3bcbb81773335f69c8964ff8a114e0d7712cf", // 2012
    "8869de01e75a298b07147b4d1928788a91bf92aa", // 2005
]];

export const models = {
    Neo: {
        wasmId: 2, flashSize: 0x200000, ramSize: 0x80000,
        roms: [neoSmall, system], files: ["ramnv", "flashnv"],
        legacy: ["asmaneo", "asneo1"], firmwareLegacy: ["asmaneo", "asneo1"],
        lockIds: ["Neo"],
    },
    Neo2: {
        wasmId: 0, flashSize: 0x400000, ramSize: 0x80000,
        roms: [neoSmall, system], files: ["ramnv", "flashnv"],
        legacy: ["asmaneo2", "asneo"], firmwareLegacy: ["neo", "asneo", "asmaneo2"],
        lockIds: ["asmaneo2", "asneo"],
    },
    "3000": {
        wasmId: 1, flashSize: 0x100000, ramSize: 0x40000,
        roms: [
            ["smallos3krom.os3kos", "8c3e631e877b85f453f05905036735c89404a308"],
            ["os3krom.os3kos", "7d800836ca69479b9bb05612d138f9c10428a262"],
            ["ks0066_f05.bin", "0196e871584ee5d370856e7307c0f9d1466e3e51"],
        ],
        files: ["nvram", "flash"], legacy: ["asma3k"], firmwareLegacy: ["asma3k"],
        lockIds: ["asma3k"],
    },
};

export function modelId(id) {
    if (Object.hasOwn(models, id)) return id;
    for (const [name, profile] of Object.entries(models))
        if (profile.legacy.includes(id)) return name;
    throw new Error("Expected model Neo, Neo2 or 3000.");
}

export function sessionKeys(id) {
    id = modelId(id);
    return [`${id}:moira-v1`, ...models[id].legacy.flatMap(key => [`${key}:moira-v1`, key])];
}

export function requestSessionLocks(locks, id, useSession) {
    // Hold every historical lock until the session closes.
    const acquire = models[modelId(id)].lockIds.reduceRight(
        (next, key) => () => locks.request(`alphasmart-emu:${key}`, {ifAvailable: true},
            lock => lock ? next() : useSession(false)),
        () => useSession(true));
    return acquire();
}
