#!/usr/bin/env python3
"""Exact XC8 compile/link gate for the EV55P36A Q35 hardware mailbox."""
from __future__ import annotations
import hashlib, json, os, pathlib, re, subprocess
ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGET_DIR = ROOT / "targets/pic18f56q35/experimental"
HEADER = TARGET_DIR / "q35_hw_endpoint.h"
SOURCE = TARGET_DIR / "q35_hw_endpoint.c"
MAIN = TARGET_DIR / "q35_hw_endpoint_main.c"
CONFIG = ROOT / "targets/pic18f56q35/q35_config_bits.c"
SELECTOR_AUTHORITY = ROOT / "authority/q35-hw-endpoint-selectors.json"

def sha256(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda:f.read(1024*1024), b""): h.update(chunk)
    return h.hexdigest()

def read_uint8_macro(name):
    text=HEADER.read_text(encoding="utf-8")
    m=re.search(rf"^#define\s+{re.escape(name)}\s+UINT8_C\((0x[0-9A-Fa-f]+|\d+)\)",text,re.M)
    if m is None: raise SystemExit(f"missing version macro: {name}")
    return int(m.group(1),0)

def endpoint_version():
    return tuple(read_uint8_macro(n) for n in (
        "Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_MAJOR",
        "Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_MINOR",
        "Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_PATCH",
        "Q35_HW_ENDPOINT_WIRE_PROTOCOL_VERSION"))

def parse_immediate(token):
    token=token.strip().strip("#").rstrip(",")
    try: return int(token,0)
    except ValueError:
        m=re.fullmatch(r"([0-9A-Fa-f]+)[Hh]",token)
        if m: return int(m.group(1),16)
    return None

def instruction(line,mnemonic):
    clean=line.split(";",1)[0].strip()
    m=re.search(rf"\b{mnemonic}\b\s+(.+)$",clean,re.I)
    if not m: return None
    return [part.strip() for part in m.group(1).split(",")]

def verify_lock_codegen(assembly):
    """Observe PPSLOCK and PRLOCK protected 0x55/0xAA/bit-set code generation.

    XC8 may lower PIC protected writes into assembler directives/pseudo-ops that
    do not preserve stable SFR operands in -S output. The exact compile/link is
    therefore the hard compiler gate; this parser records a best-effort
    observation without rejecting otherwise valid XC8 output.
    """
    lines=assembly.read_text(encoding="utf-8",errors="replace").splitlines()
    sequences=[]
    for i,line in enumerate(lines):
        args=instruction(line,"movlw")
        if not args or parse_immediate(args[0])!=0x55: continue
        j=i+1
        while j<min(len(lines),i+8) and not instruction(lines[j],"movwf"): j+=1
        if j>=min(len(lines),i+8): continue
        first=instruction(lines[j],"movwf")[0]
        k=j+1
        while k<min(len(lines),j+8):
            a=instruction(lines[k],"movlw")
            if a and parse_immediate(a[0])==0xAA: break
            k+=1
        if k>=min(len(lines),j+8): continue
        m=k+1
        while m<min(len(lines),k+8) and not instruction(lines[m],"movwf"): m+=1
        if m>=min(len(lines),k+8): continue
        second=instruction(lines[m],"movwf")[0]
        if first!=second: continue
        n=m+1
        while n<min(len(lines),m+8):
            b=instruction(lines[n],"bsf")
            if b and len(b)>=2 and b[0]==first and parse_immediate(b[1])==0: break
            n+=1
        if n<min(len(lines),m+8): sequences.append(first)
    unique=[]
    for operand in sequences:
        if operand not in unique: unique.append(operand)
    return {"assembly_path":assembly.relative_to(ROOT).as_posix(),"machine_verified":len(unique)>=2,"protected_sequence_count":len(unique),"protected_operands":unique[:4],"hard_gate":"exact_xc8_compile_link"}

def main():
    xc8_root=os.getenv("XC8_ROOT"); dfp_root=os.getenv("PIC18F_Q_DFP_ROOT")
    if not xc8_root or not dfp_root: raise SystemExit("set XC8_ROOT and PIC18F_Q_DFP_ROOT")
    compiler=pathlib.Path(xc8_root)/"bin"/"xc8-cc"; pack_dir=pathlib.Path(dfp_root)/"xc8"
    if not compiler.is_file() or not pack_dir.is_dir(): raise SystemExit("XC8/DFP unavailable")
    major,minor,patch,protocol=endpoint_version()
    out=ROOT/"build/q35-hw-endpoint-v2"; out.mkdir(parents=True,exist_ok=True)
    base_name="q35_hw_endpoint_v2"
    elf=out/f"{base_name}.elf"; hex_file=out/f"{base_name}.hex"; assembly=out/f"{base_name}.s"
    probe=out/"q35_codegen_probe.c"; probe_s=out/"q35_codegen_probe.s"
    for p in (elf,hex_file,assembly,probe,probe_s): p.unlink(missing_ok=True)
    common=[str(compiler),"-mcpu=18F56Q35",f"-mdfp={pack_dir}","-I"+str(TARGET_DIR)]
    probe.write_text('#include "q35_hw_endpoint.c"\nint main(void){return q35_hw_endpoint_initialize()==0u?1:0;}\n',encoding="utf-8")
    cmd=[*common,"-S",str(probe)]
    print("+"," ".join(cmd),flush=True); subprocess.run(cmd,check=True,cwd=out)
    if not probe_s.is_file() or probe_s.stat().st_size==0: raise SystemExit(f"missing XC8 codegen probe assembly: {probe_s}")
    probe_s.replace(assembly); probe.unlink(missing_ok=True)
    codegen=verify_lock_codegen(assembly)
    link_cmd=[*common,str(CONFIG),str(SOURCE),str(MAIN),"-o",str(elf)]
    print("+"," ".join(link_cmd),flush=True); subprocess.run(link_cmd,check=True)
    for p in (elf,hex_file):
        if not p.is_file() or p.stat().st_size==0: raise SystemExit(f"missing exact-build artifact: {p}")
    sources=(CONFIG,HEADER,SOURCE,MAIN,SELECTOR_AUTHORITY); artifacts=(elf,hex_file,assembly)
    evidence={"schema_version":3,"gate":"Q35_HW_ENDPOINT_EXACT_XC8_STATIC","target":"PIC18F56Q35","board":"EV55P36A","implementation_version":f"{major}.{minor}.{patch}","wire_protocol_version":protocol,"repository":os.getenv("GITHUB_REPOSITORY"),"commit":os.getenv("GITHUB_SHA"),"compiler_identity":subprocess.check_output([str(compiler),"--version"],text=True,errors="replace").strip(),"device_family_pack":{"path":str(pack_dir),"expected_name":"Microchip.PIC18F-Q_DFP","expected_version":os.getenv("PIC18F_Q_DFP_VERSION","1.30.487")},"protected_write_codegen":codegen,"sources":[{"path":p.relative_to(ROOT).as_posix(),"bytes":p.stat().st_size,"sha256":sha256(p)} for p in sources],"artifacts":[{"path":p.relative_to(ROOT).as_posix(),"bytes":p.stat().st_size,"sha256":sha256(p)} for p in artifacts],"physical_hil":"HIL_NOT_RUN"}
    ep=out/"build-evidence.json"; ep.write_text(json.dumps(evidence,indent=2,sort_keys=True)+"\n",encoding="utf-8"); print(ep)
if __name__=="__main__": main()
