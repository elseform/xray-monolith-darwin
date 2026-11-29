#!/usr/bin/env python3
"""Pack directories into X-Ray .db archives; also exposes archive reader/writer APIs.

Pure Python standard library. Supports LTX filters, store/fast/strong compression,
Windows text normalization and deterministic volume splitting.
"""

from __future__ import annotations

import argparse
import fnmatch
import mmap
import os
import struct
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Iterable, Iterator


CFS_COMPRESS_MARK = 1 << 31
CHUNK_TABLE = 1
CHUNK_HEADER = 666


class ArchiveError(ValueError):
    """The archive is malformed or uses an unsupported feature."""


@dataclass(frozen=True)
class Member:
    """One archive table entry. `name` keeps the stored spelling and separators."""

    name: str
    size_real: int
    size_compressed: int
    crc: int
    offset: int

    @property
    def key(self) -> str:
        """Engine lookup key: lowercase, forward slashes."""
        return self.name.replace("\\", "/").casefold()

    @property
    def compressed(self) -> bool:
        return self.size_real != self.size_compressed


# --------------------------------------------------------------------------- LZ-Huffman (chunk compression)

_N = 4096
_F = 60
_THRESHOLD = 2
_N_CHAR = 256 - _THRESHOLD + _F
_T = _N_CHAR * 2 - 1
_R = _T - 1
_MAX_FREQ = 0x4000

# Okumura position-code tables (LzHuf.cpp: p_len, p_code). The decoding tables are derived from them.
_P_LEN = bytes(
    [3, 4, 4, 4, 5, 5, 5, 5]
    + [5, 5, 5, 5, 6, 6, 6, 6]
    + [6] * 8
    + [7] * 24
    + [8] * 16
)
_P_CODE = bytes(
    [0x00, 0x20, 0x30, 0x40, 0x50, 0x58, 0x60, 0x68]
    + [0x70, 0x78, 0x80, 0x88, 0x90, 0x94, 0x98, 0x9C]
    + [0xA0, 0xA4, 0xA8, 0xAC, 0xB0, 0xB4, 0xB8, 0xBC]
    + [0xC0, 0xC2, 0xC4, 0xC6, 0xC8, 0xCA, 0xCC, 0xCE]
    + [0xD0, 0xD2, 0xD4, 0xD6, 0xD8, 0xDA, 0xDC, 0xDE]
    + [0xE0, 0xE2, 0xE4, 0xE6, 0xE8, 0xEA, 0xEC, 0xEE]
    + [0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7]
    + [0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF]
)


def _build_decode_tables() -> tuple[bytes, bytes]:
    d_code = bytearray(256)
    d_len = bytearray(256)
    for index in range(64):
        start = _P_CODE[index]
        length = _P_LEN[index]
        for value in range(start, start + (1 << (8 - length))):
            d_code[value] = index
            d_len[value] = length
    return bytes(d_code), bytes(d_len)


_D_CODE, _D_LEN = _build_decode_tables()


