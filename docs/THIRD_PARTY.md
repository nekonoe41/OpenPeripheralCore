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

Vendor compilers, complete device packs, optional SDKs, and tools are installed
separately. They retain their respective terms. Their downloaded archives,
toolchain trees, and generated binaries are not bundled in this source snapshot.
A build script referring to a public download does not grant a redistribution
license for that download.

Preserve relevant attribution when modifying derived files and identify the
changes. New third-party code requires a recorded origin and compatible license
before it enters a published snapshot. Vendor names and trademarks belong to
their owners; no endorsement is claimed.
