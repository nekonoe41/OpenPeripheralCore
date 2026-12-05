# Development setup

Use Python 3.10+ and a C11 compiler. Host tests use only Python's standard
library, except workflow parsing tests, which use `tests/ci/requirements.txt`.
The optional USB evaluation host has separate dependencies in
`experimental/normal-port-extender/requirements-eval.txt`.

## Linux and Windows host development

On Linux, put Python and GCC/Clang on PATH. On Windows, install Python and a
GCC/Clang command-line toolchain, then set `CC` to the executable if `cc` is not
available. For example, in PowerShell with GCC already installed:

```powershell
$env:CC = 'gcc'
$env:PYTHONUTF8 = '1'
python tools/mcu.py smoke
python tools/verify_normal_port_extender.py
python tools/migration_accelerator.py self-test
```

The same Python commands work in a Linux shell. All host build outputs go into
`build/`. The CI matrix includes Ubuntu 24.04 and Windows 2025. The initial
publication review executed Linux locally; Windows execution remains unverified
until the Windows job is actually run. A YAML definition is not a passing run.

Vendor automation below uses Bash and the Linux distributions of the compilers.
Windows users can use WSL with a Linux checkout. Native Windows vendor/compiler
execution and USB hardware access have not been validated for this snapshot.

## Exact vendor toolchains

The official downloads are fixed in
[`tools/toolchain-downloads.json`](../tools/toolchain-downloads.json). The
bootstrap verifies the observed size and SHA-256 before extraction. Unknown URLs
or changed downloads fail. These checksums pin the reviewed downloads; they are
not vendor signatures. Use a fresh destination for a reproducible installation.
Compilers/packs are local build inputs and are never committed or republished.

Microchip documents key-free operation for the selected XC8 4.00, XC-DSC 4.00,
and XC32 6.00 versions in its
[compiler guidance](https://developerhelp.microchip.com/xwiki/bin/view/software-tools/ides/x/compiler-advisor/).
The individual downloads retain their vendor licenses.

### PIC18F56Q35

Run from the repository root in Bash:

```sh
bash tools/bootstrap_xc8.sh --dest "$PWD/.toolchain-q35"
source .toolchain-q35/env.sh
python3 tools/mcu.py gate q35
```

This selects XC8 4.00 and PIC18F-Q_DFP 1.30.487. The gate runs the host suite,
then compiles/links the exact device. Evidence is `build/q35/build-evidence.json`.

### dsPIC33CK and dsPIC33AK

For CK:

```sh
bash tools/bootstrap_xcdsc.sh --dest "$PWD/.toolchain-dsc"
source .toolchain-dsc/env-dsPIC33CK-MP_DFP.sh
export DSPIC33CK_MP_DFP_ROOT="$DFP_ROOT"
python3 tools/mcu.py gate ck
```

For AK, reuse the compiler with its own exact pack:

```sh
export DFP_NAME=dsPIC33AK-MC_DFP
export DFP_ARCHIVE=Microchip.dsPIC33AK-MC_DFP.1.6.272.atpack
export DFP_URL="https://packs.download.microchip.com/$DFP_ARCHIVE"
bash tools/bootstrap_xcdsc.sh --dest "$PWD/.toolchain-dsc"
source .toolchain-dsc/env-dsPIC33AK-MC_DFP.sh
export DSPIC33AK_MC_DFP_ROOT="$DFP_ROOT"
python3 tools/mcu.py gate ak
```

Both use XC-DSC 4.00. CK uses dsPIC33CK-MP_DFP 1.16.521; AK uses
dsPIC33AK-MC_DFP 1.6.272. Keep both exported roots if building both families.

### PIC32CM

Select one row, set the four values in Bash, then run the block below.

| Target | `DFP_NAME` | `DFP_VERSION` | `DFP_DEVICE` | Export the resolved root as |
|---|---|---|---|---|
| `jh` | PIC32CM-JH_DFP | 1.7.296 | PIC32CM2532JH01048 | `PIC32CM_JH_DFP_ROOT` |
| `mc` | PIC32CM-MC_DFP | 1.5.244 | PIC32CM1216MC00048 | `PIC32CM_MC_DFP_ROOT` |
| `gc` | PIC32CM-GC00_DFP | 1.0.27 | PIC32CM5112GC00064 | `PIC32CM_GC00_DFP_ROOT` |

The following is the complete MC example using XC32 6.00:

```sh
export DFP_NAME=PIC32CM-MC_DFP DFP_VERSION=1.5.244 DFP_DEVICE=PIC32CM1216MC00048
export DFP_ARCHIVE="Microchip.$DFP_NAME.$DFP_VERSION.atpack"
export DFP_URL="https://packs.download.microchip.com/$DFP_ARCHIVE"
bash tools/bootstrap_xc32.sh --dest "$PWD/.toolchain-xc32"
source ".toolchain-xc32/env-$DFP_NAME.sh"
export PIC32CM_MC_DFP_ROOT="$DFP_ROOT"
python3 tools/mcu.py gate mc
```

For JH or GC, change the row values, the final exported root variable, and the
gate argument together. The bootstrap resolves the exact-device subdirectory;
do not substitute the parent pack root or a neighboring device's linker.

## Experiments and actual migration builds

With the matching variables above set:

```sh
python3 tools/build_normal_port_extender.py mc-eval
python3 tools/build_normal_port_extender.py ck-eval
python3 tools/build_normal_port_extender.py ak106
python3 tools/mcu.py build-actual-migration f446-mc
python3 tools/mcu.py build-actual-migration l476-mc
python3 tools/mcu.py build-actual-migration g474-ck
python3 examples/migration/actual/validate_migrations.py --require-build
```

Normal Extender generic `mc`, `ck`, and `ak` images intentionally fail closed at
startup until a board provider is supplied. Evaluation images bind specific
boards with their own limitations. Read the exact guide before programming.
Source ZIP builds record source-file hashes with no fabricated Git identity.
The evaluation packaging command additionally requires a real local commit and
matching `SOURCE_COMMIT` evidence; a source ZIP is not silently assigned a SHA.

CPU-less simulation, synthesis, and boundary builds have a separate
[guide](../experimental/q35-cpu-less/README.md). The current synthesis resource
gate is expected to fail. It must stay distinct from passing model/RTL checks.

If a command fails, retain the command, versions and raw log; correct the stated
input or source issue before retrying. Never promote a missing or failed gate to
PASS, and do not program hardware as part of this software-only procedure.