def lzhuf_decompress(data: bytes) -> bytes:
    """Decode a `_decompressLZ` stream: `u32 size` followed by the Huffman/LZ bit stream."""
    if len(data) < 4:
        raise ArchiveError("LZ stream shorter than its size field")
    total = struct.unpack_from("<I", data, 0)[0]
    if total == 0:
        return b""

    freq = [0] * (_T + 1)
    prnt = [0] * (_T + _N_CHAR + 1)
    son = [0] * _T

    for i in range(_N_CHAR):
        freq[i] = 1
        son[i] = i + _T
        prnt[i + _T] = i
    i, j = 0, _N_CHAR
    while j <= _R:
        freq[j] = freq[i] + freq[i + 1]
        son[j] = i
        prnt[i] = prnt[i + 1] = j
        i += 2
        j += 1
    freq[_T] = 0xFFFF
    prnt[_R] = 0

    position = 4
    end = len(data)
    getbuf = 0
    getlen = 0

    def refill() -> None:
        nonlocal getbuf, getlen, position
        while getlen <= 8:
            value = data[position] if position < end else 0
            position += 1
            getbuf |= value << (8 - getlen)
            getlen += 8

    def reconstruct() -> None:
        j = 0
        for i in range(_T):
            if son[i] >= _T:
                freq[j] = (freq[i] + 1) // 2
                son[j] = son[i]
                j += 1
        i = 0
        for j in range(_N_CHAR, _T):
            k = i + 1
            f = freq[j] = freq[i] + freq[k]
            k = j - 1
            while f < freq[k]:
                k -= 1
            k += 1
            length = j - k
            freq[k + 1:k + 1 + length] = freq[k:k + length]
            freq[k] = f
            son[k + 1:k + 1 + length] = son[k:k + length]
            son[k] = i
            i += 2
        for i in range(_T):
            k = son[i]
            if k >= _T:
                prnt[k] = i
            else:
                prnt[k] = prnt[k + 1] = i

    def update(c: int) -> None:
        if freq[_R] == _MAX_FREQ:
            reconstruct()
        c = prnt[c + _T]
        while True:
            freq[c] += 1
            k = freq[c]
            if k > freq[c + 1]:
                l = c + 1
                while True:
                    l += 1
                    if not k > freq[l]:
                        break
                l -= 1
                freq[c] = freq[l]
                freq[l] = k
                i = son[c]
                prnt[i] = l
                if i < _T:
                    prnt[i + 1] = l
                j = son[l]
                son[l] = i
                prnt[j] = c
                if j < _T:
                    prnt[j + 1] = c
                son[c] = j
                c = l
            c = prnt[c]
            if c == 0:
                break

    text = bytearray(b"\x20" * (_N + _F))
    r = _N - _F
    out = bytearray()
    while len(out) < total:
        c = son[_R]
        while c < _T:
            refill()
            bit = (getbuf & 0x8000) >> 15
            getbuf = (getbuf << 1) & 0xFFFFFFFF
            getlen -= 1
            c = son[c + bit]
        c -= _T
        update(c)
        if c < 256:
            out.append(c)
            text[r] = c
            r = (r + 1) & (_N - 1)
        else:
            refill()
            i = (getbuf & 0xFF00) >> 8
            getbuf = (getbuf << 8) & 0xFFFFFFFF
            getlen -= 8
            base = _D_CODE[i] << 6
            extra = _D_LEN[i] - 2
            for _ in range(extra):
                refill()
                bit = (getbuf & 0x8000) >> 15
                getbuf = (getbuf << 1) & 0xFFFFFFFF
                getlen -= 1
                i = (i << 1) + bit
            distance = base | (i & 0x3F)
            source = (r - distance - 1) & (_N - 1)
            for k in range(c - 255 + _THRESHOLD):
                value = text[(source + k) & (_N - 1)]
                out.append(value)
                text[r] = value
                r = (r + 1) & (_N - 1)
    return bytes(out[:total])


# --------------------------------------------------------------------------- LZO1X (member compression)


