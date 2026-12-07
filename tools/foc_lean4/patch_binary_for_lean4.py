#!/usr/bin/env python3
"""
Binary-level ELF patcher for dsPIC33AK512MPS506:
Patches a compiled normal ELF binary in place (without recompiling C sources)
to route _mcu_hal_foc_hw_apply_pwm through a Lean 4 formally verified dsPIC33A
machine-code safety gate (.lean_gate) and embed a .lean_cert digest section.
"""
import hashlib
import os
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
XC_BIN = Path(os.environ.get("XCDSC_ROOT", str(Path.home() / "toolchains/xc-dsc/xc-dsc-v4.00"))) / "bin"
DFP = Path(os.environ.get("DSPIC33AK_MP_DFP_ROOT", str(Path.home() / "toolchains/dfp/dsPIC33AK-MP_DFP"))) / "xc16"
GLD = DFP / "support/dsPIC33A/gld/p33AK512MPS506.gld"

NORMAL_ELF = ROOT / "build/ak_foc_ethercat_normal.elf"
VERIFIED_ELF = ROOT / "build/ak_foc_ethercat_verified.elf"
GATE_ASM = Path(__file__).resolve().parent / "verified_pwm_gate.s"

APPLY_PWM_VMA = 0x0080191C
APPLY_PWM_SIZE = 0x76
GATE_VMA = 0x00802CF0


def extract_progbits_from_linked(elf_path: Path, target_vma: int) -> bytes:
    data = elf_path.read_bytes()
    e_shoff, = struct.unpack_from("<I", data, 32)
    e_shentsize, e_shnum = struct.unpack_from("<HH", data, 46)
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        _, sh_type, _, sh_addr, sh_offset, sh_size = struct.unpack_from("<IIIIII", data, off)
        if sh_type == 1 and sh_addr == target_vma and sh_size > 0:
            return data[sh_offset : sh_offset + sh_size]
    raise RuntimeError(f"Could not find PROGBITS section at 0x{target_vma:08x} in {elf_path}")


def link_asm_at(asm_body: str, vma: int) -> bytes:
    with tempfile.TemporaryDirectory() as td:
        td_p = Path(td)
        s_file = td_p / "snippet.s"
        c_file = td_p / "stub.c"
        elf_file = td_p / "snippet.elf"
        body = asm_body.replace(".text", f".section .lean_patch, code, address(0x{vma:08x})", 1)
        s_file.write_text(body)
        c_file.write_text("int main(void) { return 0; }\n")
        subprocess.run(
            [str(XC_BIN / "xc-dsc-gcc"), "-mcpu=33AK512MPS506", f"-mdfp={DFP}",
             str(s_file), str(c_file), f"-Wl,--script={GLD}", "-o", str(elf_file)],
            check=True,
        )
        return extract_progbits_from_linked(elf_file, vma)


def main() -> None:
    gate_bytes = link_asm_at(GATE_ASM.read_text(), GATE_VMA)
    tramp_asm = (
        ".text\n"
        ".align 2\n"
        "bra _target_gate_sym\n"
        f".section .target_sym, code, address(0x{GATE_VMA:08x})\n"
        "_target_gate_sym:\n"
        "return\n"
    )
    tramp_bytes = link_asm_at(tramp_asm, APPLY_PWM_VMA)
    assert len(tramp_bytes) <= APPLY_PWM_SIZE

    elf = bytearray(NORMAL_ELF.read_bytes())
    e_phoff, e_shoff = struct.unpack_from("<II", elf, 28)
    e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHHHH", elf, 42)

    apply_file_off = None
    for i in range(e_phnum):
        poff = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from("<IIIIIIII", elf, poff)
        if p_type == 1 and p_vaddr <= APPLY_PWM_VMA < p_vaddr + p_filesz:
            apply_file_off = p_offset + (APPLY_PWM_VMA - p_vaddr)
            break
    assert apply_file_off is not None

    elf[apply_file_off : apply_file_off + len(tramp_bytes)] = tramp_bytes
    for k in range(len(tramp_bytes), APPLY_PWM_SIZE):
        elf[apply_file_off + k] = 0x00

    def align4(b: bytearray) -> int:
        while len(b) % 4 != 0:
            b.append(0)
        return len(b)

    gate_file_off = align4(elf)
    elf.extend(gate_bytes)

    gate_sha256 = hashlib.sha256(gate_bytes).digest()
    cert_payload = b"LEAN4-CERT-V1\x00\x00\x00" + struct.pack("<IIII", APPLY_PWM_VMA, GATE_VMA, len(gate_bytes), 0x00500050) + gate_sha256
    cert_file_off = align4(elf)
    elf.extend(cert_payload)

    shstr_hdr_off = e_shoff + e_shstrndx * e_shentsize
    shstr_fields = list(struct.unpack_from("<IIIIIIIIII", elf, shstr_hdr_off))
    new_shstr = bytearray(elf[shstr_fields[4] : shstr_fields[4] + shstr_fields[5]])
    lean_gate_name_off = len(new_shstr)
    new_shstr.extend(b".lean_gate\x00")
    lean_cert_name_off = len(new_shstr)
    new_shstr.extend(b".lean_cert\x00")

    new_shstr_off = align4(elf)
    elf.extend(new_shstr)

    old_phdrs = bytes(elf[e_phoff : e_phoff + e_phnum * e_phentsize])
    new_phoff = align4(elf)
    elf.extend(old_phdrs)
    elf.extend(struct.pack("<IIIIIIII", 1, gate_file_off, GATE_VMA, GATE_VMA, len(gate_bytes), len(gate_bytes), 5, 2))
    new_phnum = e_phnum + 1

    old_shdrs = bytearray(elf[e_shoff : e_shoff + e_shnum * e_shentsize])
    shstr_fields[4] = new_shstr_off
    shstr_fields[5] = len(new_shstr)
    struct.pack_into("<IIIIIIIIII", old_shdrs, e_shstrndx * e_shentsize, *shstr_fields)

    text_flags = struct.unpack_from("<I", old_shdrs, 15 * e_shentsize + 8)[0]
    sh_lean_gate = struct.pack("<IIIIIIIIII", lean_gate_name_off, 1, text_flags, GATE_VMA, gate_file_off, len(gate_bytes), 0, 0, 2, 0)
    sh_lean_cert = struct.pack("<IIIIIIIIII", lean_cert_name_off, 1, 0, 0, cert_file_off, len(cert_payload), 0, 0, 4, 0)

    new_shoff = align4(elf)
    elf.extend(old_shdrs)
    elf.extend(sh_lean_gate)
    elf.extend(sh_lean_cert)
    new_shnum = e_shnum + 2

    struct.pack_into("<II", elf, 28, new_phoff, new_shoff)
    struct.pack_into("<H", elf, 44, new_phnum)
    struct.pack_into("<H", elf, 48, new_shnum)

    VERIFIED_ELF.write_bytes(elf)
    subprocess.run([str(XC_BIN / "xc-dsc-bin2hex"), f"-mdfp={DFP}", str(VERIFIED_ELF)], check=True)


if __name__ == "__main__":
    main()
