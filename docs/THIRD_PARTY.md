# Third-party provenance and licenses

Original OpenPeripheralCore code and documentation are licensed under
[Apache License 2.0](../LICENSE), Copyright 2026 nekonoe41.
The third-party material listed below retains its own copyright and notices.
The root [NOTICE](../NOTICE) summarizes these attributions.

## Arm CMSIS-Driver declarations

The compact declarations in `compat/cmsis-driver/include/Driver_*.h` derive from
[Arm CMSIS_6](https://github.com/ARM-software/CMSIS_6/tree/a35b6f64798d97779c69eac3f6d2a37c17455a12/CMSIS/Driver/Include),
pinned upstream commit `a35b6f64798d97779c69eac3f6d2a37c17455a12`.
The four upstream headers declare Apache-2.0.

| Header | Preserved upstream copyright |
| --- | --- |
| `Driver_Common.h` | Copyright (c) 2013-2017 ARM Limited. All rights reserved. |
| `Driver_GPIO.h` | Copyright (c) 2023-2025 ARM Limited. All rights reserved. |
| `Driver_I2C.h` | Copyright (c) 2013-2020 ARM Limited. All rights reserved. |
| `Driver_SPI.h` | Copyright (c) 2013-2020 ARM Limited. All rights reserved. |

These are modified compact declarations for the documented source profile.
Their relevant copyright and modification notices remain in each header.
The adapter implementation calls the project's native HAL. See the
[component notice](../compat/cmsis-driver/NOTICE.md) and
[implemented profile](migration/CMSIS_DRIVER_PROFILE.md).

## Microchip declarations in host mocks

Two `xc.h` host fixtures contain selected register bitfields from Microchip
dsPIC33AK-MC_DFP **1.6.272**:

| Fixture | Exact upstream header | Component notice |
| --- | --- | --- |
| `tests/port_extender/ak_mock/xc.h` | `p33AK128MC105.h` | [NOTICE](../tests/port_extender/ak_mock/NOTICE) |
| `tests/port_extender/ak106_mock/xc.h` | `p33AK128MC106.h` | [NOTICE](../tests/port_extender/ak106_mock/NOTICE) |

The upstream headers declare Apache-2.0 and Microchip copyright 1999-2026.
Each fixture retains its notice and a complete `LICENSE.Apache-2.0`.
Modifications retain only used declarations, replace SFR-address attributes
with host storage, normalize bitfield storage to `uint32_t`, and add test hooks.

Provenance was checked against the
[official 1.6.272 archive](https://packs.download.microchip.com/Microchip.dsPIC33AK-MC_DFP.1.6.272.atpack),
SHA-256 `78ebe13293e5ad17c8ed4fbc7680bcc9f02e1981bc44272bafd307e8f14c32c5`.
The fixture generator's checks reproduced both selected headers. This attribution
applies to those derived fixtures; it does not relicense other vendor packages.

## STM32 compatibility adapters

The STM32 source-migration adapters are independently implemented and include no
ST device register definitions. They do not implement an ST binary ABI.
See the [component notice](../compat/stm32-hal/NOTICE.md). Applications remain
responsible for the licenses of their original source and any SDKs they use.

## External build dependencies

### Peripheral Fabric TC18 and MCC fixtures

The portable CAN transport, port adapters and test harnesses are independently
written project source. Integration tests read the following external snapshots
without modifying or redistributing their source:

| External input | Pinned revision | Use |
| --- | --- | --- |
| [Microchip TC18 RCP simulator](https://github.com/MicrochipTech/tc18-rcp-simulator/tree/9995c9526a13ea3bb8559a85e3de598a7201f800) | `9995c9526a13ea3bb8559a85e3de598a7201f800` | Existing client/server/codec and EEPROM model |
| [dsPIC33CK Curiosity CAN FD example](https://github.com/microchip-pic-avr-examples/dspic33ck-curiosity-canfd/tree/06a7943e1c114f5853f7eab8d959fb4bbb57c98f) | `06a7943e1c114f5853f7eab8d959fb4bbb57c98f` | Two real MCC CAN interface headers for a host mock |

The [TC18 manifest](../experimental/peripheral-fabric/targets/tc18_rcp/source_manifest.json)
and [MCC runner](../experimental/peripheral-fabric/targets/dspic_can/check_host.py)
pin the exact bytes used. Those upstream licenses remain applicable to separately
acquired dependencies. The Linux ISO-TP driver is an independent operating-system
peer; its implementation is not bundled. Upstream filenames and API symbols in
manifests remain unchanged for compatibility and provenance.

### Native Touch acquisition inputs

The public Touch contracts, adapters, configuration helpers and host doubles are
independently written source. Native CK/AK512 acquisition uses separately acquired
Microchip Touch **4.4.0** archives, selected headers and templates, subject to
their vendor terms. No vendor Touch library, header/template payload or generated
firmware is included in this source snapshot. The public evaluation packer does
not add native Touch firmware to its ordinary-I/O image set.

The [Touch notice](../experimental/normal-port-extender/touch/NOTICE_MICROCHIP_TOUCH_JA.md)
and pinned acquisition helper define the dependency boundary. The project license
does not relicense vendor inputs or determine distribution rights for linked firmware.

### Compilers and device packs

Vendor compilers, complete device packs, optional SDKs, and tools are installed
separately. They retain their respective terms. Their downloaded archives,
toolchain trees, and generated binaries are not bundled in this source snapshot.
A build script referring to a public download does not grant a redistribution
license for that download.

Preserve relevant attribution when modifying derived files and identify the
changes. New third-party code requires a recorded origin and compatible license
before it enters a published snapshot. Vendor names and trademarks belong to
their owners; no endorsement is claimed.