def lzo1x_decompress(src: bytes, expected: int | None = None) -> bytes:
    """Decompress an LZO1X stream (miniLZO `lzo1x_decompress`, safe-bounds variant)."""
    out = bytearray()
    ip = 0
    n = len(src)

    def need(count: int) -> None:
        if ip + count > n:
            raise ArchiveError("LZO input overrun")

    def copy_literals(count: int) -> None:
        nonlocal ip
        need(count)
        out.extend(src[ip:ip + count])
        ip += count

    def copy_match(distance: int, length: int) -> None:
        if distance <= 0 or distance > len(out):
            raise ArchiveError("LZO lookbehind overrun")
        start = len(out) - distance
        if distance >= length:
            out.extend(out[start:start + length])
        else:
            for k in range(length):
                out.append(out[start + k])

    def zero_run(base: int) -> int:
        nonlocal ip
        count = 0
        while True:
            need(1)
            if src[ip] != 0:
                break
            count += 255
            ip += 1
        need(1)
        value = count + base + src[ip]
        ip += 1
        return value

    if n == 0:
        raise ArchiveError("empty LZO stream")

    if src[0] > 17:
        # Initial literal run. Below four literals the stream continues with a match
        # instruction (miniLZO jumps to match_next); otherwise it takes the first-run path.
        run = src[0] - 17
        ip = 1
        copy_literals(run)
        state = "match_next" if run < 4 else "first_literal_run"
    else:
        state = "top"
    t = 0  # literals already copied above, so match_next copies none and reads the next instruction

    while True:
        if state == "top":
            need(1)
            t = src[ip]
            ip += 1
            if t >= 16:
                state = "match"
            else:
                if t == 0:
                    t = zero_run(15)
                copy_literals(t + 3)
                state = "first_literal_run"
            continue

        if state == "first_literal_run":
            need(1)
            t = src[ip]
            ip += 1
            if t >= 16:
                state = "match"
            else:
                need(1)
                distance = 1 + 0x0800 + (t >> 2) + (src[ip] << 2)
                ip += 1
                copy_match(distance, 3)
                state = "match_done"
            continue

        if state == "match":
            if t >= 64:
                need(1)
                distance = 1 + ((t >> 2) & 7) + (src[ip] << 3)
                ip += 1
                length = (t >> 5) - 1 + 2
            elif t >= 32:
                t &= 31
                if t == 0:
                    t = zero_run(31)
                need(2)
                distance = 1 + (src[ip] >> 2) + (src[ip + 1] << 6)
                ip += 2
                length = t + 2
            elif t >= 16:
                high = (t & 8) << 11
                t &= 7
                if t == 0:
                    t = zero_run(7)
                need(2)
                offset = (src[ip] >> 2) + (src[ip + 1] << 6)
                ip += 2
                if high + offset == 0:
                    break  # end-of-stream marker
                distance = 0x4000 + high + offset
                length = t + 2
            else:
                need(1)
                distance = 1 + (t >> 2) + (src[ip] << 2)
                ip += 1
                length = 2
            copy_match(distance, length)
            state = "match_done"
            continue

        if state == "match_done":
            t = src[ip - 2] & 3
            state = "top" if t == 0 else "match_next"
            continue

        if state == "match_next":
            copy_literals(t)
            need(1)
            t = src[ip]
            ip += 1
            state = "match"
            continue

    if expected is not None and len(out) != expected:
        raise ArchiveError(f"LZO produced {len(out)} bytes, expected {expected}")
    return bytes(out)


def lzo1x_compress(data: bytes) -> bytes:
    """Compress to a valid LZO1X stream (greedy matcher; M2, M3 and M4 matches only).

    The output is decodable by any LZO1X decoder, including the engine's
    `rtc_decompress`, but is not byte-identical to miniLZO's `lzo1x_1_compress`.
    Every match instruction is >= 16, so a literal run is always followed by a
    match or the end marker, which is what the decoder state machine requires.
    """
    n = len(data)
    table: dict[bytes, int] = {}
    # (literal_start, literal_length, distance, match_length)
    segments: list[tuple[int, int, int, int]] = []
    position = 0
    run_start = 0
    while position + 4 <= n:
        key = data[position:position + 4]
        candidate = table.get(key)
        table[key] = position
        if candidate is not None and position - candidate <= 49151:
            length = 4
            limit = n - position
            while length < limit and data[candidate + length] == data[position + length]:
                length += 1
            segments.append((run_start, position - run_start, position - candidate, length))
            for inner in range(position + 1, min(position + length, n - 3)):
                table[data[inner:inner + 4]] = inner
            position += length
            run_start = position
        else:
            position += 1
    tail_start = run_start
    tail_length = n - tail_start

    out = bytearray()

    def extra_length(value: int) -> None:
        zeros, last = divmod(value - 1, 255)
        out.extend(b"\x00" * zeros)
        out.append(last + 1)

    def literal_run(start: int, run: int, initial: bool) -> None:
        if initial and run <= 238:
            out.append(17 + run)
        elif run <= 18:
            out.append(run - 3)
        else:
            out.append(0)
            extra_length(run - 18)
        out.extend(data[start:start + run])

    carried = False  # this segment's literals were already written by the previous match
    for index, (lit_start, run, distance, length) in enumerate(segments):
        if run and not carried:
            literal_run(lit_start, run, initial=(index == 0))
        next_run = segments[index + 1][1] if index + 1 < len(segments) else tail_length
        trailing = next_run if 0 < next_run < 4 else 0
        if distance <= 2048 and length <= 8:
            out.append(((length - 1) << 5) | (((distance - 1) & 7) << 2) | trailing)
            out.append((distance - 1) >> 3)
        elif distance <= 16384:
            if length - 2 <= 31:
                out.append(32 | (length - 2))
            else:
                out.append(32)
                extra_length(length - 33)
            out.append((((distance - 1) & 63) << 2) | trailing)
            out.append((distance - 1) >> 6)
        else:
            offset = distance - 0x4000
            high = 0x4000 if offset > 0x3FFF else 0
            offset -= high
            flag = 8 if high else 0
            if length - 2 <= 7:
                out.append(16 | flag | (length - 2))
            else:
                out.append(16 | flag)
                extra_length(length - 9)
            out.append(((offset & 63) << 2) | trailing)
            out.append(offset >> 6)
        match_end = lit_start + run + length
        if trailing:
            out.extend(data[match_end:match_end + trailing])
        carried = trailing > 0

    if tail_length and not carried:
        literal_run(tail_start, tail_length, initial=not segments)
    out.extend(b"\x11\x00\x00")  # end-of-stream marker: M4 with zero offset
    return bytes(out)


