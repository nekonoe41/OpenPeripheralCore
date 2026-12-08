# Peripheral Fabric resource screening and applications

The portable helper [tools/fabric_budget.py](../tools/fabric_budget.py) calculates per-core cycle budgets, explicit aggregate RAM capacity and reservation, exact periodic event counts, collection delay and untagged Ethernet wire-time lower bounds including preamble and IFG. Capacity is mandatory; device facts and any reserved RAM must be supplied independently. Missing WCET/reservation/core ownership is UNKNOWN. Necessary bounds do not prove deadlines, bank accessibility, PLCA scheduling or physical behavior.

```sh
PYTHONPATH=tools python3 -m unittest discover -s tests/host -p test_fabric_budget.py -v
```

Applications: use the existing normal Port Extender for GPIO/PWM/ADC/Touch; virtual-device fixtures for Mini-ATE and sensor/EEPROM simulation; high-rate local sampling/diagnostics for vibration/current/IMU; local closed-loop actuators and power control where real protection/deadline contracts exist; time-triggered I/O and audio only where actual clock and bandwidth budgets fit. The ultrasonic reference and virtual-device model are experimental Host assets, not complete drivers.

Existing public-device targets and boards must be checked against the repository's exact-target authority. Examples: PIC32CM1216MC00048 (16 KiB), dsPIC33CK256MP508 (24 KiB), dsPIC33AK128MC105/106 (16 KiB), dsPIC33AK512MPS506 (64 KiB). Device RAM alone does not establish software fit. CAN FD availability must be verified by exact part; do not assume support in all PIC32CM/AK/CK variants. Reuse the independent IIR/audio project and existing acquisition development, not another stack.

Public reference sources: [PIC32CM MC00 family DS60001638](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU32/ProductDocuments/DataSheets/PIC32CM-MC00-Family-Data-Sheet-DS60001638.pdf), [dsPIC33CK MP508 family DS70005349](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU16/ProductDocuments/DataSheets/dsPIC33CK256MP508-Family-Data-Sheet-DS70005349.pdf), [AK128 family table](https://onlinedocs.microchip.com/oxy/GUID-04B5982F-17EC-4A6E-B7FE-72DF0A5463B9-en-US-3/GUID-82B306C7-6E52-4AFA-9ED8-B6D3E5362795.html), [AK512 family table](https://onlinedocs.microchip.com/oxy/GUID-E48B4A26-F201-4F0A-BCBA-16461582816A-en-US-4/GUID-0EF5928A-2A54-4333-B01C-0BF4AD71FE4E.html). These are design-screen inputs, not newly measured results.
