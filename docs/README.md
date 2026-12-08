# Documentation

[Home](../README.md) · [日本語](../README.ja.md) · [Repository map](REPOSITORY_MAP.md)

Start with the [support and verification matrix](../SUPPORT_MATRIX.md).
It separates exact-device compiler results, physical-board eligibility, and
experimental limitations.

## Choose a task

| Task | Guide |
| --- | --- |
| Run or change the project | [Development](DEVELOPMENT.md), [verification](verification.md), [contributing](../CONTRIBUTING.md) |
| Understand native behavior | [HAL contract](contracts/HAL_CONTRACT.md) |
| Move STM32 / CMSIS application code | [Migration architecture](migration/ARM_MIGRATION.md) |
| Assess a project offline | [English guide](MIGRATION_ACCELERATOR.md), [日本語](MIGRATION_ACCELERATOR.ja.md) |
| Investigate CPU-less operation | [Q35 research overview](../experimental/q35-cpu-less/README.md), [日本語](../experimental/q35-cpu-less/README.ja.md) |
| Explore GPIO/PWM/ADC extension | [Normal Port Extender](../experimental/normal-port-extender/README.md), [日本語スタートガイド](../experimental/normal-port-extender/START_HERE_JA.md) |
| Add Touch services | [CK/AK512 buttons, sliders and wheels](../experimental/normal-port-extender/touch/EVALUATION_JA.md), [MTCH2120](../experimental/normal-port-extender/touch/MTCH2120.md) |
| Carry RCP over CAN FD | [Peripheral Fabric](../experimental/peripheral-fabric/README.md), [integration contract](../experimental/peripheral-fabric/docs/RCP_OVER_CAN_FD.md) |
| Simulate or process sensor data | [Virtual EEPROM](../experimental/virtual-device/README.md), [ToF correlation](../experimental/ultrasonic-tof/README.md) |
| Screen cycles, RAM and traffic | [Peripheral Fabric resource analysis](PERIPHERAL_FABRIC_RESOURCES.md) |
| Study control and formal methods | [AK512 FOC, LAN9253 and archived Lean proof scope](AK512_FOC_LAN9253_LEAN4.md) |
| Review a source release | [Publication](PUBLICATION.md), [third-party provenance](THIRD_PARTY.md), [changelog](../CHANGELOG.md) |

## Migration contracts and examples

- [CMSIS-Driver profile](migration/CMSIS_DRIVER_PROFILE.md)
- [STM32 HAL profile](migration/STM32_HAL_PROFILE.md)
- [Physical validation plan](migration/ARM_MIGRATION_HIL_PLAN.md)
- [Actual migrated applications](../examples/migration/actual/)
- [Representative firmware build guide](../examples/migration/stm32-representative/FIRMWARE_BUILD.md)
- [Assessment rules, schemas, and fixtures](../migration/README.md)
- [Standalone offline reports](customer/OFFLINE_REPORTING.md)
- [Privacy and assessment authority](MIGRATION_PRIVACY_AND_AUTHORITY.md)

## Experiments and boards

- [Experimental project index](../experimental/README.md)
- [Normal Port Extender evaluation](../experimental/normal-port-extender/EVALUATION_JA.md)
- [AK MC106 evaluation-board wiring](evaluation/AK_EV74H48A_EV02G02A_JA.md)
- [Q35 managed Port Extender](q35-managed-port-extender.md)
- [Q35 hardware-only SPI/DMA mailbox](q35-hardware-mailbox.md)
- [Q35 R3 protocol and architecture](q35-true-cpu-less-r3.md)
- [Board profiles](../boards/) and [current qualification status](../SUPPORT_MATRIX.md)

## Project policies

[Security](../SECURITY.md) · [Roadmap](../ROADMAP.md) ·
[Implementation rules](../AGENTS.md) · [License](../LICENSE) · [Notices](../NOTICE)

English documentation is canonical. Japanese entry guides explain the same
preview boundaries. Results apply to the recorded configuration and command;
no host or compiler result closes an unmeasured hardware gate.