# --------------------------------------------------------------------------- archive


def xr_crc32(data: bytes) -> int:
    """Member checksum as written by the packer (plain CRC-32 of the uncompressed data)."""
    return zlib.crc32(data) & 0xFFFFFFFF


class Archive:
    """Read-only view of one archive. Use as a context manager or call `close()`."""

    def __init__(self, path: str | Path) -> None:
        self.path = Path(path)
        self._file = self.path.open("rb")
        try:
            size = self.path.stat().st_size
            if size < 8:
                raise ArchiveError(f"archive too short: {self.path}")
            self._map = mmap.mmap(self._file.fileno(), 0, access=mmap.ACCESS_READ)
        except Exception:
            self._file.close()
            raise
        self._chunks: dict[int, tuple[int, int, bool]] | None = None
        self._members: tuple[Member, ...] | None = None
        self._header: dict[str, str] | None = None

    def close(self) -> None:
        self._map.close()
        self._file.close()

    def __enter__(self) -> "Archive":
        return self

    def __exit__(self, *_exc: object) -> None:
        self.close()

    # chunks ---------------------------------------------------------------

    def _scan_chunks(self) -> dict[int, tuple[int, int, bool]]:
        if self._chunks is not None:
            return self._chunks
        chunks: dict[int, tuple[int, int, bool]] = {}
        position = 0
        total = len(self._map)
        while position + 8 <= total:
            kind, size = struct.unpack_from("<II", self._map, position)
            compressed = bool(kind & CFS_COMPRESS_MARK)
            chunk_id = kind & ~CFS_COMPRESS_MARK
            body = position + 8
            if body + size > total:
                raise ArchiveError(f"chunk {chunk_id} overruns the file: {self.path}")
            chunks.setdefault(chunk_id, (body, size, compressed))
            position = body + size
        self._chunks = chunks
        return chunks

    def _chunk_bytes(self, chunk_id: int) -> bytes | None:
        entry = self._scan_chunks().get(chunk_id)
        if entry is None:
            return None
        body, size, compressed = entry
        raw = bytes(self._map[body:body + size])
        return lzhuf_decompress(raw) if compressed else raw

    # header and table -----------------------------------------------------

    @property
    def header(self) -> dict[str, str]:
        """Parsed `[header]` ini keys (lowercase), empty when the archive has no header chunk."""
        if self._header is None:
            raw = self._chunk_bytes(CHUNK_HEADER)
            values: dict[str, str] = {}
            if raw:
                text = raw.split(b"\0", 1)[0].decode("utf-8", errors="replace")
                for line in text.splitlines():
                    line = line.strip()
                    if "=" in line and not line.startswith((";", "[")):
                        key, _, value = line.partition("=")
                        values[key.strip().casefold()] = value.strip()
            self._header = values
        return self._header

    @property
    def auto_load(self) -> bool:
        return self.header.get("auto_load", "").casefold() == "true"

    @property
    def entry_point(self) -> str:
        return self.header.get("entry_point", "")

    @property
    def members(self) -> tuple[Member, ...]:
        if self._members is None:
            table = self._chunk_bytes(CHUNK_TABLE)
            if table is None:
                raise ArchiveError(f"archive has no file table chunk: {self.path}")
            members: list[Member] = []
            position = 0
            end = len(table)
            while position < end:
                if position + 2 > end:
                    raise ArchiveError("truncated file table entry")
                (entry_size,) = struct.unpack_from("<H", table, position)
                position += 2
                # Fixed fields occupy 16 bytes; even a one-byte name is valid.
                # xrCompress also emits short directory markers such as ai\.
                if entry_size < 17 or position + entry_size > end:
                    raise ArchiveError(f"invalid file table entry size {entry_size}")
                size_real, size_compressed, crc = struct.unpack_from("<III", table, position)
                name_length = entry_size - 16
                raw_name = table[position + 12:position + 12 + name_length]
                (offset,) = struct.unpack_from("<I", table, position + 12 + name_length)
                position += entry_size
                name = raw_name.split(b"\0", 1)[0].decode("cp1251", errors="replace")
                members.append(Member(name, size_real, size_compressed, crc, offset))
            self._members = tuple(members)
        return self._members

    # member data ----------------------------------------------------------

    def read(self, member: Member, *, verify: bool = True) -> bytes:
        end = member.offset + member.size_compressed
        if end > len(self._map):
            raise ArchiveError(f"member data overruns the archive: {member.name}")
        raw = bytes(self._map[member.offset:end])
        data = lzo1x_decompress(raw, member.size_real) if member.compressed else raw
        if verify and member.crc and xr_crc32(data) != member.crc:
            raise ArchiveError(f"CRC mismatch for {member.name} in {self.path}")
        return data


