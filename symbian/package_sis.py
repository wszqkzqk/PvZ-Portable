#!/usr/bin/env python3
"""
Build a Symbian SIS containing the executable and app registration resources.
"""

from __future__ import annotations

import argparse
import base64
import binascii
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import zlib


REPO_ROOT = Path(__file__).resolve().parent.parent

SIS_UID = 0x10201A7A
PKG_UID = 0xE0005057
APP_UID = 0xE0005056
APP_CAPABILITIES = 0x00018000  # ReadUserData | WriteUserData
TARGET_DEVICES = (
    (0x2003AB64, "Nokia 808 PureView"),
    (0x2003A678, "Symbian Belle"),
    (0x20022E6D, "Symbian^3"),
)


def crc16(data: bytes) -> int:
    return binascii.crc_hqx(data, 0)


def uid_checksum(first_twelve: bytes) -> int:
    return (crc16(first_twelve[1::2]) << 16) | crc16(first_twelve[::2])


def word(v: int) -> bytes:
    return struct.pack("<I", v & 0xFFFFFFFF)


def wide_word(v: int) -> bytes:
    return struct.pack("<Q", v & 0xFFFFFFFFFFFFFFFF)


def half(v: int) -> bytes:
    return struct.pack("<H", v & 0xFFFF)


def sis_field(ftype: int, payload: bytes, in_array: bool = False) -> bytes:
    pad = (-len(payload)) % 4
    prefix = b"" if in_array else word(ftype)
    return prefix + word(len(payload)) + payload + (b"\x00" * pad)


def sis_array(ftype: int, elements: bytes = b"") -> bytes:
    return sis_field(2, word(ftype) + elements)


def sis_string(text: str) -> bytes:
    return sis_field(1, text.encode("utf-16-le"))


def sis_strings(text: str) -> bytes:
    return sis_array(1, sis_field(1, text.encode("utf-16-le"), True))


def sis_compressed(raw_bytes: bytes, compress: bool = True) -> tuple[bytes, int]:
    if compress:
        comp = zlib.compress(raw_bytes, 6)
        payload = word(1) + wide_word(len(raw_bytes)) + comp
        return sis_field(3, payload), len(comp)
    payload = word(0) + wide_word(len(raw_bytes)) + raw_bytes
    return sis_field(3, payload), len(raw_bytes)


ICON_SIZE = 128


def png_chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def downscaled_icon_png(source: Path, size: int) -> bytes:
    """Box-filters an 8-bit RGBA PNG down by an integer factor."""
    data = source.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError(f"{source} is not a PNG file")
    pos, idat, header = 8, bytearray(), None
    while pos < len(data):
        length, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8 : pos + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    if header is None:
        raise RuntimeError(f"{source} has no PNG header")
    width, height, depth, color, _, _, interlace = header
    if (depth, color, interlace) != (8, 6, 0) or width != height or width % size:
        raise RuntimeError(f"{source} must be a square, non-interlaced 8-bit RGBA PNG")

    stride = width * 4
    raw = zlib.decompress(bytes(idat))
    pixels = bytearray(stride * height)
    previous = bytearray(stride)
    for y in range(height):
        kind = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - 4] if x >= 4 else 0
            b = previous[x]
            c = previous[x - 4] if x >= 4 else 0
            if kind == 1:
                line[x] = (line[x] + a) & 0xFF
            elif kind == 2:
                line[x] = (line[x] + b) & 0xFF
            elif kind == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 0xFF
            elif kind == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
        pixels[y * stride : (y + 1) * stride] = line
        previous = line

    # Average premultiplied colour so transparent edges do not darken.
    factor = width // size
    area = factor * factor
    out = bytearray()
    for oy in range(size):
        out.append(0)
        for ox in range(size):
            r = g = b = alpha = 0
            for y in range(oy * factor, (oy + 1) * factor):
                row = y * stride
                for x in range(ox * factor, (ox + 1) * factor):
                    i = row + x * 4
                    pa = pixels[i + 3]
                    r += pixels[i] * pa
                    g += pixels[i + 1] * pa
                    b += pixels[i + 2] * pa
                    alpha += pa
            if alpha:
                out += bytes((r // alpha, g // alpha, b // alpha, (alpha + area // 2) // area))
            else:
                out += b"\0\0\0\0"
    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) +
            png_chunk(b"IDAT", zlib.compress(bytes(out), 9)) + png_chunk(b"IEND", b""))


