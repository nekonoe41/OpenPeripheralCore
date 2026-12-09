# Multi-board HIL preparation (roadmap proposal)

Development-preview evidence will be separated by target: host contract, exact vendor build, simulation, prepared physical test recipe, and hardware run. A passing host simulation or compiler build is not physical qualification. Planned handoff first, physical tests later in a controlled bench session.

- First exact reference candidates: dsPIC33AK512MPS512 with EV74H48A + EV80L65A, dsPIC33CK1024MP710 with EV97U97A, and PIC32CM1216MC00048 with EV15N46A. The existing dsPIC33CK256MP508 remains a separate target. Reuse one low-voltage ADC-to-PWM test contract where supported, with board-specific pin, voltage, clock, exact-image and measurement boundaries.
- CAN FD endpoint: preserve logical commands and semantics across transport adapters. Use the [Microchip TC18 RCP Simulator](https://github.com/MicrochipTech/tc18-rcp-simulator) as an independent semantic reference; its native transport is not CAN FD. A project-specific CAN FD mapping and a future native LAN866x binding are separate targets. No physical or wire interoperability claim.
- Selective exports only. Announce unsupported peripherals and unrun tests, list authorized physical inputs/outputs, and pin dependencies without redistributing vendor packages. Do not promote hardware or release status until the relevant evidence has been reviewed.

See [portfolio roadmap](ROADMAP-PORTFOLIO.md) and [moonshot](ROADMAP-MOONSHOT.md).