# --------------------------------------------------------------------------- writer


def build_archive(
    files: Iterable[tuple[str, bytes]],
    *,
    auto_load: bool = True,
    entry_point: str = "",
    header_extra: str = "",
    header_text: str | None = None,
    compress: Callable[[str, bytes], bool] | None = None,
) -> bytes:
    """Serialize an archive. Member names keep the given separators.

    `compress(name, data)` selects members to LZO1X-compress; a member is stored
    uncompressed when compression does not make it smaller. The file table is
    left uncompressed, which the engine reads (`open_chunk` honours the mark).
    `header_text` replaces the generated ini header verbatim.
    """
    if header_text is None:
        header_text = (
            f"[header]\nauto_load={'true' if auto_load else 'false'}\nentry_point={entry_point}\n{header_extra}"
        )
    header_bytes = header_text.encode("utf-8") + b"\0"
    parts = [struct.pack("<II", CHUNK_HEADER, len(header_bytes)), header_bytes]
    # Member data lives in chunk 0, so a sequential chunk scan skips it; offsets are absolute.
    cursor = sum(len(part) for part in parts) + 8

    members: list[tuple[str, int, int, int, int]] = []
    blobs: list[bytes] = []
    for name, data in files:
        payload = data
        if compress is not None and data and compress(name, data):
            packed = lzo1x_compress(data)
            if len(packed) < len(data):
                payload = packed
        # Directory markers carry no data and offset 0, as xrCompress writes them.
        offset = 0 if name.endswith(("\\", "/")) and not data else cursor
        members.append((name, len(data), len(payload), xr_crc32(data) if data else 0, offset))
        blobs.append(payload)
        cursor += len(payload)

    table = bytearray()
    for name, size_real, size_stored, crc, offset in members:
        raw_name = name.encode("cp1251")
        table += struct.pack("<H", 16 + len(raw_name))
        table += struct.pack("<III", size_real, size_stored, crc)
        table += raw_name
        table += struct.pack("<I", offset)
    body = b"".join(blobs)
    data_chunk = struct.pack("<II", 0, len(body)) + body
    return b"".join(parts) + data_chunk + struct.pack("<II", CHUNK_TABLE, len(table)) + bytes(table)


