# dsPIC33AK128MC106 evaluation image

Exact board: Microchip EV74H48A Rev 5 plus EV02G02A Rev 4, mounted
dsPIC33AK128MC106. This is the `ak106` normal Extender build, separate from
the unbound `ak` MC105 build and the AK512MPS506 IIR/audio work.

The complete Japanese wiring, Windows programming, first-run procedure,
authority and HIL checklist are in
[AK_EV74H48A_EV02G02A_JA.md](../../docs/evaluation/AK_EV74H48A_EV02G02A_JA.md).

The adapter compiles against `p33AK128MC106.h` and `p33AK128MC106.gld`.
Shared SPI1/SCCP1/ADC1 code remains in the MC105 directory. Only the MC106
adapter enables its 64-pin bonded RP ranges and extra RPOR6/10/15 registers.
ADC logical channel 0 selects AN6/RP8/RA7 (the board potentiometer).
No master HAL or clock startup is linked.

Boot uses `pe_init_host_session`: pins are initialized safe and SPI advertises
NEEDS_SESSION until the exclusive host reserves and sends a fresh session.
There are no target flash writes and no cross-reset adversarial replay claim.
The five-second lease is cooperative; no independent safety watchdog exists.

The exact MC106 generated register fixture and the concrete board descriptor
are linked into `ak106_register_driver.c`. That regression covers the actual
transport/PPS directions, safe boot before SESSION/ARM, GPIO/LED0, SCCP/LED1,
ADC pot mapping, session adoption/rekey rejection, lease/stop and ADC failure.
This is a host simulation. Real XC-DSC compile/link and physical HIL have
separate evidence and cannot be inferred from it.