def icon_svg(source: Path) -> bytes:
    """Wraps the shared application icon in an SVG for the MIF file."""
    encoded = base64.b64encode(downscaled_icon_png(source, ICON_SIZE)).decode("ascii")
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        f'version="1.1" baseProfile="tiny" width="{ICON_SIZE}" height="{ICON_SIZE}" '
        f'viewBox="0 0 {ICON_SIZE} {ICON_SIZE}">\n'
        f'  <image x="0" y="0" width="{ICON_SIZE}" height="{ICON_SIZE}" '
        f'xlink:href="data:image/png;base64,{encoded}"/>\n'
        "</svg>\n"
    ).encode("ascii")


def compile_resources(
    build_dir: Path, sdk_dir: Path, native_tool: Path
) -> tuple[bytes, bytes, bytes]:
    rcomp = sdk_dir / "bin" / "rcomp"
    inc_dir = sdk_dir / "include" / "platform"
    res_src_dir = REPO_ROOT / "symbian" / "resources"
    res_out_dir = build_dir / "resources"
    res_out_dir.mkdir(parents=True, exist_ok=True)

    reg_rsc = res_out_dir / "pvz_portable_reg.rsc"
    loc_rsc = res_out_dir / "pvz_portable_loc.rsc"

    for rss_name, out_rsc in (
        ("pvz_portable_reg.rss", reg_rsc),
        ("pvz_portable_loc.rss", loc_rsc),
    ):
        rss_path = res_src_dir / rss_name
        pp_path = res_out_dir / f"{rss_name}.rpp"
        rsg_path = res_out_dir / f"{rss_name}.rsg"
        subprocess.run(
            [
                str(sdk_dir / "bin" / "clang"),
                "-E",
                "-P",
                "-x",
                "c",
                "-I",
                str(inc_dir),
                str(rss_path),
                "-o",
                str(pp_path),
            ],
            cwd=res_out_dir,
            check=True,
        )
        subprocess.run(
            [str(rcomp), "-u", f"-s{pp_path}", f"-o{out_rsc}", f"-h{rsg_path}"],
            cwd=res_out_dir,
            check=True,
        )

    reg_bytes = reg_rsc.read_bytes()
    loc_bytes = loc_rsc.read_bytes()

    if len(reg_bytes) < 20 or struct.unpack_from("<III", reg_bytes, 0) != (0x101F4A6B, 0x101F8021, APP_UID):
        raise RuntimeError(f"Unexpected registration resource header: {reg_bytes[:16].hex(' ')}")
    if struct.unpack_from("<I", reg_bytes, 12)[0] != uid_checksum(reg_bytes[:12]):
        raise RuntimeError("Registration resource UID checksum mismatch")

    mif_path = res_out_dir / "pvz_portable.mif"
    svg_path = res_out_dir / "pvz_portable.svg"
    svg_path.write_bytes(icon_svg(REPO_ROOT / "icon.png"))
    subprocess.run(
        [
            str(native_tool),
            "svg-mif",
            "--input",
            str(svg_path),
            "--output",
            str(mif_path),
        ],
        check=True,
    )
    return reg_bytes, loc_bytes, mif_path.read_bytes()



