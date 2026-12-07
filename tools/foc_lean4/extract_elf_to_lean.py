#!/usr/bin/env python3
"""Extract exact dsPIC33A machine words from normal and patched ELF binaries into Lean 4."""
import hashlib
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
NORMAL_ELF = ROOT / "build/ak_foc_ethercat_normal.elf"
VERIFIED_ELF = ROOT / "build/ak_foc_ethercat_verified.elf"
OUT_LEAN = ROOT / "verification/lean4/ak512_foc_ethercat/ExtractedBinaries.lean"


def read_vma_bytes(elf_bytes: bytes, vma: int, size: int) -> bytes:
    e_phoff, = struct.unpack_from("<I", elf_bytes, 28)
    e_phentsize, e_phnum = struct.unpack_from("<HH", elf_bytes, 42)
    for i in range(e_phnum):
        poff = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from("<IIIIIIII", elf_bytes, poff)
        if p_type == 1 and p_vaddr <= vma and vma + size <= p_vaddr + p_filesz:
            foff = p_offset + (vma - p_vaddr)
            return elf_bytes[foff : foff + size]
    raise RuntimeError(f"VMA range [0x{vma:08x}, 0x{vma+size:08x}) not found")


def format_words_fn(name: str, regions: list[tuple[int, bytes]]) -> str:
    lines = [f"def {name} (addr : Nat) : UInt16 :=", "  match addr with"]
    for base, data in regions:
        for i in range(0, len(data), 2):
            w = struct.unpack_from("<H", data, i)[0]
            lines.append(f"  | 0x{base + i:06x} => 0x{w:04x}")
    lines.append("  | _ => 0x0000")
    return "\n".join(lines)


def main() -> None:
    OUT_LEAN.parent.mkdir(parents=True, exist_ok=True)
    norm_elf = NORMAL_ELF.read_bytes()
    ver_elf = VERIFIED_ELF.read_bytes()

    norm_apply = read_vma_bytes(norm_elf, 0x0080191C, 0x76)
    ver_apply = read_vma_bytes(ver_elf, 0x0080191C, 0x76)
    ver_gate = read_vma_bytes(ver_elf, 0x00802CF0, 0xD0)

    lines = [
        "-- Auto-generated directly from compiled dsPIC33AK512MPS506 ELF binaries.",
        f"-- normal.elf   SHA-256: {hashlib.sha256(norm_elf).hexdigest()}",
        f"-- verified.elf SHA-256: {hashlib.sha256(ver_elf).hexdigest()}",
        "",
        "namespace ExtractedBinaries",
        "",
        format_words_fn("normalMem", [(0x0080191C, norm_apply)]),
        "",
        format_words_fn("verifiedMem", [(0x0080191C, ver_apply), (0x00802CF0, ver_gate)]),
        "",
        "end ExtractedBinaries",
        "",
    ]
    OUT_LEAN.write_text("\n".join(lines))


if __name__ == "__main__":
    main()
