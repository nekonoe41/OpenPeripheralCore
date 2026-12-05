#!/usr/bin/env python3
"""Fail-closed source, authority, and CI verifier for Q35 endpoint v2.3."""
from __future__ import annotations
import argparse, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "targets/pic18f56q35/experimental/q35_hw_endpoint.c"
HEADER = ROOT / "targets/pic18f56q35/experimental/q35_hw_endpoint.h"
MAIN = ROOT / "targets/pic18f56q35/experimental/q35_hw_endpoint_main.c"
PROFILE = ROOT / "boards/profiles/pic18f56q35-cnano-ev55p36a.json"
DOC = ROOT / "docs/q35-hardware-mailbox.md"
BUILD = ROOT / "tools/build_q35_hw_endpoint.py"
DFP_VERIFY = ROOT / "tools/verify_q35_hw_endpoint_dfp.py"
WORKFLOW = ROOT / ".github/workflows/vendor.yml"
AUTHORITY = ROOT / "authority/q35-hw-endpoint-selectors.json"

checks: list[tuple[str, bool]] = []
def require(text: str, desc: str, pattern: str) -> None:
    checks.append((desc, re.search(pattern, text, re.M | re.S) is not None))
def forbid(text: str, desc: str, pattern: str) -> None:
    checks.append((desc, re.search(pattern, text, re.M | re.S) is None))
def ordered(text: str, desc: str, needles: tuple[str, ...]) -> None:
    pos = [text.find(n) for n in needles]
    checks.append((desc, all(p >= 0 for p in pos) and pos == sorted(pos)))

source = SOURCE.read_text(encoding="utf-8")
header = HEADER.read_text(encoding="utf-8")
main_source = MAIN.read_text(encoding="utf-8")
doc = DOC.read_text(encoding="utf-8")
build = BUILD.read_text(encoding="utf-8")
dfp_verify = DFP_VERIFY.read_text(encoding="utf-8")
workflow = WORKFLOW.read_text(encoding="utf-8")
profile = json.loads(PROFILE.read_text(encoding="utf-8"))
authority = json.loads(AUTHORITY.read_text(encoding="utf-8"))

require(header, "implementation version 2.3.0",
        r"VERSION_MAJOR\s+UINT8_C\(2\).*?VERSION_MINOR\s+UINT8_C\(3\).*?VERSION_PATCH\s+UINT8_C\(0\)")
require(header, "wire protocol remains v1", r"WIRE_PROTOCOL_VERSION\s+UINT8_C\(1\)")
require(header, "fixed four-byte frame", r"FRAME_BYTES\s+UINT8_C\(4\)")
require(header, "target-private contract", r"deliberately target-private")

for desc, pattern in (
    ("RB0 SDI PPS", r"Q35_CNANO_SPI_SDI_PPS\s+UINT8_C\(0x08\)"),
    ("RB2 SCK PPS", r"Q35_CNANO_SPI_SCK_PPS\s+UINT8_C\(0x0A\)"),
    ("RA7 SS PPS", r"Q35_CNANO_SPI_SS_PPS\s+UINT8_C\(0x07\)"),
    ("RF4 PWM PPS", r"Q35_CNANO_PWM1_PPS\s+UINT8_C\(0x0E\)"),
    ("RF0 ADC channel", r"Q35_CNANO_ADC_RF0\s+UINT8_C\(0x28\)"),
    ("DMA1 DCNT request", r"Q35_DMA_IRQ_DMA1_DCNT\s+UINT8_C\(0x19\)"),
    ("SPI1 RX request", r"Q35_DMA_IRQ_SPI1_RX\s+UINT8_C\(0x34\)"),
    ("PWM auto-load exact DMA2 selector", r"Q35_PWM_AUTOLOAD_DMA2_DCNT\s+UINT8_C\(0x0C\)"),
): require(source, desc, pattern)
forbid(source, "0x0D is never treated as DMA3 PWM load", r"Q35_PWM_AUTOLOAD_DMA3|PWM1LDS\s*=\s*UINT8_C\(0x0D\)")
forbid(source, "DMA4 manual PWM load path removed", r"q35_dma4_commit_pwm_load|s_pwm_load_command")
require(source, "PWM1LDS uses DMA2 completion", r"PWM1LDS\s*=\s*Q35_PWM_AUTOLOAD_DMA2_DCNT")
require(source, "source comment guards exact 0x0D ZCD meaning", r"0x0D\s*=\s*ZCD1_OUT")

require(source, "PPS protected lock", r"PPSLOCK\s*=\s*UINT8_C\(0x55\).*?PPSLOCK\s*=\s*UINT8_C\(0xAA\).*?PPSLOCKbits\.PPSLOCKED\s*=\s*1u")
require(source, "priority protected lock", r"PRLOCK\s*=\s*UINT8_C\(0x55\).*?PRLOCK\s*=\s*UINT8_C\(0xAA\).*?PRLOCKbits\.PRLOCKED\s*=\s*1u")
forbid(source, "no whole-register PPS terminal write", r"PPSLOCK\s*=\s*UINT8_C\(0x01\)")
forbid(source, "no whole-register PRLOCK terminal write", r"PRLOCK\s*=\s*UINT8_C\(0x01\)")

