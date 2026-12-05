#!/usr/bin/env python3
"""Fail-closed verifier for the PIC18F56Q35 managed Port Extender."""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGET = ROOT / "targets/pic18f56q35/experimental"
HEADER = TARGET / "q35_managed_port_extender.h"
PROTO_H = TARGET / "q35_managed_protocol.h"
PROTO_C = TARGET / "q35_managed_protocol.c"
SOURCE = TARGET / "q35_managed_port_extender.c"
MAIN = TARGET / "q35_managed_port_extender_main.c"
DOC = ROOT / "docs/q35-managed-port-extender.md"
AUTHORITY = ROOT / "authority/q35-managed-port-extender.json"
FRAME_TOOL = ROOT / "tools/q35_managed_frame.py"
BUILD_TOOL = ROOT / "tools/build_q35_managed_port_extender.py"
HOST_TEST = ROOT / "tests/host/test_q35_managed_protocol.c"

texts = {
    "header": HEADER.read_text(encoding="utf-8"),
    "proto_h": PROTO_H.read_text(encoding="utf-8"),
    "proto_c": PROTO_C.read_text(encoding="utf-8"),
    "source": SOURCE.read_text(encoding="utf-8"),
    "main": MAIN.read_text(encoding="utf-8"),
    "doc": DOC.read_text(encoding="utf-8"),
    "frame_tool": FRAME_TOOL.read_text(encoding="utf-8"),
    "build_tool": BUILD_TOOL.read_text(encoding="utf-8"),
}
authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))
checks: list[tuple[str, bool]] = []


def require(name: str, text: str, pattern: str) -> None:
    checks.append((name, re.search(pattern, text, re.M | re.S) is not None))


def forbid(name: str, text: str, pattern: str) -> None:
    checks.append((name, re.search(pattern, text, re.M | re.S) is None))


require("managed implementation version 1.1.0", texts["header"],
        r"VERSION_MAJOR\s+UINT8_C\(1\).*?VERSION_MINOR\s+UINT8_C\(1\).*?VERSION_PATCH\s+UINT8_C\(0\)")
require("protocol version 2", texts["proto_h"], r"PROTOCOL_VERSION\s+UINT8_C\(2\)")
require("fixed eight-byte wire frame", texts["proto_h"], r"FRAME_BYTES\s+UINT8_C\(8\)")
require("command magic A5", texts["proto_h"], r"COMMAND_MAGIC\s+UINT8_C\(0xA5\)")
require("response magic 5A", texts["proto_h"], r"RESPONSE_MAGIC\s+UINT8_C\(0x5A\)")
require("command version byte is byte 5", texts["proto_h"], r"CMD_VERSION\s*=\s*5u")
require("explicit output enable flag", texts["proto_h"], r"FLAG_OUTPUT_ENABLE\s+UINT8_C\(0x01\)")
require("clear sticky flag", texts["proto_h"], r"FLAG_CLEAR_STICKY\s+UINT8_C\(0x02\)")
require("unified comm error status", texts["proto_h"], r"STATUS_COMM_ERROR\s+UINT8_C\(0x08\)")
require("lease expiry status", texts["proto_h"], r"STATUS_LEASE_EXPIRED\s+UINT8_C\(0x10\)")
require("PWM busy status", texts["proto_h"], r"STATUS_PWM_BUSY\s+UINT8_C\(0x20\)")
forbid("obsolete split CRC/frame status absent", texts["proto_h"], r"STATUS_CRC_ERROR|STATUS_FRAME_ERROR")
require("CRC-8 ATM implementation", texts["proto_c"], r"crc.*?0x80.*?0x07")
require("protocol version validated", texts["proto_c"], r"CMD_VERSION.*?PROTOCOL_VERSION.*?BAD_VERSION")
require("reserved byte validated", texts["proto_c"], r"CMD_RESERVED.*?BAD_RESERVED")
require("CRC checked before valid", texts["proto_c"], r"q35_managed_crc8.*?BAD_CRC.*?COMMAND_VALID")
require("response carries ack", texts["proto_c"], r"RSP_ACK_SEQUENCE.*?ack_sequence")
require("response carries GPIO PWM and port readback", texts["proto_c"], r"RSP_APPLIED_GPIO.*?RSP_APPLIED_PWM.*?RSP_PORTD_SAMPLE")
require("response carries 10-bit ADC", texts["proto_c"], r"0x03FF.*?RSP_STATUS_ADC_HI.*?RSP_ADC_LO")
require("host encoder emits protocol v2", texts["frame_tool"], r"PROTOCOL_VERSION\s*=\s*0x02.*?bytearray\(\[CMD_MAGIC,\s*seq,\s*flags,\s*gpio,\s*pwm,\s*PROTOCOL_VERSION")
require("exact build evidence reports protocol v2", texts["build_tool"], r'"protocol_version"\s*:\s*2')

