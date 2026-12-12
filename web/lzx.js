// Microsoft LZX, as used by the Neo Manager cabinet.
class BitReader {
    constructor(bytes) {
        this.bytes = bytes;
        this.bit = 0;
    }

    read(count) {
        let value = 0;
        for (let remaining = count; remaining;) {
            const offset = (this.bit >>> 4) * 2;
            if (offset + 1 >= this.bytes.length)
                throw new Error("Truncated LZX stream.");
            const used = this.bit & 15;
            const take = Math.min(remaining, 16 - used);
            const word = this.bytes[offset] | (this.bytes[offset + 1] << 8);
            value = (value << take) | ((word >>> (16 - used - take)) & ((1 << take) - 1));
            this.bit += take;
            remaining -= take;
        }
        return value;
    }

    align() {
        this.bit = (this.bit + 15) & ~15;
    }

    byte() {
        if (this.bit >= this.bytes.length * 8)
            throw new Error("Truncated LZX stream.");
        const value = this.bytes[this.bit >>> 3];
        this.bit += 8;
        return value;
    }
}

function tree(lengths) {
    const counts = new Uint32Array(17);
    const first = new Uint32Array(17);
    const starts = new Uint32Array(17);
    for (const length of lengths)
        if (length)
            counts[length]++;
    for (let bits = 1; bits <= 16; bits++) {
        first[bits] = (first[bits - 1] + counts[bits - 1]) * 2;
        starts[bits] = starts[bits - 1] + counts[bits - 1];
        if (first[bits] + counts[bits] > 2 ** bits)
            throw new Error("Invalid LZX Huffman tree.");
    }
    const symbols = [];
    const cursor = starts.slice();
    lengths.forEach((length, index) => {
        if (length)
            symbols[cursor[length]++] = index;
    });
    return reader => {
        let code = 0;
        for (let bits = 1; bits <= 16; bits++) {
            code = code * 2 + reader.read(1);
            const offset = code - first[bits];
            if (offset >= 0 && offset < counts[bits])
                return symbols[starts[bits] + offset];
        }
        throw new Error("Invalid LZX Huffman symbol.");
    };
}

function readLengths(reader, lengths, start, end) {
    const pretree = tree(Array.from({length: 20}, () => reader.read(4)));
    for (let index = start; index < end;) {
        const code = pretree(reader);
        if (code < 17) {
            lengths[index] = (lengths[index] - code + 17) % 17;
            index++;
            continue;
        }
        const count = code === 17 ? reader.read(4) + 4
            : code === 18 ? reader.read(5) + 20 : reader.read(1) + 4;
        const length = code === 19 ? (lengths[index] - pretree(reader) + 17) % 17 : 0;
        if (index + count > end)
            throw new Error("Invalid LZX code length run.");
        lengths.fill(length, index, index + count);
        index += count;
    }
}

export function inflateLzx(bytes, size, windowBits) {
    if (windowBits < 15 || windowBits > 21)
        throw new Error("Unsupported CAB LZX window.");
    const reader = new BitReader(bytes);
    const intelSize = reader.read(1) ? reader.read(16) * 65536 + reader.read(16) : 0;
    const slotCount = windowBits === 21 ? 50 : windowBits === 20 ? 42 : windowBits * 2;
    const extra = Array.from({length: slotCount}, (_, i) => Math.max(0, Math.min(17, (i >>> 1) - 1)));
    const bases = [0];
    for (const bits of extra)
        bases.push(bases.at(-1) + 2 ** bits);
    const mainLengths = new Uint8Array(256 + 8 * slotCount);
    const lengthLengths = new Uint8Array(249);
    const out = new Uint8Array(size);
    let offsets = [1, 1, 1];
    let blockType, blockSize, blockEnd = 0;
    let main, length, aligned;
    let position = 0;
    while (position < size) {
        if (position && position % 32768 === 0)
            reader.align();
        if (position === blockEnd) {
            if (blockType === 3 && blockSize % 2)
                reader.byte();
            blockType = reader.read(3);
            blockSize = reader.read(16) * 256 + reader.read(8);
            blockEnd += blockSize;
            if (!blockSize || blockType < 1 || blockType > 3)
                throw new Error("Invalid LZX block.");
            if (blockType === 3) {
                // Uncompressed blocks always advance to the next word.
                reader.bit += 1;
                reader.align();
                offsets = Array.from({length: 3}, () =>
                    reader.byte() + reader.byte() * 256 + reader.byte() * 65536 + reader.byte() * 16777216);
            } else {
                if (blockType === 2)
                    aligned = tree(Array.from({length: 8}, () => reader.read(3)));
                readLengths(reader, mainLengths, 0, 256);
                readLengths(reader, mainLengths, 256, mainLengths.length);
                main = tree(mainLengths);
                readLengths(reader, lengthLengths, 0, lengthLengths.length);
                length = tree(lengthLengths);
            }
        }

        if (blockType === 3) {
            out[position++] = reader.byte();
            continue;
        }
        const symbol = main(reader);
        if (symbol < 256) {
            out[position++] = symbol;
            continue;
        }
        const slot = (symbol - 256) >>> 3;
        const primary = (symbol - 256) & 7;
        const count = 2 + primary + (primary === 7 ? length(reader) : 0);
        let offset = offsets[slot];
        if (slot < 3) {
            offsets[slot] = offsets[0];
        } else {
            const bits = extra[slot];
            offset = bases[slot] - 2;
            offset += blockType === 2 && bits >= 3
                ? reader.read(bits - 3) * 8 + aligned(reader) : reader.read(bits);
            offsets[2] = offsets[1];
            offsets[1] = offsets[0];
        }
        offsets[0] = offset;
        if (offset <= 0 || offset > position || offset > 2 ** windowBits ||
            position + count > Math.min(size, blockEnd, (Math.floor(position / 32768) + 1) * 32768))
            throw new Error("Invalid LZX match.");
        for (let i = 0; i < count; i++, position++)
            out[position] = out[position - offset];
    }
    if (intelSize) {
        const view = new DataView(out.buffer);
        for (let frame = 0; frame < Math.min(size, 32768 * 32768); frame += 32768) {
            const end = Math.min(frame + 32768, size) - 10;
            for (let index = frame; index < end; index++) {
                if (out[index] !== 0xe8)
                    continue;
                const address = view.getInt32(index + 1, true);
                if (address >= -index && address < intelSize)
                    view.setInt32(index + 1, address >= 0 ? address - index : address + intelSize, true);
                index += 4;
            }
        }
    }
    return out;
}