require(source, "DMA1 cyclic mailbox", r"q35_dma1_spi_to_mailbox.*?DMAnCON1\s*=\s*Q35_DMA_DST_INCREMENT.*?DMAnDSZL\s*=\s*Q35_HW_ENDPOINT_FRAME_BYTES.*?DMAnSIRQ\s*=\s*Q35_DMA_IRQ_SPI1_RX")
require(source, "DMA2 is PWM consumer", r"q35_dma2_commit_pwm_duty.*?Q35_HW_ENDPOINT_FRAME_PWM_DUTY.*?PWM1S1P1H.*?DMAnSIRQ\s*=\s*Q35_DMA_IRQ_DMA1_DCNT")
require(source, "DMA3 is GPIO consumer", r"q35_dma3_commit_gpio.*?Q35_HW_ENDPOINT_FRAME_GPIO.*?LATD.*?DMAnSIRQ\s*=\s*Q35_DMA_IRQ_DMA1_DCNT")
require(source, "DMA4 is explicitly unused priority", r"DMA4PR\s*=\s*UINT8_C\(0x07\).*?unused by implementation v2\.3")
require(source, "DMA priority order", r"DMA1PR\s*=\s*UINT8_C\(0x00\).*?DMA2PR\s*=\s*UINT8_C\(0x01\).*?DMA3PR\s*=\s*UINT8_C\(0x02\).*?MAINPR\s*=\s*UINT8_C\(0x07\)")
require(source, "DMA flags cleared", r"q35_clear_dma_flags.*?DMA1DCNTIF\s*=\s*0u.*?DMA2DCNTIF\s*=\s*0u.*?DMA3DCNTIF\s*=\s*0u")
require(source, "safe stop disables all four DMA channels", r"q35_disable_dma_channels.*?Q35_DMA_CHANNEL_1.*?Q35_DMA_CHANNEL_2.*?Q35_DMA_CHANNEL_3.*?Q35_DMA_CHANNEL_4")
require(source, "both consumers arm before producer", r"q35_enable_dma_channels.*?Q35_DMA_CHANNEL_3.*?Q35_DMA_CHANNEL_2.*?Q35_DMA_CHANNEL_1")
ordered(source, "configure-lock-enable order", (
    "q35_configure_spi_client_disabled();",
    "q35_dma1_spi_to_mailbox();",
    "q35_dma2_commit_pwm_duty();",
    "q35_dma3_commit_gpio();",
    "q35_clear_dma_flags();",
    "q35_configure_arbiter_priorities();",
    "if (q35_lock_arbiter() == 0u)",
    "q35_enable_dma_channels();",
    "q35_enable_spi_client();",
))

require(source, "ADC action selects PPS pin", r"ADACT\s*=\s*Q35_ADC_TRIGGER_PPS")
require(source, "ADC action PPS routes SPI SS", r"ADACTPPS\s*=\s*Q35_CNANO_SPI_SS_PPS")
require(source, "SPI client RX-only", r"Q35_SPI_CLIENT_CON2\s+UINT8_C\(0x01\)")
require(source, "SPI starts disabled", r"q35_configure_spi_client_disabled.*?SPI1CON0\s*=\s*UINT8_C\(0x00\)")
require(source, "SPI enabled last", r"q35_enable_spi_client.*?SPI1CON0\s*=\s*UINT8_C\(0x80\)")
require(source, "CPU Idle", r"CPUDOZE\s*\|=\s*UINT8_C\(0x80\).*?SLEEP\(\)")
checks.append(("no ISR implementation", "__interrupt" not in source))

require(header, "safe-stop API declared", r"void\s+q35_hw_endpoint_safe_stop\s*\(void\)")
require(source, "safe stop disables SPI/PWM/ADC", r"q35_hw_endpoint_safe_stop.*?SPI1CON0\s*=\s*UINT8_C\(0x00\).*?PWM1CON\s*=\s*UINT8_C\(0x00\).*?ADCON0\s*=\s*UINT8_C\(0x00\)")
require(source, "safe stop forces GPIO low", r"q35_hw_endpoint_safe_stop.*?LATD\s*=\s*UINT8_C\(0x00\).*?TRISD\s*=\s*UINT8_C\(0x00\)")
require(source, "safe stop leaves RF4 high-Z", r"q35_hw_endpoint_safe_stop.*?ANSELF\s*\|=\s*UINT8_C\(0x10\).*?TRISF\s*\|=\s*UINT8_C\(0x10\)")
require(main_source, "failure invokes safe stop", r"q35_hw_endpoint_initialize\(\)\s*==\s*0u.*?q35_hw_endpoint_safe_stop\(\)")
forbid(main_source, "failure status not driven on LATD", r"LATD\s*=\s*Q35_HW_ENDPOINT_STATUS_INIT_FAILURE")
require(main_source, "debugger-visible terminal RAM", r"volatile\s+uint8_t\s+q35_hw_endpoint_terminal_status")