require("RB1 MISO PPS exact", texts["source"], r"SPI_SDO_PPS\s+UINT8_C\(0x1B\).*?RB1PPS\s*=\s*Q35_MANAGED_SPI_SDO_PPS")
require("SPI1 RX DMA selector exact", texts["source"], r"DMA_IRQ_SPI1_RX\s+UINT8_C\(0x34\)")
require("SPI1 TX DMA selector exact", texts["source"], r"DMA_IRQ_SPI1_TX\s+UINT8_C\(0x35\)")
require("SPI full duplex client", texts["source"], r"SPI_CON2\s+UINT8_C\(0x03\)")
require("EOS interrupt enabled", texts["source"], r"SPI_EOSIE\s+UINT8_C\(0x10\).*?SPI1INTE\s*=\s*Q35_MANAGED_SPI_EOSIE")
require("RX has ninth-byte sentinel", texts["source"], r"RX_STORAGE_BYTES\s+UINT8_C\(9\)")
require("RX DMA destination increment and DSTP", texts["source"], r"DMA_RX_CON1\s+UINT8_C\(0x60\)")
require("TX DMA source increment and SSTP", texts["source"], r"DMA_TX_CON1\s+UINT8_C\(0x03\)")
require("RX source is SPI1RXB", texts["source"], r"q35_managed_configure_dma.*?SPI1RXB")
require("TX destination is SPI1TXB", texts["source"], r"q35_managed_configure_dma.*?SPI1TXB")
require("length guard checks remaining one", texts["source"], r"rx_remaining\s*==\s*UINT16_C\(1\)")
require("overlength guard checks DMA1DCNTIF", texts["source"], r"DMA1DCNTIF.*?rx_reloaded")
require("SS fault rejects command", texts["source"], r"ss_fault.*?exact_length")
require("RX overflow rejects command", texts["source"], r"spi_flags.*?0x04.*?exact_length")
require("invalid length sets comm error", texts["source"], r"exact_length\s*==\s*0u.*?STATUS_COMM_ERROR")
require("invalid command sets comm error", texts["source"], r"q35_managed_validate_command.*?COMMAND_VALID.*?else.*?STATUS_COMM_ERROR")
require("MISO underflow sets comm error", texts["source"], r"spi_flags.*?0x02.*?STATUS_COMM_ERROR")
require("SPI recycled every EOS", texts["source"], r"q35_managed_service_eos.*?SPI1CON0\s*=\s*UINT8_C\(0x00\).*?q35_managed_rearm_spi")
require("TX rearmed before RX", texts["source"], r"q35_managed_rearm_spi.*?DMA_TX.*?Q35_MANAGED_DMA_ENABLE_TRIGGER.*?DMA_RX.*?Q35_MANAGED_DMA_ENABLE_TRIGGER")

