#!/usr/bin/env python3
"""
Prepare a legally obtained PvZ GOTY game's assets for Symbian.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO_ROOT / "build-symbian" / "pvz"
PAK_MAGIC = b"\xc0\x4a\xc0\xba"
PAK_XOR = bytes(value ^ 0xF7 for value in range(256))


def find_exe(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    raise FileNotFoundError(f"Required tool not found on PATH: {name}")


def extract_iso_and_cab(iso_path: Path, work_dir: Path) -> Path:
    seven_z = find_exe("7z")
    tmp_iso = work_dir / "iso"
    tmp_cab = work_dir / "cab"
    tmp_iso.mkdir()
    tmp_cab.mkdir()

    print(f"[assets] Extracting installer from {iso_path}...")
    subprocess.run(
        [seven_z, "e", "-y", f"-o{tmp_iso}", str(iso_path), "installers/PlantsVsZombiesSetup.exe"],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    setup_exe = tmp_iso / "PlantsVsZombiesSetup.exe"
    exe_bytes = setup_exe.read_bytes()
    cab_off = exe_bytes.find(b"MSCF\x00\x00\x00\x00")
    if cab_off < 0:
        raise ValueError("Could not locate the CAB archive in PlantsVsZombiesSetup.exe")
    cab_path = tmp_iso / "payload.cab"
    cab_path.write_bytes(memoryview(exe_bytes)[cab_off:])
    del exe_bytes

    print("[assets] Extracting main.pak and properties/ from CAB...")
    subprocess.run(
        [
            seven_z,
            "x",
            "-y",
            f"-o{tmp_cab}",
            str(cab_path),
            "files/Plants vs. Zombies/main.pak",
            "files/Plants vs. Zombies/properties/*",
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    return tmp_cab / "files" / "Plants vs. Zombies"


def decode_pak(pak_path: Path) -> bytes:
    data = pak_path.read_bytes()
    if data[:4] == PAK_MAGIC.translate(PAK_XOR):
        data = data.translate(PAK_XOR)
    if data[:8] != PAK_MAGIC + bytes(4):
        raise ValueError(f"Unsupported PAK header in {pak_path}")
    return data


def read_pak_entry(data: bytes, target_rel: str) -> bytes:
    pos = 8
    payload_size = 0
    entry = None
    want = target_rel.lower()
    while pos < len(data):
        flags = data[pos]
        pos += 1
        if flags & 0x80:
            break
        if pos == len(data):
            raise ValueError("Truncated PAK table")
        name_length = data[pos]
        pos += 1
        end = pos + name_length
        if end + 12 > len(data):
            raise ValueError("Truncated PAK record")
        name = data[pos:end].decode("utf-8", "replace").replace("\\", "/")
        size = struct.unpack_from("<I", data, end)[0]
        pos = end + 12
        if name.lower() == want:
            entry = (payload_size, size)
        payload_size += size
    else:
        raise ValueError("Missing PAK table terminator")

    if pos + payload_size > len(data):
        raise ValueError("Truncated PAK payload")
    if entry is None:
        raise FileNotFoundError(f"{target_rel} not found inside main.pak")
    offset, size = entry
    return data[pos + offset : pos + offset + size]


def unpack_mo3_header(mo3_bytes: bytes) -> tuple[int, bytes, int]:
    if mo3_bytes[:3] != b"MO3":
        raise ValueError("Invalid MO3 magic")
    ver = mo3_bytes[3]
    uncomp_size = struct.unpack_from("<I", mo3_bytes, 4)[0]
    pos = 12 if ver >= 5 else 8
    out = bytearray([mo3_bytes[pos]])
    pos += 1
    data = 0
    str_off = 0

    def read_ctrl_bit() -> int:
        nonlocal data, pos
        data <<= 1
        carry = 1 if data > 0xFF else 0
        data &= 0xFF
        if data == 0:
            data = mo3_bytes[pos]
            pos += 1
            data = (data << 1) + 1
            carry = 1 if data > 0xFF else 0
            data &= 0xFF
        return carry

    def decode_ctrl_bits(val: int) -> int:
        val += 1
        while True:
            val = (val << 1) + read_ctrl_bit()
            if not read_ctrl_bit():
                return val

    while len(out) < uncomp_size:
        if not read_ctrl_bit():
            out.append(mo3_bytes[pos])
            pos += 1
        else:
            length_adjust = 0
            str_len = decode_ctrl_bits(0) - 3
            if str_len < 0:
                str_len += 1
            else:
                b = mo3_bytes[pos]
                pos += 1
                raw_off = (str_len << 8) | b
                str_len = 0
                str_off = -1 - raw_off
                if str_off < -1280:
                    length_adjust += 1
                length_adjust += 1
                if str_off < -32000:
                    length_adjust += 1
            str_len = (str_len << 1) + read_ctrl_bit()
            str_len = (str_len << 1) + read_ctrl_bit()
            if str_len == 0:
                str_len = decode_ctrl_bits(str_len) + 2
            str_len += length_adjust
            for _ in range(str_len):
                out.append(out[len(out) + str_off])

    if len(out) != uncomp_size:
        raise RuntimeError(f"MO3 unpack size mismatch: {len(out)} != {uncomp_size}")
    return ver, bytes(out), pos


def unpack_mo3_delta_prediction_16bit(chunk: bytes, length: int, num_channels: int = 1) -> list[int]:
    pos = 0
    data = 0

    def read_ctrl_bit() -> int:
        nonlocal data, pos
        data <<= 1
        carry = 1 if data > 0xFF else 0
        data &= 0xFF
        if data == 0:
            data = chunk[pos] if pos < len(chunk) else 0
            pos += 1
            data = (data << 1) + 1
            carry = 1 if data > 0xFF else 0
            data &= 0xFF
        return carry

    def to_i16(u: int) -> int:
        u &= 0xFFFF
        return u - 0x10000 if (u & 0x8000) else u

    dst = [0] * (length * num_channels)
    for chn in range(num_channels):
        dh = 8
        blk_next = 0
        previous = 0
        idx = chn
        for _ in range(length):
            val = 0
            if dh < 5:
                while True:
                    val = ((val << 1) + read_ctrl_bit()) & 0xFFFF
                    val = ((val << 1) + read_ctrl_bit()) & 0xFFFF
                    if not read_ctrl_bit():
                        break
            else:
                while True:
                    val = ((val << 1) + read_ctrl_bit()) & 0xFFFF
                    if not read_ctrl_bit():
                        break
            cl = dh
            while cl > 0:
                val = ((val << 1) + read_ctrl_bit()) & 0xFFFF
                cl -= 1

            cl = 1
            if val >= 4:
                cl = 15
                while cl > 1 and ((1 << cl) & val) == 0:
                    cl -= 1
            dh = (dh + cl) >> 1

            carry = val & 1
            val >>= 1
            if carry == 0:
                val = (~val) & 0xFFFF
            delta = to_i16(val)
            sample = to_i16(val + (blk_next & 0xFFFF))
            dst[idx] = sample
            idx += num_channels
            blk_next = (sample * 2) + (delta >> 1) - previous
            if blk_next > 32767:
                blk_next = 32767
            elif blk_next < -32768:
                blk_next = -32768
            previous = sample
    return dst


def decode_ogg_pcm16(ffmpeg_bin: str, chunk: bytes) -> list[int]:
    proc = subprocess.run(
        [ffmpeg_bin, "-v", "error", "-f", "ogg", "-i", "pipe:0", "-f", "s16le", "-ac", "1", "pipe:1"],
        input=chunk,
        capture_output=True,
        check=True,
    )
    count = len(proc.stdout) // 2
    return list(struct.unpack_from(f"<{count}h", proc.stdout, 0))


def convert_envelope(chunk: bytes, offset: int) -> tuple[bytes, int, int, int, int, int]:
    # struct MO3Envelope: flags, numNodes, sustainStart, sustainEnd, loopStart, loopEnd, points[25][2] int16
    env_flags, num_nodes, sus_start, _sus_end, loop_start, loop_end = struct.unpack_from("<BBBBBB", chunk, offset)
    pts_off = offset + 6
    n = min(num_nodes, 12)
    pts = bytearray(48)
    for ev in range(n):
        tick, val = struct.unpack_from("<hh", chunk, pts_off + ev * 4)
        val = max(0, min(64, val))
        struct.pack_into("<HH", pts, ev * 4, max(0, tick) & 0xFFFF, val & 0xFFFF)
    xm_type = env_flags & 0x07
    if n == 0:
        xm_type &= ~1
    return bytes(pts), n, sus_start, loop_start, loop_end, xm_type


def pack_xm_pattern(cells: list[list[tuple[int, int, int, int, int]]]) -> bytes:
    out = bytearray()
    for row in cells:
        for note, ins, vol, fx, param in row:
            if note == 0 and ins == 0 and vol == 0 and fx == 0 and param == 0:
                out.append(0x80)
                continue
            if note and ins and vol and fx and param:
                out.extend((note, ins, vol, fx, param))
                continue
            mask = 0x80
            buf = bytearray()
            if note:
                mask |= 0x01
                buf.append(note)
            if ins:
                mask |= 0x02
                buf.append(ins)
            if vol:
                mask |= 0x04
                buf.append(vol)
            if fx:
                mask |= 0x08
                buf.append(fx)
            if param:
                mask |= 0x10
                buf.append(param)
            out.append(mask)
            out.extend(buf)
    return bytes(out)


def pcm16_to_xm_delta16(samples16: list[int], target_len: int) -> bytes:
    """Encodes XM 16-bit delta sample data, padding or truncating to target_len frames.

    libopenmpt mixes the MO3 with a sample pre-amp of 52 and XM files with 48,
    so the XM plays about 0.7 dB quieter. Scaling the samples instead would
    clip the loudest drums.
    """
    if target_len <= 0:
        return b""
    out = bytearray(target_len * 2)
    prev = 0
    avail = len(samples16)
    for i in range(target_len):
        sample = samples16[i] if i < avail else 0
        struct.pack_into("<H", out, i * 2, (sample - prev) & 0xFFFF)
        prev = sample
    return bytes(out)


def convert_mo3_to_xm(mo3_bytes: bytes, xm_dest: Path) -> None:
    ffmpeg_bin = find_exe("ffmpeg")
    ver, hdr_chunk, sample_stream_pos = unpack_mo3_header(mo3_bytes)
    print(f"[mo3] Unpacked MO3 v{ver}: header={len(hdr_chunk)} B, samples offset={sample_stream_pos}")

    p = 0
    song_end = hdr_chunk.index(0, p)
    song_name = hdr_chunk[p:song_end]
    p = song_end + 1
    msg_end = hdr_chunk.index(0, p)
    p = msg_end + 1

    (
        nchn,
        nord,
        rst,
        npat,
        ntrk,
        nins,
        nsmp,
        spd,
        tempo,
        flags,
        _gvol,
        _pansep,
        _smpvol,
    ) = struct.unpack_from("<BHHHHHHBBIBBb", hdr_chunk, p)
    p += 422

    if (flags & (0x0002 | 0x0008 | 0x0080 | 0x0100)) != 0:
        raise RuntimeError(f"Expected XM-type MO3, got flags={flags:#x}")

    orders = hdr_chunk[p : p + nord]
    p += nord
    pat_tracks = struct.unpack_from(f"<{npat * nchn}H", hdr_chunk, p)
    p += npat * nchn * 2
    pat_rows = struct.unpack_from(f"<{npat}H", hdr_chunk, p)
    p += npat * 2

    tracks: list[bytes] = []
    for _ in range(ntrk):
        tlen = struct.unpack_from("<I", hdr_chunk, p)[0]
        p += 4
        tracks.append(hdr_chunk[p : p + tlen])
        p += tlen

    # Parse instruments
    instruments = []
    for _ in range(nins):
        iend = hdr_chunk.index(0, p)
        iname = hdr_chunk[p:iend]
        p = iend + 1
        if ver >= 5:
            p = hdr_chunk.index(0, p) + 1
        ins_raw = hdr_chunk[p : p + 826]
        p += 826

        # struct MO3Instrument: flags(4), sampleMap[120][2](480), volEnv(106), panEnv(106), pitchEnv(106),
        # vibrato(type,sweep,depth,rate)(4), fadeOut(2), midi...(4), globalVol(1), panning(2), ...
        smap = struct.unpack_from("<240H", ins_raw, 4)
        note_samples = [smap[k * 2 + 1] for k in range(96)]
        vol_pts, v_n, v_sus, v_lps, v_lpe, v_type = convert_envelope(ins_raw, 484)
        pan_pts, p_n, p_sus, p_lps, p_lpe, p_type = convert_envelope(ins_raw, 484 + 106)
        vib_type, vib_sweep, vib_depth, vib_rate, fadeout = struct.unpack_from("<BBBBH", ins_raw, 484 + 318)
        instruments.append(
            {
                "name": iname,
                "note_samples": note_samples,
                "vol_env": (vol_pts, v_n, v_sus, v_lps, v_lpe, v_type),
                "pan_env": (pan_pts, p_n, p_sus, p_lps, p_lpe, p_type),
                "vib": (vib_type, vib_sweep, vib_depth, vib_rate),
                "fadeout": fadeout,
            }
        )

    # Parse samples
    samples = []
    spos = sample_stream_pos
    for _ in range(nsmp):
        send = hdr_chunk.index(0, p)
        sname = hdr_chunk[p:send]
        p = send + 1
        if ver >= 5:
            p = hdr_chunk.index(0, p) + 1
        (
            freq,
            tr,
            dvol,
            pan,
            slen,
            ls,
            le,
            sflags,
            _vt,
            _vs,
            _vd,
            _vr,
            ins_owner,
            _ss,
            _se,
            csz,
            ed,
        ) = struct.unpack_from("<IbBHIIIHBBBBBIIiH", hdr_chunk, p)
        p += 41
        if ver >= 5 and (sflags & 0x7000) == 0x7000:
            p += 2

        comp = sflags & 0xF000
        chunk = b""
        if csz > 0:
            chunk = mo3_bytes[spos : spos + csz]
            spos += csz
        samples.append(
            {
                "name": sname,
                "freq": freq,
                "tr": tr,
                "dvol": min(64, dvol),
                "pan": 128 if pan > 255 else pan,
                "len": slen,
                "ls": ls,
                "le": le,
                "sflags": sflags,
                "ins_owner": ins_owner,  # 1-based instrument index in XM
                "csz": csz,
                "ed": ed,
                "comp": comp,
                "chunk": chunk,
            }
        )

    # Decode compressed samples in parallel for Ogg chunks
    ogg_indices = [i for i, s in enumerate(samples) if s["len"] > 0 and s["comp"] == 0x3000 and s["csz"] > 0]
    print(f"[mo3] Decoding {len(ogg_indices)} Ogg samples + delta-prediction samples...")
    decoded_pcm16: list[bytes] = [b""] * nsmp

    def decode_ogg_task(idx: int) -> tuple[int, bytes]:
        smp = samples[idx]
        pcm16 = decode_ogg_pcm16(ffmpeg_bin, smp["chunk"])
        # Note: OpenMPT skips encoderDelay bytes if needed; Ogg Vorbis MO3 samples here have ed=0.
        return idx, pcm16_to_xm_delta16(pcm16, smp["len"])

    with ThreadPoolExecutor(max_workers=8) as pool:
        for idx, pcm16 in pool.map(decode_ogg_task, ogg_indices):
            decoded_pcm16[idx] = pcm16

    for idx, smp in enumerate(samples):
        if smp["len"] == 0 or smp["comp"] == 0x3000:
            continue
        if smp["comp"] == 0x4000 and smp["sflags"] & 1:
            pcm16 = unpack_mo3_delta_prediction_16bit(smp["chunk"], smp["len"], 1)
            decoded_pcm16[idx] = pcm16_to_xm_delta16(pcm16, smp["len"])
        elif smp["comp"] == 0 and len(smp["chunk"]) == 0:
            decoded_pcm16[idx] = b"\x00" * (smp["len"] * 2)
        else:
            raise RuntimeError(f"Unsupported sample {idx}: comp={smp['comp']:#x} flags={smp['sflags']:#x}")

    # Group samples per instrument (1..nins)
    ins_sample_lists: list[list[int]] = [[] for _ in range(nins)]
    for idx, smp in enumerate(samples):
        owner = smp["ins_owner"]
        if 1 <= owner <= nins:
            ins_sample_lists[owner - 1].append(idx)

    # Build XM binary
    xm = bytearray()
    xm.extend(b"Extended Module: ")
    sname_pad = (song_name[:20]).ljust(20, b"\x00")
    xm.extend(sname_pad)
    xm.append(0x1A)
    xm.extend(b"PvZ-Portable MO3-XM ".ljust(20, b" "))
    xm.extend(struct.pack("<HI", 0x0104, 276))
    order_table = bytearray(256)
    order_table[: min(256, len(orders))] = orders[:256]
    xm.extend(
        struct.pack(
            "<HHHHHHHH",
            nord,
            min(rst, max(0, nord - 1)),
            nchn,
            npat,
            nins,
            1 if (flags & 1) else 0,
            spd if spd else 6,
            tempo if tempo else 125,
        )
    )
    xm.extend(order_table)

    # Encode patterns
    fx_map = {
        0x03: 0,   # Arpeggio
        0x04: 1,   # Porta up
        0x05: 2,   # Porta down
        0x06: 3,   # Tone porta
        0x07: 4,   # Vibrato
        0x0A: 7,   # Tremolo
        0x0B: 8,   # Panning
        0x0C: 9,   # Sample offset
        0x0D: 10,  # Volume slide
        0x0E: 11,  # Position jump
        0x10: 13,  # Pattern break (MO3 stores XM Dxx BCD value directly)
        0x11: 14,  # Extended
        0x13: 27,  # Tremor
        0x16: 16,  # Global volume
        0x17: 17,  # Global volume slide
        0x18: 20,  # Key off
        0x19: 21,  # Set envelope position
        0x1A: 25,  # Panning slide
        0x1C: 27,  # Retrig
    }

    for pat in range(npat):
        num_rows = pat_rows[pat]
        grid = [[[0, 0, 0, 0, 0] for _ in range(nchn)] for _ in range(num_rows)]
        for chn in range(nchn):
            t_idx = pat_tracks[pat * nchn + chn]
            if t_idx >= ntrk:
                continue
            trk = tracks[t_idx]
            tp = 0
            row = 0
            while row < num_rows and tp < len(trk):
                b = trk[tp]
                tp += 1
                if b == 0:
                    break
                nc = b & 0x0F
                rep = b >> 4
                note = ins = vol = fx = param = 0
                for _ in range(nc):
                    cmd, val = trk[tp], trk[tp + 1]
                    tp += 2
                    if cmd == 0x01:
                        if val == 0xFF:
                            note = 97
                        elif val < 96:
                            note = val + 1
                    elif cmd == 0x02:
                        ins = val + 1
                    elif cmd == 0x06:
                        if vol == 0 and (val & 0x0F) == 0:
                            vol = 0xF0 + (val >> 4)
                        else:
                            fx, param = 3, val
                    elif cmd == 0x0B:
                        if vol == 0 and (val & 0x0F) == 0:
                            vol = 0xC0 + (val >> 4)
                        else:
                            fx, param = 8, val
                    elif cmd == 0x0F:
                        if vol == 0 and val <= 64:
                            vol = 0x10 + val
                        else:
                            fx, param = 12, val
                    elif cmd == 0x12:
                        fx, param = 15, val
                    elif cmd == 0x14:
                        vol = (0x70 + (val >> 4)) if (val & 0xF0) else (0x60 + (val & 0x0F))
                    elif cmd == 0x15:
                        vol = (0x90 + (val >> 4)) if (val & 0xF0) else (0x80 + (val & 0x0F))
                    elif cmd == 0x1B:
                        vol = (0xE0 + (val >> 4)) if (val & 0xF0) else (0xD0 + (val & 0x0F))
                    elif cmd == 0x1D:
                        fx, param = 33, 0x10 | (val & 0x0F)
                    elif cmd == 0x1E:
                        fx, param = 33, 0x20 | (val & 0x0F)
                    elif cmd == 0x1F:
                        vol = 0xA0 + (val & 0x0F)
                    elif cmd == 0x20:
                        vol = 0xB0 + (val & 0x0F)
                    elif cmd in fx_map:
                        fx, param = fx_map[cmd], val

                target = min(num_rows, row + rep)
                while row < target:
                    grid[row][chn] = [note, ins, vol, fx, param]
                    row += 1

        packed = pack_xm_pattern(grid)
        xm.extend(struct.pack("<IBHH", 9, 0, num_rows, len(packed)))
        xm.extend(packed)

    # Encode instruments + sample headers + 16-bit delta PCM
    for ins_idx, ins in enumerate(instruments):
        s_indices = ins_sample_lists[ins_idx]
        ns = len(s_indices)
        iname = ins["name"][:22].ljust(22, b"\x00")
        if ns == 0:
            # 29-byte minimal XM instrument header
            xm.extend(struct.pack("<I22sBH", 29, iname, 0, 0))
            continue

        # Map global sample index -> local instrument sub-sample index
        g_to_l = {g: l for l, g in enumerate(s_indices)}
        smap96 = bytearray([g_to_l.get(g, 0xFF) for g in ins["note_samples"]])
        v_pts, v_n, v_sus, v_lps, v_lpe, v_type = ins["vol_env"]
        p_pts, p_n, p_sus, p_lps, p_lpe, p_type = ins["pan_env"]
        vib_t, vib_sw, vib_dp, vib_rt = ins["vib"]

        xm.extend(struct.pack("<I22sBHI", 263, iname, 0, ns, 40))
        xm.extend(smap96)
        xm.extend(v_pts)
        xm.extend(p_pts)
        xm.extend(
            struct.pack(
                "<BBBBBBBBBBBBBBH",
                v_n,
                p_n,
                v_sus,
                v_lps,
                v_lpe,
                p_sus,
                p_lps,
                p_lpe,
                v_type,
                p_type,
                vib_t,
                vib_sw,
                vib_dp,
                vib_rt,
                ins["fadeout"],
            )
        )
        xm.extend(b"\x00" * 22)  # Reserved padding to make total instrument header size = 263

        for g_idx in s_indices:
            smp = samples[g_idx]
            slen = smp["len"]
            ls = min(smp["ls"], slen) if slen > 0 else 0
            le = min(smp["le"], slen) if slen > 0 else 0
            ll = max(0, le - ls) if (smp["sflags"] & 0x30) and le > ls else 0
            stype = 0x10  # 16-bit sample data; lengths and loops are in bytes.
            if ll > 0:
                stype |= 2 if (smp["sflags"] & 0x20) else 1
            finetune = (smp["freq"] & 0xFF) - 128
            relnote = smp["tr"]
            xm_sname = smp["name"][:22].ljust(22, b"\x00")
            xm.extend(
                struct.pack(
                    "<IIIBbBBbB22s",
                    slen * 2,
                    ls * 2,
                    ll * 2,
                    smp["dvol"],
                    max(-128, min(127, finetune)),
                    stype,
                    smp["pan"],
                    max(-128, min(127, relnote)),
                    0,
                    xm_sname,
                )
            )

        for g_idx in s_indices:
            xm.extend(decoded_pcm16[g_idx])

    xm_dest.parent.mkdir(parents=True, exist_ok=True)
    xm_dest.write_bytes(xm)
    print(f"[mo3] Wrote {xm_dest} ({len(xm) / 1024 / 1024:.2f} MiB)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Prepare your own PvZ GOTY assets for Symbian")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--game-dir", type=Path, help="installed PC game folder")
    source.add_argument("--iso", type=Path, help="PopCap GOTY disc image")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="new folder (default: build-symbian/pvz)")
    args = parser.parse_args()

    # Stage on the same filesystem and publish the folder only after conversion.
    output = args.out.absolute()
    if output.exists() or output.is_symlink():
        parser.error(f"{output} already exists. Choose a new folder with --out.")
    output.parent.mkdir(parents=True, exist_ok=True)

    try:
        with TemporaryDirectory(prefix=".pvz-assets-", dir=output.parent) as temp:
            work = Path(temp)
            game_dir = args.game_dir if args.iso is None else extract_iso_and_cab(args.iso.resolve(), work)
            pak_data = decode_pak(game_dir / "main.pak")
            mo3_data = read_pak_entry(pak_data, "sounds/mainmusic.mo3")

            staged = work / "pvz"
            shutil.copytree(game_dir / "properties", staged / "properties")
            shutil.copy2(game_dir / "main.pak", staged / "main.pak")
            del pak_data
            convert_mo3_to_xm(mo3_data, staged / "sounds" / "mainmusic.xm")
            staged.rename(output)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"[assets] {error}\n")

    print(f"[assets] Copy the contents of {output} to /pvz on the game's installation drive.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