def build_sis(entries: list[tuple[str, bytes, int]], compress_files: bool = True) -> bytes:
    version = word(1) + word(0) + word(3)
    date = half(2026) + struct.pack("<BB", 11, 7)
    datetime = sis_field(8, sis_field(6, date) + sis_field(7, b"\x00\x00\x00"))
    vendor = "PvZ-Portable Symbian"
    app_name = "Plants vs. Zombies"

    info = sis_field(
        14,
        sis_field(9, word(PKG_UID))
        + sis_string(vendor)
        + sis_strings(app_name)
        + sis_strings(vendor)
        + sis_field(4, version)
        + datetime
        + b"\x00\x00",
    )

    descriptions = bytearray()
    payloads = bytearray()
    for idx, (target, raw_bytes, cap_bits) in enumerate(entries):
        digest = hashlib.sha1(raw_bytes).digest()
        caps_field = sis_field(41, word(cap_bits)) if cap_bits != 0 else b""
        comp_field, comp_len = sis_compressed(raw_bytes, compress=compress_files)

        file_desc = (
            sis_string(target)
            + sis_string("")
            + caps_field
            + sis_field(25, word(1) + sis_field(37, digest))
            + word(1)  # EInstFileInstall
            + word(0)
            + wide_word(comp_len)
            + wide_word(len(raw_bytes))
            + word(idx)
        )
        descriptions.extend(sis_field(24, file_desc, True))
        payloads.extend(sis_field(32, comp_field, True))

    block = sis_field(28, sis_array(24, bytes(descriptions)) + sis_array(13) + sis_array(26))
    any_device_version = sis_field(5, sis_field(4, word(0) * 3))
    targets = b"".join(
        sis_field(18, sis_field(9, word(uid)) + any_device_version + sis_strings(name), True)
        for uid, name in TARGET_DEVICES
    )
    controller = sis_field(
        13,
        info
        + sis_field(16, sis_array(33))
        + sis_field(15, sis_array(11, sis_field(11, word(1), True)))
        + sis_field(17, sis_array(18, targets) + sis_array(18))
        + sis_field(19, sis_array(20))
        + block
        + sis_field(40, word(0)),
    )
    ctrl_comp, _ = sis_compressed(controller, compress=compress_files)
    data_field = sis_field(30, sis_array(31, sis_field(31, sis_array(32, bytes(payloads)), True)))

    hdr12 = word(SIS_UID) + word(0) + word(PKG_UID)
    header = hdr12 + word(uid_checksum(hdr12))
    contents = sis_field(
        12,
        sis_field(34, half(crc16(ctrl_comp)))
        + sis_field(35, half(crc16(data_field)))
        + ctrl_comp
        + data_field,
    )
    return header + contents


def main() -> int:
    parser = argparse.ArgumentParser(description="Package the Symbian Belle application")
    parser.add_argument("--build-dir", type=Path, default=REPO_ROOT / "build-symbian")
    parser.add_argument("--native-tool", type=Path)
    parser.add_argument("--sdk-dir", type=Path, default=os.environ.get("SYMBIAN_SDK_PREFIX"))
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    args.build_dir = args.build_dir.resolve()
    if args.output is None:
        args.output = args.build_dir / "pvz-portable-symbian-belle.sis"
    if args.sdk_dir is None:
        cache = args.build_dir / "CMakeCache.txt"
        if cache.is_file():
            for line in cache.read_text().splitlines():
                if line.startswith("SYMBIAN_SDK_PREFIX:PATH="):
                    args.sdk_dir = Path(line.partition("=")[2])
                    break
    if args.sdk_dir is None or not (args.sdk_dir / "bin" / "rcomp").is_file():
        parser.error("Set --sdk-dir or SYMBIAN_SDK_PREFIX to the installed SDK")

    exe_path = args.build_dir / "e32" / "pvz-portable.exe"
    if not exe_path.exists():
        raise FileNotFoundError(f"Missing E32 executable: {exe_path}")
    exe_bytes = exe_path.read_bytes()

    native_tool = args.native_tool
    if native_tool is None:
        cache = args.build_dir / "CMakeCache.txt"
        if cache.is_file():
            for line in cache.read_text().splitlines():
                if line.split(":", 1)[0] == "SYMBIAN_NATIVE_CONVERTER":
                    configured = line.partition("=")[2]
                    if configured and not configured.endswith("-NOTFOUND"):
                        native_tool = Path(configured)
                    break
    if native_tool is None:
        native_tool = args.sdk_dir / "bin" / "symbian-native"
    reg_bytes, loc_bytes, mif_bytes = compile_resources(
        args.build_dir, args.sdk_dir.resolve(), native_tool.resolve()
    )

    entries: list[tuple[str, bytes, int]] = [
        ("!:\\sys\\bin\\pvz_portable.exe", exe_bytes, APP_CAPABILITIES),
        ("!:\\private\\10003a3f\\import\\apps\\pvz_portable_reg.rsc", reg_bytes, 0),
        ("!:\\resource\\apps\\pvz_portable_loc.rsc", loc_bytes, 0),
        ("!:\\resource\\apps\\pvz_portable.mif", mif_bytes, 0),
    ]

    print(f"[sis] Packaging {len(entries)} files into {args.output}...")
    sis_bytes = build_sis(entries, compress_files=True)
    args.output.write_bytes(sis_bytes)
    print(f"[sis] Wrote {args.output} ({len(sis_bytes) / 1024 / 1024:.2f} MiB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