require("RF4 remains high-Z before output enable", texts["source"], r"q35_managed_configure_pins_pps.*?TRISF\s*\|=\s*Q35_MANAGED_PWM_RF4_MASK")
forbid("PWM configure does not arm output", texts["source"],
       r"static\s+void\s+q35_managed_configure_pwm\s*\(void\)\s*\{[^}]*PWM1CON\s*=\s*Q35_MANAGED_PWM_ENABLE")
require("first enable programs PWM before driving RF4", texts["source"], r"s_output_enabled\s*==\s*0u.*?PWM1S1P1H\s*=\s*pwm.*?PWM1CON\s*=\s*Q35_MANAGED_PWM_ENABLE.*?TRISF\s*&=")
require("PWM change checks LD before parameter write", texts["source"], r"pwm\s*!=\s*s_applied_pwm.*?PWM1CONbits\.LD\s*!=\s*0u.*?return\s+0u.*?PWM1S1P1H\s*=\s*pwm")
require("unchanged PWM permits GPIO commit", texts["source"], r"pwm\s*!=\s*s_applied_pwm.*?LATD\s*=\s*gpio")
require("PWM busy is dynamically reported", texts["source"], r"PWM1CONbits\.LD\s*!=\s*0u.*?STATUS_PWM_BUSY")
require("busy command does not advance ack", texts["source"], r"accepted\s*==\s*0u.*?return\s+0u.*?s_ack_sequence\s*=\s*command")
require("accepted enable alone reloads lease", texts["source"], r"q35_managed_try_apply_enabled_image.*?s_lease_ticks\s*=\s*Q35_MANAGED_LEASE_TICKS")
require("disable command forces safe outputs", texts["source"], r"else\s*\{\s*q35_managed_disable_outputs\(\)")
require("safe output disables PWM and high-Z RF4", texts["source"], r"q35_managed_disable_outputs.*?PWM1CON\s*=\s*UINT8_C\(0x00\).*?TRISF\s*\|=\s*Q35_MANAGED_PWM_RF4_MASK.*?LATD\s*=\s*UINT8_C\(0x00\)")
require("lease is nominal 100 ms", texts["header"], r"LEASE_TICK_MS\s+UINT8_C\(10\).*?LEASE_TICKS\s+UINT8_C\(10\).*?LEASE_MS\s+UINT16_C\(100\)")
require("Timer0 is 10 ms tick", texts["source"], r"T0CON1\s+UINT8_C\(0x46\).*?T0CON0\s+UINT8_C\(0x89\).*?TMR0H\s+UINT8_C\(249\)")
require("lease expiry disables outputs", texts["source"], r"q35_managed_service_lease_tick.*?q35_managed_disable_outputs.*?STATUS_LEASE_EXPIRED")
require("clear sticky only after accepted commit", texts["source"], r"q35_managed_try_accept_command.*?accepted\s*==\s*0u.*?return\s+0u.*?FLAG_CLEAR_STICKY.*?s_sticky_status\s*=\s*0u")

require("EOS copies stable command snapshot", texts["source"], r"uint8_t\s+command\[Q35_MANAGED_FRAME_BYTES\].*?command\[i\]\s*=\s*s_rx_dma\[i\].*?q35_managed_validate_command\(command\)")
forbid("volatile RX buffer is not cast away", texts["source"], r"const\s+uint8_t\s*\*.*s_rx_dma|\(const\s+uint8_t\s*\).*s_rx_dma")
require("ADC latest completed sample captured", texts["source"], r"ADIF.*?ADRES.*?s_adc_valid")
require("interrupt priority mode explicitly disabled", texts["source"], r"INTCON0bits\.IPEN\s*=\s*0u.*?PIE6bits\.SPI1IE\s*=\s*1u.*?PIE8bits\.TMR0IE\s*=\s*1u.*?INTCON0bits\.GIE\s*=\s*1u")
require("CPU enters Idle", texts["source"], r"CPUDOZE.*?SLEEP\(\)")
require("main closes return path", texts["main"], r"q35_managed_port_extender_idle_forever\(\).*?return\s+0")

