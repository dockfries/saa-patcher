#!/usr/bin/env python3
"""Read the SAA2 inventory of a SA-MP samp.saa archive without loading game code.

This is an offline research/verification helper. SaaPatcher.asi does not use
Python or parse samp.saa at runtime.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path


MASK32 = 0xFFFFFFFF
DELTA = 0x9E3779B9
OBFUSCATE_KEY = 0xC103D3E7
BLOCK_SIZE = 2048
TABLE_ENTRIES = 256
TABLE_SIZE = TABLE_ENTRIES * 8
SIGNATURE_SIZE = 128
HEADER_SIZE = 256
SAA_FILE_ID = 0x83433
SAA_VERSION = 2
TEA_KEY_XOR = 0xAA

# CTinyEncrypt's static table key is stored XORed with 0xAA in the client.
TEA_KEY_ON_DISK = bytes(
    [
        0xB9, 0xEA, 0x40, 0x0A, 0xA3, 0x1F, 0x01, 0x23,
        0xB0, 0xEA, 0x46, 0x64, 0x78, 0xAF, 0x50, 0x80,
    ]
)

# Hash-to-name findings for the archive documented in README.md. The archive
# itself stores only hashes; these names were recovered from known file names,
# SHA-256 comparisons with the standalone installation, and hash lookups in the
# reconstructed client. A different archive can of course contain other files.
KNOWN_NAMES = {
    0x4633BCEB: "stream.ini",
    0xCBC78E39: "melee.dat",
    0xCED408A7: "tracks2.dat",
    0x03EF665C: "tracks4.dat",
    0x260D1B97: "vehicle.txd",
    0x04EF7129: "props.ide",
    0x57D2BFE5: "carmods.dat",
    0xA848B69A: "bindat.bin",
    0x2CC7CE25: "handling.cfg",
    0xB7FFA1CB: "object.dat",
    0xEBFA9AB6: "weapon.dat",
    0x7ABAA31E: "LAn2.ide",
    0xBADDEA6B: "logo.png",
    0x11A462D1: "script.img",
    0x6C62978A: "peds.ide",
    0x2ACF3319: "default.ide",
    0x6C53ABCC: "LAxref.ide",
    0xF7979239: "loadscs.txd",
    0x508AB83F: "surface.dat",
    0xC1D9E789: "timecyc.dat",
    0x5440792E: "ar_stats.dat",
    0x4E643D5E: "default.dat",
    0xEE6DFCB7: "vehicles.ide",
    0x9C2824DB: "LAw2.ide",
    0x6FDCA2BE: "ped.dat",
    0xD83F24DD: "main.scm",
    0xE9A7DF22: "gta.dat",
    0x131FAD35: "shopping.dat",
}


def _u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def word_hash(text: str) -> int:
    """Return the archive's lowercase-basename hash (Jenkins lookup2 variant)."""
    raw = text.lower().encode("ascii")
    a = b = DELTA
    c = 0x12345678
    position = 0

    def mix(a: int, b: int, c: int) -> tuple[int, int, int]:
        a = (a - b - c) & MASK32
        a ^= c >> 13
        b = (b - c - a) & MASK32
        b ^= (a << 8) & MASK32
        c = (c - a - b) & MASK32
        c ^= b >> 13
        a = (a - b - c) & MASK32
        a ^= c >> 12
        b = (b - c - a) & MASK32
        b ^= (a << 16) & MASK32
        c = (c - a - b) & MASK32
        c ^= b >> 5
        a = (a - b - c) & MASK32
        a ^= c >> 3
        b = (b - c - a) & MASK32
        b ^= (a << 10) & MASK32
        c = (c - a - b) & MASK32
        c ^= b >> 15
        return a, b, c

    while position + 12 <= len(raw):
        a = (a + int.from_bytes(raw[position:position + 4], "little")) & MASK32
        b = (b + int.from_bytes(raw[position + 4:position + 8], "little")) & MASK32
        c = (c + int.from_bytes(raw[position + 8:position + 12], "little")) & MASK32
        a, b, c = mix(a, b, c)
        position += 12

    c = (c + len(raw)) & MASK32
    tail = raw[position:]
    for index in range(len(tail) - 1, -1, -1):
        byte = tail[index]
        if index >= 8:
            c = (c + (byte << ((index - 7) * 8))) & MASK32
        elif index >= 4:
            b = (b + (byte << ((index - 4) * 8))) & MASK32
        else:
            a = (a + (byte << (index * 8))) & MASK32
    return mix(a, b, c)[2]


def tiny_decrypt(data: bytes, key_bytes: bytes) -> bytes:
    """Decrypt with the client's rolling-key 8-byte-block TinyEncrypt mode."""
    if len(data) % 8:
        raise ValueError("encrypted data is not a multiple of 8 bytes")
    key = list(struct.unpack("<4I", key_bytes))
    output = bytearray(data)
    for block in range(0, len(output), 8):
        v0, v1 = struct.unpack_from("<2I", output, block)
        old0, old1 = v0, v1
        total = (DELTA * 32) & MASK32
        for _ in range(32):
            v1 = (
                v1
                - (
                    ((((v0 << 4) & MASK32) ^ (v0 >> 5)) + v0)
                    ^ ((total + key[(total >> 11) & 3]) & MASK32)
                )
            ) & MASK32
            total = (total - DELTA) & MASK32
            v0 = (
                v0
                - (
                    ((((v1 << 4) & MASK32) ^ (v1 >> 5)) + v1)
                    ^ ((total + key[total & 3]) & MASK32)
                )
            ) & MASK32
        key[0] ^= old0
        key[1] ^= old1
        key[2] ^= old0
        key[3] ^= old1
        struct.pack_into("<2I", output, block, v0, v1)
    return bytes(output)