checks.append(("authority exact target", authority.get("target") == "PIC18F56Q35"))
checks.append(("authority version 2.3.0", authority.get("implementation_version") == "2.3.0"))
checks.append(("authority HIL open", authority.get("physical_hil") == "HIL_NOT_RUN"))
sources = authority.get("authority", [])
pdf_sources = [x for x in sources if isinstance(x, dict) and x.get("kind") == "exact_device_pdf_data_sheet"]
online_sources = [x for x in sources if isinstance(x, dict) and x.get("kind") == "exact_device_online_data_sheet"]
checks.append(("exact PDF receipt sealed", len(pdf_sources) == 1 and pdf_sources[0].get("document_number") == "DS40002671A" and pdf_sources[0].get("sha256") == "76d5f16d818098f4ca74d2e015e81058ca12694b803284c6df8353d94b8efdd2" and pdf_sources[0].get("pwmlds_page") == 552))
checks.append(("exact online family sealed", len(online_sources) == 1 and online_sources[0].get("document_number") == "DS40002671A" and "GUID-0C48BD90-048C-4F4F-9800-5D5269497C89" in online_sources[0].get("url", "")))
selectors = authority.get("selectors", {})
expected = {
    "dma1_destination_count": "0x19",
    "spi1_receive": "0x34",
    "pwm1_autoload_dma1_destination_count": "0x0B",
    "pwm1_autoload_dma2_destination_count": "0x0C",
    "pwm1_lds_zcd1_out": "0x0D",
    "pwm1_lds_reserved": "0x0E",
    "pwm1_s1p1_pps_rf4": "0x0E",
    "adc_trigger_adactpps": "0x01",
    "spi1_sdi_pps_rb0": "0x08",
    "spi1_sck_pps_rb2": "0x0A",
    "spi1_ss_pps_ra7": "0x07",
    "adc_rf0_anf0": "0x28",
}
checks.append(("authority values match exact reviewed oracle", all(isinstance(selectors.get(k), dict) and selectors[k].get("value") == v for k, v in expected.items())))
forbid(json.dumps(authority), "no false DMA3 PWM1LDS selector", r"pwm1_autoload_dma3")
require(dfp_verify, "DFP verifier seals PDF receipt", r"EXACT_PDF_SHA256.*?76d5f16d818098f4ca74d2e015e81058ca12694b803284c6df8353d94b8efdd2")
require(dfp_verify, "DFP verifier seals DMA2/ZCD guard", r"pwm1_autoload_dma2_destination_count.*?0x0C.*?pwm1_lds_zcd1_out.*?0x0D")

require(build, "build reads header version", r"def\s+read_uint8_macro.*?Q35_HW_ENDPOINT_IMPLEMENTATION_VERSION_MAJOR")
require(build, "build records repo/commit", r'"repository"\s*:\s*os\.getenv\("GITHUB_REPOSITORY"\).*?"commit"\s*:\s*os\.getenv\("GITHUB_SHA"\)')
require(workflow, "workflow runs on main push", r"['\"]?on['\"]?:\s*.*?push:\s*.*?branches:\s*.*?main")
require(workflow, "workflow runs the mailbox source gate", r"python3 tools/verify_q35_hw_endpoint\.py")
require(workflow, "workflow compiles the mailbox image", r"python3 tools/build_q35_hw_endpoint\.py")
checks.append(("profile exact board", profile.get("profile_id") == "pic18f56q35-cnano-ev55p36a"))
checks.append(("profile remains HIL_NOT_RUN", profile.get("hil", {}).get("gate") == "HIL_NOT_RUN"))
checks.append(("docs identify v2.3.0", "implementation v2.3.0" in doc.lower()))
checks.append(("docs preserve HIL boundary", "HIL_NOT_RUN" in doc and "not a HIL pass" in doc))
checks.append(("no portable mcu_hal dependency", "mcu_hal/" not in source and "mcu_hal/" not in header))

parser = argparse.ArgumentParser()
parser.add_argument("--output", type=pathlib.Path)
args = parser.parse_args()
failed = [d for d, ok in checks if not ok]
for d, ok in checks:
    print(("PASS" if ok else "FAIL"), "-", d)
evidence = {
    "schema_version": 5,
    "gate": "Q35_HW_ENDPOINT_PREHIL_STATIC",
    "target": "PIC18F56Q35",
    "board": "EV55P36A",
    "implementation_version": "2.3.0",
    "wire_protocol_version": 1,
    "checks": [{"description": d, "passed": ok} for d, ok in checks],
    "failure_count": len(failed),
    "physical_hil": "HIL_NOT_RUN",
    "exact_xc8_compile": "NOT_RUN_BY_THIS_VERIFIER",
}
if args.output:
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n", encoding="utf-8")
if failed:
    print(f"Q35 hardware mailbox verifier: FAIL ({len(failed)}/{len(checks)})")
    sys.exit(1)
print(f"Q35 hardware mailbox verifier: PASS ({len(checks)} checks)")