require("MISO response is one transaction delayed", texts["doc"], r"transaction N.*?transaction N-1")
require("wire protocol v2 is documented", texts["doc"], r"protocol version.*?0x02")
require("protocol v1/v2 fail-closed boundary documented", texts["doc"], r"protocol-v1 host.*?rejected by v2.*?v2 host.*?original v1")
require("full-state process image deliberate", texts["doc"], r"no partial-update opcode")
require("PWM busy retry documented", texts["doc"], r"PWM_BUSY.*?retry")
require("HIL stays open", texts["doc"], r"HIL_NOT_RUN")

checks.append(("authority target exact", authority.get("target") == "PIC18F56Q35"))
checks.append(("authority board exact", authority.get("board") == "EV55P36A"))
checks.append(("authority implementation version", authority.get("implementation_version") == "1.1.0"))
checks.append(("authority protocol version", authority.get("protocol_version") == 2))
checks.append(("authority physical HIL open", authority.get("physical_hil") == "HIL_NOT_RUN"))
selectors = authority.get("selectors", {})
expected = {
    "spi1_sdi_pps_rb0": "0x08",
    "spi1_sck_pps_rb2": "0x0A",
    "spi1_ss_pps_ra7": "0x07",
    "spi1_sdo_pps_rb1": "0x1B",
    "pwm1_s1p1_pps_rf4": "0x0E",
    "adc_rf0_anf0": "0x28",
    "dma_spi1_rx": "0x34",
    "dma_spi1_tx": "0x35",
}
checks.append(("selector authority closed", all(isinstance(selectors.get(k), dict) and selectors[k].get("value") == v for k, v in expected.items())))
contract = authority.get("managed_contract", {})
checks.append(("authority eight-byte wire", contract.get("frame_bytes") == 8))
checks.append(("authority command version byte", contract.get("command_version_byte") == 5 and contract.get("command_version_value") == 2))
checks.append(("authority nine-byte RX storage", contract.get("rx_dma_storage_bytes") == 9))
checks.append(("authority one-frame response delay", contract.get("response_delay_transactions") == 1))
checks.append(("authority lease 100 ms", contract.get("lease_ms") == 100))
checks.append(("authority conservative interframe gap", contract.get("initial_bringup_interframe_gap_us") == 100 and contract.get("interframe_gap_authority") == "PREHIL_CONSERVATIVE_NOT_CHARACTERIZED"))

forbid("managed source does not redefine hardware-only API", texts["source"], r"q35_hw_endpoint_")

parser = argparse.ArgumentParser()
parser.add_argument("--output", type=pathlib.Path)
parser.add_argument("--run-host-test", action="store_true")
args = parser.parse_args()

if args.run_host_test:
    build = ROOT / "build/q35-managed-host"
    build.mkdir(parents=True, exist_ok=True)
    exe = build / "test_q35_managed_protocol"
    cmd = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", str(PROTO_C), str(HOST_TEST), "-o", str(exe)]
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)
    subprocess.run([str(exe)], check=True)
    checks.append(("host protocol executable passed", True))

failed = [name for name, ok in checks if not ok]
for name, ok in checks:
    print(("PASS" if ok else "FAIL"), "-", name)

evidence = {
    "schema_version": 2,
    "gate": "Q35_MANAGED_PORT_EXTENDER_PREHIL_STATIC",
    "target": "PIC18F56Q35",
    "board": "EV55P36A",
    "implementation_version": "1.1.0",
    "protocol_version": 2,
    "physical_hil": "HIL_NOT_RUN",
    "failure_count": len(failed),
    "checks": [{"description": name, "passed": ok} for name, ok in checks],
}
if args.output:
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n", encoding="utf-8")

if failed:
    print(f"Q35 managed Port Extender verifier: FAIL ({len(failed)}/{len(checks)})")
    sys.exit(1)
print(f"Q35 managed Port Extender verifier: PASS ({len(checks)} checks)")