def un_obfuscate(value: int) -> int:
    value ^= OBFUSCATE_KEY
    return ((value >> 19) | ((value << 13) & MASK32)) & MASK32


def decode(path: Path) -> dict:
    blob = path.read_bytes()
    if len(blob) < HEADER_SIZE + TABLE_SIZE + SIGNATURE_SIZE:
        raise ValueError("file is too small for SAA2 framing")
    if _u32(blob, 0) != 0x32414153:
        raise ValueError("file does not have the SAA2 fake header")

    identifier = _u32(blob, 248) ^ _u32(blob, 252)
    file_id = identifier & 0xFFFFF
    version = (identifier >> 20) & 7
    if (file_id, version) != (SAA_FILE_ID, SAA_VERSION):
        raise ValueError(f"unexpected SAA id/version: {file_id:#x}/{version}")

    xor_key = _u32(blob, 252)
    invalid_index = (xor_key >> 5) & 0xFF
    signature_size = (identifier >> 23) & 0xFF
    if signature_size != SIGNATURE_SIZE:
        raise ValueError(f"unexpected signature size: {signature_size}")
    signature_offset = len(blob) - signature_size
    table_offset = signature_offset - TABLE_SIZE
    if table_offset < HEADER_SIZE:
        raise ValueError("entry table overlaps the header")

    table_key = bytes(value ^ TEA_KEY_XOR for value in TEA_KEY_ON_DISK)
    table_plain = tiny_decrypt(blob[table_offset:signature_offset], table_key)

    entries = []
    for index in range(TABLE_ENTRIES):
        name_hash, raw_block = struct.unpack_from("<2I", table_plain, index * 8)
        block = un_obfuscate(raw_block) ^ name_hash
        entries.append(
            {
                "index": index,
                "hash": name_hash,
                "name": KNOWN_NAMES.get(name_hash),
                "prev": block & 0xFF,
                "size": block >> 8,
                "active": (block & 0xFF) != index,
            }
        )

    # Active entries form a linked list. Each link stores the index of the
    # previous file in physical data order; the first points at invalid_index.
    for entry in entries:
        if not entry["active"]:
            continue
        chain = [entry["index"]]
        previous = entry["prev"]
        while previous != invalid_index and previous not in chain and len(chain) <= TABLE_ENTRIES:
            chain.append(previous)
            previous = entries[previous]["prev"]
        if previous != invalid_index:
            raise ValueError(f"broken prev chain at entry {entry['index']}")

        data_offset = HEADER_SIZE
        for previous_index in reversed(chain[1:]):
            previous_entry = entries[previous_index]
            data_offset += (
                (previous_entry["size"] + BLOCK_SIZE - 1) // BLOCK_SIZE
            ) * BLOCK_SIZE
        entry["data_offset"] = data_offset

        encrypted_size = (
            (entry["size"] + BLOCK_SIZE - 1) // BLOCK_SIZE
        ) * BLOCK_SIZE
        if data_offset + encrypted_size > table_offset:
            raise ValueError(f"data out of bounds at entry {entry['index']}")

        key_offset = entry["hash"] % (TABLE_SIZE - 16)
        data_key = table_plain[key_offset:key_offset + 16]
        plain = tiny_decrypt(
            blob[data_offset:data_offset + encrypted_size], data_key
        )[:entry["size"]]
        entry["sha256"] = hashlib.sha256(plain).hexdigest()
        entry["preview_hex"] = plain[:32].hex()

    return {
        "path": str(path),
        "size": len(blob),
        "sha256": hashlib.sha256(blob).hexdigest(),
        "header": {
            "fake_count": _u32(blob, 4),
            "identifier": identifier,
            "xor_key": xor_key,
            "invalid_index": invalid_index,
            "signature_size": signature_size,
            "table_offset": table_offset,
            "signature_offset": signature_offset,
            "data_size": table_offset - HEADER_SIZE,
        },
        "entries": entries,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--json", type=Path, help="write the inventory as JSON")
    arguments = parser.parse_args()

    archive = decode(arguments.archive)
    active = [entry for entry in archive["entries"] if entry["active"]]
    print(f"archive: {archive['path']}")
    print(f"sha256:  {archive['sha256']} ({archive['size']} bytes)")
    print(f"header:  {json.dumps(archive['header'])}")
    print(f"active:  {len(active)} entries")
    for entry in active:
        print(
            f"[{entry['index']:3}] off={entry['data_offset']:8} "
            f"size={entry['size']:8} prev={entry['prev']:3} "
            f"hash={entry['hash']:08x} name={entry['name'] or '?'} "
            f"sha256={entry['sha256'][:16]} "
            f"{entry['preview_hex']}"
        )
    if arguments.json:
        arguments.json.write_text(
            json.dumps(archive, indent=2) + "\n", encoding="utf-8"
        )


if __name__ == "__main__":
    main()