def iter_members(path: str | Path) -> Iterator[Member]:
    with Archive(path) as archive:
        yield from archive.members


FAST_EXTENSIONS = frozenset({".ltx", ".script", ".xml", ".ogf", ".omf"})
STRONG_EXTENSIONS = FAST_EXTENSIONS | frozenset(
    {".dds", ".cform", ".details", ".env_mod", ".fog_vol", ".game", ".hom", ".ps_static", ".spawn"}
)
MODES = {"store": frozenset(), "fast": FAST_EXTENSIONS, "strong": STRONG_EXTENSIONS}
# Text members the upstream release archive stores with CRLF line endings (its CI packs a Windows
# checkout); `.snd_env` and binary formats are stored as is.
WINDOWS_TEXT_EXTENSIONS = frozenset({".h", ".json", ".ltx", ".lua", ".ps", ".s", ".script", ".vs", ".xml"})
# Host-filesystem metadata that must never reach an archive, whatever the ltx says.
JUNK_NAMES = (".ds_store", "._*", "thumbs.db", "desktop.ini")


class PackError(ValueError):
    """The pack request is invalid."""


@dataclass
class PackOptions:
    header: dict[str, str] = field(default_factory=dict)
    exclude_exts: tuple[str, ...] = ()
    include_folders: tuple[str, ...] = (".",)
    exclude_folders: tuple[str, ...] = ()


def parse_ltx(path: Path) -> PackOptions:
    """Read the xrCompress ltx. Comments start with `;`; values may be quoted."""
    sections: dict[str, dict[str, str]] = {}
    current: dict[str, str] | None = None
    text = path.read_bytes().decode("cp1251", errors="replace")
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            current = sections.setdefault(line[1:-1].strip().casefold(), {})
            continue
        if current is None or "=" not in line:
            continue
        key, _, value = line.partition("=")
        current[key.strip()] = value.strip()
    def folders(name: str) -> tuple[str, ...]:
        found = []
        for key, value in sections.get(name, {}).items():
            if value.casefold() == "true":
                folder = key.replace("\\", "/").strip("/")
                found.append(folder if folder not in ("", ".") else ".")
        return tuple(found)
    exts = tuple(
        item.strip().casefold()
        for item in sections.get("options", {}).get("exclude_exts", "").split(",")
        if item.strip()
    )
    return PackOptions(
        header=dict(sections.get("header", {})),
        exclude_exts=exts,
        include_folders=folders("include_folders") or (".",),
        exclude_folders=folders("exclude_folders"),
    )


def header_text(header: dict[str, str]) -> str:
    keys = {key.casefold(): key for key in header}
    ordered = [keys[k] for k in ("auto_load", "level_name", "level_ver", "entry_point", "creator", "link") if k in keys]
    ordered += [key for key in header if key not in ordered]
    lines = ["[header]"] + [f"{key} = {header[key]}" for key in ordered]
    return "\n".join(lines) + "\n"


@dataclass(frozen=True)
class PackFile:
    name: str  # archive member name, backslash separated
    path: Path


def collect_files(root: Path, options: PackOptions) -> tuple[list[str], list[PackFile]]:
    """Directory markers and files to pack, in a deterministic order."""
    root = root.resolve()
    seen: dict[str, PackFile] = {}
    dirs: set[str] = set()
    excluded = [folder.casefold() for folder in options.exclude_folders if folder != "."]
    for include in options.include_folders:
        base = root if include == "." else root / include
        if not base.is_dir():
            raise PackError(f"include folder not found: {include}")
        for directory, subdirs, names in os.walk(base):
            rel_dir = Path(directory).relative_to(root).as_posix()
            rel_dir = "" if rel_dir == "." else rel_dir
            if any(rel_dir.casefold() == e or rel_dir.casefold().startswith(e + "/") for e in excluded):
                subdirs[:] = []
                continue
            subdirs.sort(key=str.casefold)
            for name in sorted(names, key=str.casefold):
                lowered = name.casefold()
                if any(fnmatch.fnmatchcase(lowered, pattern) for pattern in JUNK_NAMES + options.exclude_exts):
                    continue
                rel = f"{rel_dir}/{name}" if rel_dir else name
                seen.setdefault(rel.casefold(), PackFile(rel.replace("/", "\\"), Path(directory) / name))
                parts = rel.split("/")[:-1]
                for depth in range(1, len(parts) + 1):
                    dirs.add("\\".join(parts[:depth]) + "\\")
    files = [seen[key] for key in sorted(seen)]
    return sorted(dirs, key=str.casefold), files


