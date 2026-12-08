# Peripheral Fabric — RCP over CAN FD

The RCP client/server/codec from the fixed public TC18 simulator are external read-only dependencies. This package delivers complete RCP PDUs over a bounded ISO-TP CAN FD profile. The upper messages are unchanged. It is not an Ethernet conformance claim or a physical CAN implementation on a board.

- [Integration contract](docs/RCP_OVER_CAN_FD.md)
- [Transport profile and constraints](docs/CAN_TRANSPORT.md)
- [Historical CAN peripheral model audit](docs/TC18_CAN_FD_COMPATIBILITY.ja.md)
- [MCC header adapter](targets/dspic_can/README.md)
- [Independent Linux virtual CAN peer](targets/linux_can/README.md)

Run from this directory with a C99 compiler, Python >=3.10 and pinned source checkouts:
```sh
mkdir -p build
cc -std=c99 -O2 -Wall -Wextra -Werror -pedantic -UNDEBUG -Iinclude src/vhrc_can_transport.c tests/test_can_transport.c -o build/test_can_transport
./build/test_can_transport
python3 targets/tc18_rcp/check_transport.py --source-dir /path/to/tc18-rcp-simulator
python3 targets/tc18_rcp/check_host.py --source-dir /path/to/tc18-rcp-simulator
python3 targets/dspic_can/check_host.py --source-dir /path/to/dspic33ck-curiosity-canfd
```

The nested targets directories are host integration and ABI fixtures, not target images. Actual exact-device register/board bindings remain under the repository's top-level targets directory. Do not introduce a second HAL or RCP decoder. Retain the existing MCU HAL contract; concrete CAN driver and actual GPIO/SPI/I2C/ADC/PWM backend bindings, compiler/DFP builds and physical bus validation remain NOT_RUN. Completion notifications and overflow handling must come from the actual hardware driver. The current bounded profile uses a single configured peer, max 1500-byte PDU; time synchronization and multi-peer discovery are not implemented.

## Provenance and dependencies

The portable transport, adapters and tests are independently written project
source. The existing `vhrc_` C symbol prefix is retained to preserve the reviewed
implementation boundary. TC18 codec/server source and MCC headers are external
dependencies; they are not bundled or relicensed by this repository. The runners
check pinned upstream commits and file hashes before and after use. See
[third-party provenance](../../docs/THIRD_PARTY.md).

The public [Peripheral Fabric CI](https://github.com/nekonoe41/OpenPeripheralCore/actions/workflows/peripheral-fabric.yml)
replays Linux/Windows host checks and the independent Linux virtual CAN peer.
Read the result for the exact commit being evaluated. Hardware remains untested.
