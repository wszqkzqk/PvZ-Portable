'use strict';
globalThis.PvzpZip = (() => {
    const EOCD_SIG = 0x06054b50;
    const EOCD64_LOCATOR_SIG = 0x07064b50;
    const EOCD64_SIG = 0x06064b50;
    const CENTRAL_SIG = 0x02014b50;
    const LOCAL_SIG = 0x04034b50;
    const ZIP64_EXTRA_ID = 0x0001;
    const FLAG_ENCRYPTED = 0x0001;
    const FLAG_UTF8 = 0x0800;
    const U16_MAX = 0xffff;
    const U32_MAX = 0xffffffff;

    const CRC_TABLE = new Uint32Array(256);
    for (let i = 0; i < 256; i++) {
        let c = i;
        for (let bit = 0; bit < 8; bit++)
            c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
        CRC_TABLE[i] = c >>> 0;
    }

    function createCrc32() {
        let crc = U32_MAX;
        return {
            update(bytes) {
                for (let i = 0; i < bytes.length; i++)
                    crc = CRC_TABLE[(crc ^ bytes[i]) & 0xff] ^ (crc >>> 8);
            },
            digest() {
                return (crc ^ U32_MAX) >>> 0;
            },
        };
    }

    function crc32(bytes) {
        const c = createCrc32();
        c.update(bytes);
        return c.digest();
    }

    function requireStreams() {
        if (typeof DecompressionStream !== 'function' || typeof CompressionStream !== 'function')
            throw new Error('This browser cannot handle ZIP archives (requires Safari 16.4+, Chrome 103+, or Firefox 113+).');
    }

    function sanitizePath(name) {
        const parts = [];
        for (const part of name.replace(/\\/g, '/').split('/')) {
            if (!part || part === '.') continue;
            if (part === '..') parts.pop();
            else parts.push(part);
        }
        return parts.join('/');
    }

    function applyZip64Extra(view, entry) {
        let pos = 0;
        while (pos + 4 <= view.byteLength) {
            const id = view.getUint16(pos, true);
            const len = view.getUint16(pos + 2, true);
            pos += 4;
            if (pos + len > view.byteLength) break;
            if (id === ZIP64_EXTRA_ID) {
                let field = pos;
                if (entry.size === U32_MAX) { entry.size = Number(view.getBigUint64(field, true)); field += 8; }
                if (entry.compressedSize === U32_MAX) { entry.compressedSize = Number(view.getBigUint64(field, true)); field += 8; }
                if (entry.localOffset === U32_MAX) { entry.localOffset = Number(view.getBigUint64(field, true)); field += 8; }
                if (entry.disk === U16_MAX) entry.disk = view.getUint32(field, true);
                return;
            }
            pos += len;
        }
        if (entry.size === U32_MAX || entry.compressedSize === U32_MAX || entry.localOffset === U32_MAX)
            throw new Error('Corrupt ZIP: missing ZIP64 extra field');
    }

    async function readDirectory(file) {
        if (file.size < 22) throw new Error('Not a valid ZIP archive');
        const tailLength = Math.min(file.size, 22 + U16_MAX);
        const tailStart = file.size - tailLength;
        const tail = await file.slice(tailStart).arrayBuffer();
        const tailView = new DataView(tail);

        let eocd = -1;
        for (let i = tail.byteLength - 22; i >= 0; i--) {
            if (tailView.getUint32(i, true) === EOCD_SIG && tailView.getUint16(i + 20, true) === tail.byteLength - i - 22) {
                eocd = i;
                break;
            }
        }
        if (eocd < 0) throw new Error('Not a valid ZIP archive');

        const eocdPos = tailStart + eocd;
        let count = tailView.getUint16(eocd + 10, true);
        let cdSize = tailView.getUint32(eocd + 12, true);
        let cdOffset = tailView.getUint32(eocd + 16, true);
        if (tailView.getUint16(eocd + 4, true) !== 0 || tailView.getUint16(eocd + 6, true) !== 0 ||
            tailView.getUint16(eocd + 8, true) !== count)
            throw new Error('Multi-disk ZIP archives are not supported');

        const locatorPos = eocdPos - 20;
        const locator = locatorPos >= 0 ? new DataView(await file.slice(locatorPos, eocdPos).arrayBuffer()) : null;
        let cdEnd = eocdPos;
        if (locator && locator.getUint32(0, true) === EOCD64_LOCATOR_SIG) {
            cdEnd = locatorPos - 56;
            const record = new DataView(await file.slice(cdEnd, locatorPos).arrayBuffer());
            if (record.byteLength < 56 || record.getUint32(0, true) !== EOCD64_SIG ||
                12 + Number(record.getBigUint64(4, true)) !== 56)
                throw new Error('Corrupt ZIP64 archive');
            count = Number(record.getBigUint64(32, true));
            cdSize = Number(record.getBigUint64(40, true));
            cdOffset = Number(record.getBigUint64(48, true));
        }

        // Self-extracting archives may store offsets relative to the ZIP payload after a prepended stub.
        const prefix = cdEnd - cdSize - cdOffset;
        if (prefix < 0) throw new Error('Corrupt ZIP archive');
        cdOffset += prefix;
        const cd = await file.slice(cdOffset, cdOffset + cdSize).arrayBuffer();
        const view = new DataView(cd);
        const decoder = new TextDecoder('utf-8');
        const entries = [];
        let pos = 0;
        for (let i = 0; i < count; i++) {
            if (pos + 46 > view.byteLength || view.getUint32(pos, true) !== CENTRAL_SIG)
                throw new Error('Corrupt ZIP central directory');
            const flags = view.getUint16(pos + 8, true);
            const nameLength = view.getUint16(pos + 28, true);
            const extraLength = view.getUint16(pos + 30, true);
            const commentLength = view.getUint16(pos + 32, true);
            const next = pos + 46 + nameLength + extraLength + commentLength;
            if (next > view.byteLength) throw new Error('Corrupt ZIP central directory');

            const rawName = decoder.decode(new Uint8Array(cd, pos + 46, nameLength));
            const extAttrs = view.getUint32(pos + 38, true);
            const entry = {
                name: sanitizePath(rawName),
                isDirectory: rawName.endsWith('/') || rawName.endsWith('\\') || (extAttrs & 0x10) !== 0,
                flags,
                method: view.getUint16(pos + 10, true),
                crc: view.getUint32(pos + 16, true),
                compressedSize: view.getUint32(pos + 20, true),
                size: view.getUint32(pos + 24, true),
                disk: view.getUint16(pos + 34, true),
                localOffset: view.getUint32(pos + 42, true),
            };
            applyZip64Extra(new DataView(cd, pos + 46 + nameLength, extraLength), entry);
            entry.localOffset += prefix;
            if (entry.disk !== 0) throw new Error('Multi-disk ZIP archives are not supported');
            if (!entry.isDirectory && entry.name) entries.push(entry);
            pos = next;
        }
        return entries;
    }

    async function inflateEntry(file, entry) {
        if (entry.flags & FLAG_ENCRYPTED)
            throw new Error(`Encrypted ZIP entries are not supported: ${entry.name}`);
        if (entry.method !== 0 && entry.method !== 8)
            throw new Error(`Unsupported ZIP compression method ${entry.method}: ${entry.name}`);

        const header = await file.slice(entry.localOffset, entry.localOffset + 30).arrayBuffer();
        const headerView = new DataView(header);
        if (header.byteLength < 30 || headerView.getUint32(0, true) !== LOCAL_SIG)
            throw new Error(`Corrupt ZIP local header: ${entry.name}`);
        const dataStart = entry.localOffset + 30 + headerView.getUint16(26, true) + headerView.getUint16(28, true);
        if (dataStart + entry.compressedSize > file.size)
            throw new Error(`Truncated ZIP entry: ${entry.name}`);

        let stream = file.slice(dataStart, dataStart + entry.compressedSize).stream();
        if (entry.method === 8) stream = stream.pipeThrough(new DecompressionStream('deflate-raw'));

        const crc = createCrc32();
        let size = 0;
        const verifier = new TransformStream({
            transform(chunk, controller) {
                size += chunk.byteLength;
                if (size > entry.size) {
                    controller.error(new Error(`Corrupt ZIP entry (exceeds declared size): ${entry.name}`));
                    return;
                }
                crc.update(chunk);
                controller.enqueue(chunk);
            },
        });
        let blob;
        try {
            blob = await new Response(stream.pipeThrough(verifier)).blob();
        } catch (e) {
            if (size > entry.size) throw e;
            throw new Error(`Corrupt ZIP entry (invalid compressed data): ${entry.name}`);
        }
        if (size !== entry.size || crc.digest() !== entry.crc)
            throw new Error(`Corrupt ZIP entry (size or CRC mismatch): ${entry.name}`);
        return blob;
    }

    async function read(file) {
        requireStreams();
        const entries = await readDirectory(file);
        return entries.map(entry => ({
            name: entry.name,
            blob: () => inflateEntry(file, entry),
            bytes: async () => new Uint8Array(await (await inflateEntry(file, entry)).arrayBuffer()),
        }));
    }

    function dosDateTime(mtime) {
        const d = mtime ? new Date(mtime) : new Date();
        const year = Math.min(2107, Math.max(1980, d.getFullYear())) - 1980;
        return {
            time: (d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1),
            date: (year << 9) | ((d.getMonth() + 1) << 5) | d.getDate(),
        };
    }

    async function deflateRaw(data) {
        const stream = new Blob([data]).stream().pipeThrough(new CompressionStream('deflate-raw'));
        return new Uint8Array(await new Response(stream).arrayBuffer());
    }

    async function write(items) {
        requireStreams();
        if (items.length > U16_MAX) throw new Error('Too many files for a ZIP archive');
        const encoder = new TextEncoder();
        const parts = [];
        const central = [];
        let offset = 0;

        for (const item of items) {
            const data = item.data;
            const name = encoder.encode(item.name);
            const crc = crc32(data);
            let method = 8;
            let payload = await deflateRaw(data);
            if (payload.length >= data.length) {
                method = 0;
                payload = data;
            }
            const { time, date } = dosDateTime(item.mtime);

            const local = new DataView(new ArrayBuffer(30));
            local.setUint32(0, LOCAL_SIG, true);
            local.setUint16(4, 20, true);
            local.setUint16(6, FLAG_UTF8, true);
            local.setUint16(8, method, true);
            local.setUint16(10, time, true);
            local.setUint16(12, date, true);
            local.setUint32(14, crc, true);
            local.setUint32(18, payload.length, true);
            local.setUint32(22, data.length, true);
            local.setUint16(26, name.length, true);
            parts.push(new Uint8Array(local.buffer), name, payload);

            central.push({ name, method, time, date, crc, compressedSize: payload.length, size: data.length, offset });
            offset += 30 + name.length + payload.length;
        }

        const cdOffset = offset;
        for (const e of central) {
            const header = new DataView(new ArrayBuffer(46));
            header.setUint32(0, CENTRAL_SIG, true);
            header.setUint16(4, 20, true);
            header.setUint16(6, 20, true);
            header.setUint16(8, FLAG_UTF8, true);
            header.setUint16(10, e.method, true);
            header.setUint16(12, e.time, true);
            header.setUint16(14, e.date, true);
            header.setUint32(16, e.crc, true);
            header.setUint32(20, e.compressedSize, true);
            header.setUint32(24, e.size, true);
            header.setUint16(28, e.name.length, true);
            header.setUint32(42, e.offset, true);
            parts.push(new Uint8Array(header.buffer), e.name);
            offset += 46 + e.name.length;
        }

        if (offset > U32_MAX) throw new Error('ZIP archive exceeds 4 GiB');
        const eocd = new DataView(new ArrayBuffer(22));
        eocd.setUint32(0, EOCD_SIG, true);
        eocd.setUint16(8, central.length, true);
        eocd.setUint16(10, central.length, true);
        eocd.setUint32(12, offset - cdOffset, true);
        eocd.setUint32(16, cdOffset, true);
        parts.push(new Uint8Array(eocd.buffer));

        return new Blob(parts, { type: 'application/zip' });
    }

    return { read, write };
})();
