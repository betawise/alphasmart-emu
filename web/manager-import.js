import {inflateLzx} from "./lzx.js";

const limit = 64 * 1024 * 1024;
const decoder = new TextDecoder();

async function cabinetFromZip(bytes) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    const u16 = offset => view.getUint16(offset, true);
    const u32 = offset => view.getUint32(offset, true);
    for (let end = bytes.length - 22; end >= Math.max(0, bytes.length - 65557); end--) {
        if (u32(end) !== 0x06054b50 || end + 22 + u16(end + 20) !== bytes.length)
            continue;
        let entry = u32(end + 16);
        for (let i = 0; i < u16(end + 10); i++) {
            if (u32(entry) !== 0x02014b50)
                break;
            const length = u16(entry + 28);
            const name = decoder.decode(bytes.subarray(entry + 46, entry + 46 + length));
            if (name.split("/").at(-1).toLowerCase() === "data1.cab") {
                const local = u32(entry + 42);
                const size = u32(entry + 24);
                if (u32(local) !== 0x04034b50 || size > limit || (u16(entry + 8) & 1))
                    break;
                const start = local + 30 + u16(local + 26) + u16(local + 28);
                const end = start + u32(entry + 20);
                if (end > bytes.length)
                    throw new Error("Truncated installer ZIP.");
                const payload = bytes.subarray(start, end);
                if (u16(entry + 10) === 0 && payload.length === size)
                    return payload;
                if (u16(entry + 10) !== 8)
                    break;
                const stream = new Blob([payload]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
                const reader = stream.getReader();
                const output = new Uint8Array(size);
                let offset = 0;
                try {
                    for (;;) {
                        const {value, done} = await reader.read();
                        if (done && offset === size)
                            return output;
                        if (done || offset + value.length > size)
                            throw new Error("Installer ZIP cabinet size mismatch.");
                        output.set(value, offset);
                        offset += value.length;
                    }
                } finally {
                    await reader.cancel();
                }
            }
            entry += 46 + length + u16(entry + 30) + u16(entry + 32);
        }
        break;
    }
    throw new Error("This ZIP does not contain a supported Data1.cab.");
}

function extractCabinet(bytes, names) {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    const u16 = offset => view.getUint16(offset, true);
    const u32 = offset => view.getUint32(offset, true);
    const flags = u16(30);
    if (u32(0) !== 0x4643534d || flags & 3 || u32(8) > bytes.length)
        throw new Error("Unsupported Neo Manager cabinet.");
    const reserve = flags & 4;
    const folderTable = reserve ? 40 + u16(36) : 36;
    const folderStride = 8 + (reserve ? bytes[38] : 0);
    const dataReserve = reserve ? bytes[39] : 0;
    const files = new Map();
    let entry = u32(16);
    for (let i = 0; i < u16(28); i++) {
        const end = bytes.indexOf(0, entry + 16);
        if (end < 0)
            throw new Error("Truncated cabinet file table.");
        const name = decoder.decode(bytes.subarray(entry + 16, end)).toLowerCase();
        if (names.includes(name))
            files.set(name, {size: u32(entry), offset: u32(entry + 4), folder: u16(entry + 8)});
        entry = end + 1;
    }

    const folders = new Map();
    return names.map(name => {
        const file = files.get(name);
        if (!file || file.folder >= u16(26))
            throw new Error(`The cabinet does not contain ${name}.`);
        if (!folders.has(file.folder)) {
            const folder = folderTable + file.folder * folderStride;
            let block = u32(folder);
            const count = u16(folder + 4);
            const compression = u16(folder + 6);
            const chunks = [];
            let size = 0, compressed = 0;
            for (let i = 0; i < count; i++) {
                const length = u16(block + 4);
                size += u16(block + 6);
                block += 8 + dataReserve;
                if (block + length > u32(8) || size > limit)
                    throw new Error("Invalid cabinet data block.");
                chunks.push(bytes.subarray(block, block + length));
                compressed += length;
                block += length;
            }
            const payload = new Uint8Array(compressed);
            let index = 0;
            for (const chunk of chunks) {
                payload.set(chunk, index);
                index += chunk.length;
            }
            if ((compression & 15) !== 3)
                throw new Error("Unsupported cabinet compression.");
            folders.set(file.folder, inflateLzx(payload, size, compression >>> 8));
        }
        const folder = folders.get(file.folder);
        if (file.offset + file.size > folder.length)
            throw new Error("Invalid cabinet file extent.");
        return folder.slice(file.offset, file.offset + file.size);
    });
}

export async function importNeoManager(file, names) {
    if (file.size > limit)
        throw new Error("Select a Neo Manager ZIP or CAB under 64 MiB.");
    const bytes = new Uint8Array(await file.arrayBuffer());
    const magic = decoder.decode(bytes.subarray(0, 4));
    if (magic === "MSCF")
        return extractCabinet(bytes, names);
    if (magic.startsWith("PK"))
        return extractCabinet(await cabinetFromZip(bytes), names);
    if (magic.startsWith("MZ"))
        throw new Error("Select the original Neo Manager ZIP or its Data1.cab. The Windows setup.exe is only a launcher.");
    throw new Error("Select the Windows Neo Manager ZIP or Data1.cab. For a Mac installer, select the extracted ROM files.");
}