def pack_directory(
    root: Path,
    out_first: Path,
    *,
    options: PackOptions,
    mode: str = "strong",
    compress_ext: frozenset[str] | None = None,
    crlf_ext: frozenset[str] = frozenset(),
    max_volume_bytes: int = 1024 * 1024 * 1024,
) -> list[Path]:
    """Write volumes `<out_first stem>.db0`, `.db1`, ...; returns the written paths."""
    if mode not in MODES:
        raise PackError(f"unknown mode: {mode}")
    extensions = compress_ext if compress_ext is not None else MODES[mode]
    directories, files = collect_files(root, options)
    if not files:
        raise PackError(f"nothing to pack under {root}")

    def should_compress(name: str, _data: bytes) -> bool:
        return os.path.splitext(name)[1].casefold() in extensions

    text = header_text(options.header) if options.header else None
    entry_point = options.header.get("entry_point", "$fs_root$\\gamedata\\")

    volumes: list[list[tuple[str, bytes]]] = [[]]
    sizes = [0]
    first_volume_dirs = [(name, b"") for name in directories]
    volumes[0].extend(first_volume_dirs)
    for packed in files:
        data = packed.path.read_bytes()
        if os.path.splitext(packed.name)[1].casefold() in crlf_ext:
            data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        if sizes[-1] and sizes[-1] + len(data) > max_volume_bytes:
            volumes.append([])
            sizes.append(0)
        volumes[-1].append((packed.name, data))
        sizes[-1] += len(data)

    written: list[Path] = []
    stem = out_first.name
    base = stem[: stem.rfind(".")] if "." in stem else stem
    suffix = stem[stem.rfind("."):] if "." in stem else ".db0"
    if not suffix.casefold().startswith(".db"):
        raise PackError(f"output name must end in .db<N>: {out_first.name}")
    out_first.parent.mkdir(parents=True, exist_ok=True)
    for index, members in enumerate(volumes):
        target = out_first if index == 0 else out_first.with_name(f"{base}.db{index}")
        blob = build_archive(
            members,
            entry_point=entry_point,
            header_text=text,
            compress=should_compress,
        )
        target.write_bytes(blob)
        written.append(target)
    return written


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("source", type=Path, help="directory to pack (archive paths are relative to it)")
    parser.add_argument("--ltx", type=Path, help="xrCompress settings file (header, excludes)")
    parser.add_argument("--out", type=Path, required=True, help="first volume path, ending in .db0")
    parser.add_argument("--mode", choices=sorted(MODES), default="strong")
    parser.add_argument("--compress-ext", help="comma-separated extensions to compress, overrides --mode")
    parser.add_argument("--max-volume-mb", type=int, default=1024, help="volume size limit (xrCompress -<N>)")
    parser.add_argument(
        "--windows-text",
        action="store_true",
        help="store text members with CRLF line endings, as the upstream release archive does",
    )
    args = parser.parse_args(argv)

    options = parse_ltx(args.ltx) if args.ltx else PackOptions()
    extensions = None
    if args.compress_ext:
        extensions = frozenset(
            ext if ext.startswith(".") else f".{ext}" for ext in args.compress_ext.casefold().split(",") if ext
        )
    try:
        written = pack_directory(
            args.source,
            args.out,
            options=options,
            mode=args.mode,
            compress_ext=extensions,
            crlf_ext=WINDOWS_TEXT_EXTENSIONS if args.windows_text else frozenset(),
            max_volume_bytes=args.max_volume_mb * 1024 * 1024,
        )
    except (PackError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    for path in written:
        print(f"wrote {path} ({path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
