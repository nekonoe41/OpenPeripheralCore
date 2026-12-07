# Clock-margin research and 800-SOS matrix

**Research-only**, alongside nominal improvements and the pre-HIL handoff. Hypotheses: dsPIC33AK512MPS506/MPS512 **CPU 365 MHz**, dsPIC33CK1024MP710 **instruction-cycle clock FCY 200 MHz**. No support, safety, timing, sample or operation claim at those settings. Defaults stay at the documented nominal profiles. No device writes, voltage changes, actual clock use, firmware flash, or hardware experiments are part of this milestone.

## What must be true before frequency helps

- AK: documented 200 MHz core product. CLKGEN1 supplies CPU and peripheral bus clock domains. Some peripheral module clocks are separately sourced, but this **does not establish** that shared bus, Flash fetch, SRAM, DMA/SFR crossing can remain qualified if the CPU source changes. Verify ratios and actual silicon/power/temperature conditions for each exact device revision before inferring.
- CK: reference is 100 MIPS under documented conditions; FOSC is divided by two to get FCY. **FOSC=200 MHz is FCY=100 MHz**, not the CPU-speed research target. FCY=200 MHz would imply FOSC=400 MHz under that relation, outside the validated target covered here. Auxiliary peripheral PLL is not an instruction-cycle speed license.
- Cross-check timing domain and rated operating limits for PLL/clock distribution, Flash wait states/ECC, RAM, bus/DMA arbitration, timer timestamps and peripheral reset. I²S sample clock/frame cadence, CAN FD bit timing, SPI, I²C, PWM and ADC triggers retain independent external requirements. Don't export a faster core result as an end-to-end improvement when transport or bus stalls dominate.
- Documented SFRs use exact device/DFP/errata provenance. Registers or bits present in an official pack but not yet documented for the target are *unverified*. Unverified and reserved settings cannot be promoted or written blindly; no disabling clock monitors, ECC or protections. Metadata matching is not approval to repurpose a diagnostic/test switch.

## Combined 800-SOS experiment

Use the exact same workloads, cycles counter, channel/section counts, numerical gates and peripheral timing for: (1) baseline nominal, (2) optimized nominal, (3) baseline experimental, (4) optimized experimental. Rows 3/4 stay hypothetical without an authorized later hardware study. Keep physically executed versus exactly shared logical SOS distinct. At constant 48 kHz the theoretical wall-clock budget grows with frequency, but effective PMU cycles and correctness do not follow from arithmetic. Lean applies to the bounded behavior of an identified ELF; it cannot verify out-of-spec silicon timing. Protect the independent nominal 800-stage goal and standard pre-HIL images.

## First deliverables

- OMP: offline typed clock-domain/units/evidence checker and fail-closed tests; board firmware untouched.
- Agy Neon High: independent public-spec feasibility/failure analysis in parallel. Review the implementation later, before adopting any candidate. No speculative register values in released code.
- Candidate decision first identifies which constraint actually limits progress, and records unsupported/unverified vs nominal. Any later authorized bench research requires a separate isolated image and explicit scope, with independent robust timing and thermal/current observation. It must never become a default profile or substitute for nominal conformance.

Primary references: [AK clocking architecture](https://developerhelp.microchip.com/xwiki/bin/view/products/mcu-mpu/dspic/33a/osc-dd/clocking-system/), [AK documented device family](https://www.microchip.com/en-us/solutions/technologies/motor-control-and-drive/motor-control-products/dspic33-digital-signal-controllers), [CK CPU clock relation](https://onlinedocs.microchip.com/oxy/GUID-469A9E6E-3954-4CBA-A0EA-20BD77D40B54-en-US-4/GUID-95E1FC13-C486-47B8-B0E7-B87D5002CD46.html), [CK supported product](https://www.microchip.com/en-us/product/dsPIC33CK1024MP710).
