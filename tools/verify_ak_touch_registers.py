#!/usr/bin/env python3
"""Exact-DFP-derived host register tests for the separate AK512 touch image.

Extracts only the used SFR layouts into ignored build output. This is register
semantics testing, not execution of vendor firmware or physical HIL evidence.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / "targets/dspic33ak512mps506"
TEST = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ak_touch_extender_internal.h"
void reset_registers(void);
static uint8_t tx[8], rx[8];
static unsigned tx_count, rx_count, cancels;
static pe_t service;
static pe_spi_transport_t transport;
static mcu_hal_status_t touch_status, init_status;
static bool stop_timer_on_read;
mcu_hal_touch_t ak_touch_provider;

uint32_t ak_mock_timer_read(void)
{ uint32_t value = TMR1; if (T1CONbits.ON) ++TMR1;
  if (stop_timer_on_read) T1CONbits.ON = 0u;
  return value; }
static void fifo(void)
{ SPI1STATbits.SPIRBE = !rx_count; SPI1STATbits.SPITBF = tx_count == 8u;
  if (rx_count) SPI1BUF = rx[0]; }
void ak_mock_hook(unsigned event)
{
    if (event == AK_TE_SPI_RESET) { tx_count = rx_count = 0; SPI1STAT = 0; fifo(); }
    else if (event == AK_TE_SPI_WRITE) {
        assert(tx_count < 8u); tx[tx_count++] = (uint8_t)SPI1BUF; fifo();
    } else if (event == AK_TE_SPI_READ) {
        assert(rx_count); --rx_count; memmove(rx, rx + 1, rx_count); fifo();
    } else assert(0);
}
static mcu_hal_status_t touch_poll(void *context, mcu_hal_touch_frame_t *frame)
{ (void)context; (void)frame; return touch_status; }
static void touch_cancel(void *context) { (void)context; ++cancels; }
mcu_hal_status_t ak_touch_provider_initialize(void)
{
    mcu_hal_touch_caps_t c = {.features = MCU_HAL_TOUCH_CAP_BUTTONS,
        .sensor_mask = 3u, .button_mask = 3u};
    mcu_hal_touch_ops_t ops = {touch_poll, touch_cancel};
    /* Safety is established before the real vendor's potentially waiting init. */
    assert(!(LATC & (1u << 8)) && !(TRISC & (1u << 8)));
    assert(!(LATD & (1u << 2)) && !(TRISD & (1u << 2)));
    assert(!(LATD & (1u << 7)));
    if (init_status != MCU_HAL_OK) return init_status;
    return mcu_hal_touch_bind(&ak_touch_provider, &c, &ops, NULL, AK_TOUCH_MAX_AGE);
}
static void reset(void)
{
    ak_touch_extender_shutdown(); reset_registers();
    memset(&service, 0, sizeof(service)); memset(&transport, 0, sizeof(transport));
    tx_count = rx_count = 0; init_status = MCU_HAL_OK; touch_status = MCU_HAL_EBUSY;
    stop_timer_on_read = false;
    CLK1CONbits.COSC = 1u; CLK1CONbits.CLKRDY = 1u;
    PORTA = 1u << 10; SPI1STATbits.SPIRBE = 1u;
}
static void request(uint8_t op, uint32_t sequence, uint32_t arg)
{
    uint8_t frame[PE_FRAME_SIZE]; unsigned i;
    pe_make_request(frame, op, 123u, sequence, arg);
    PORTA &= ~(1u << 10); ak_touch_extender_poll(&transport);
    for (i = 0; i < PE_FRAME_SIZE; ++i) {
        assert(tx_count && rx_count < 8u);
        --tx_count; memmove(tx, tx + 1, tx_count);
        rx[rx_count++] = frame[i]; fifo(); ak_touch_extender_poll(&transport);
    }
    PORTA |= 1u << 10; ak_touch_extender_poll(&transport);
}
static void start_outputs(void)
{
    assert(ak_touch_extender_initialize(&ak_touch_extender_board, 123u,
        &service, &transport) == MCU_HAL_OK);
    assert(RPINR14bits.SDI1R == 39u && RPINR14bits.SCK1R == 55u);
    assert(RPINR15bits.SS1R == 11u && ((RPOR9 >> 24) & 0x7fu) == 25u);
    assert(!SPI1CON1bits.MSTEN && SPI1CON1bits.SSEN && SPI1CON1bits.ENHBUF);
    assert(mcu_hal_time_resolution_us() == 2u && PR1 == UINT32_MAX);
    request(PE_ARM, 1u, 0u); assert(service.armed);
    request(PE_GPIO_WRITE, 2u, 1u); assert(LATC & (1u << 8));
    request(PE_PWM_DUTY, 3u, 500000u); request(PE_PWM_START, 4u, 0u);
    assert(CCP1CON1bits.ON && CCP1PR == 3999u && CCP1RB == 2000u);
    assert(((RPOR12 >> 16) & 0x7fu) == 39u);
}
static void safe(void)
{
    assert(!SPI1CON1bits.ON && !CCP1CON1bits.ON);
    assert(!(LATD & ((1u << 7) | (1u << 2))) && !(LATC & (1u << 8)));
    assert(!transport.initialized && !transport.ready);
    assert(!ak_touch_provider.bound && !mcu_hal_time_is_bound());
}
int main(void)
{
    unsigned before;
    mcu_hal_pwm_actual_t actual;
    reset(); init_status = MCU_HAL_EIO;
    assert(ak_touch_extender_initialize(&ak_touch_extender_board, 123u,
        &service, &transport) == MCU_HAL_EIO);
    assert(!(LATD & (1u << 7)) && !SPI1CON1bits.ON && !T1CONbits.ON);
    reset(); start_outputs(); before = cancels;
    T1CONbits.ON = 0u; /* Frozen tick must never disable lease safety. */
    ak_touch_extender_poll(&transport); safe(); assert(cancels == before + 1u);
    /* Fault is latched until explicit reinitialization/reset. */
    T1CONbits.ON = 1u; ak_touch_extender_poll(&transport);
    assert(!SPI1CON1bits.ON && !CCP1CON1bits.ON);
    reset(); start_outputs(); CLK1DIV = 1u;
    ak_touch_extender_poll(&transport); safe();
    reset(); start_outputs(); PR1 = 999u;
    ak_touch_extender_poll(&transport); safe();
    reset(); start_outputs();
    CCP1STATbits.RBWIP = 1u; stop_timer_on_read = true;
    assert(mcu_hal_pwm_set_duty(0u, 0u, 250000u, &actual) == MCU_HAL_ESTATE);
    ak_touch_extender_poll(&transport); safe();
    reset(); start_outputs(); touch_status = MCU_HAL_EIO;
    ak_touch_extender_poll(&transport);
    assert(service.armed && transport.initialized && SPI1CON1bits.ON && CCP1CON1bits.ON);
    TMR1 = service.activity + service.profile.lease_ticks;
    ak_touch_extender_poll(&transport);
    assert(!service.armed && !(LATC & (1u << 8)) && !CCP1CON1bits.ON);
    ak_touch_extender_shutdown();
    puts("AK512 exact-header register semantics PASS (SPI/PPS/PWM/timebase fault; no HIL)");
    return 0;
}
'''


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dfp-root", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true", help="enable host ASan and UBSan")
    args = parser.parse_args()
    headers = list(args.dfp_root.rglob("p33AK512MPS506.h"))
    if len(headers) != 1:
        parser.error("need exactly one p33AK512MPS506.h in exact MP DFP root")
    header = headers[0].read_text()
    sources = "\n".join(p.read_text() for p in TARGET.glob("*.[ch]"))
    bits = sorted(set(re.findall(r"\b([A-Z][A-Z0-9]*)bits\.", sources)))
    plain = set(re.findall(r"extern volatile uint32_t (\w+)\b", header)) - set(bits)
    plain = sorted(reg for reg in plain if re.search(r"\b" + reg + r"\b", sources))
    fixture = "#ifndef AK512_TEST_XC_H\n#define AK512_TEST_XC_H\n#include <stdint.h>\n"
    fixture += "#define __dsPIC33AK512MPS506__ 1\n"
    for reg in bits:
        match = re.search(r"typedef struct tag" + reg + r"BITS \{(.*?)\} " + reg + r"BITS;", header, re.S)
        if not match or "union" in match[1]:
            raise SystemExit(f"unhandled exact DFP layout for {reg}")
        body = re.sub(r"uint(?:8|16|32)_t", "uint32_t", match[1])
        fixture += f"typedef union {{ uint32_t value; struct {{{body}}} bits; }} mock_{reg}_t;\n"
        fixture += f"extern volatile mock_{reg}_t mock_{reg};\n"
        fixture += f"#define {reg} (mock_{reg}.value)\n#define {reg}bits (mock_{reg}.bits)\n"
    for reg in plain:
        fixture += f"extern volatile uint32_t {reg};\n"
    fixture += ("void ak_mock_hook(unsigned event);\nuint32_t ak_mock_timer_read(void);\n"
                "#define AK_TE_HOOK(event) ak_mock_hook(event)\n"
                "#define AK_TE_TIMER_READ() ak_mock_timer_read()\n#endif\n")
    registers = '#include "xc.h"\n'
    reset = "void reset_registers(void) {\n"
    for ctype, name in re.findall(r"extern volatile (\w+) (\w+);", fixture):
        registers += f"volatile {ctype} {name};\n"
        reset += f"{name}" + (".value" if ctype != "uint32_t" else "") + " = 0u;\n"
    registers += reset + "}\n"
    out = ROOT / "build/tests/ak-touch-registers"
    out.mkdir(parents=True, exist_ok=True)
    (out / "xc.h").write_text(fixture)
    (out / "registers.c").write_text(registers)
    (out / "test.c").write_text(TEST)
    command = [os.environ.get("CC", "cc"), "-std=c99", "-O1", "-Wall", "-Wextra",
               "-Werror", "-fsanitize=address,undefined" if args.sanitize else "-fsanitize=undefined"]
    for directory in (out, ROOT / "include", TARGET, ROOT / "experimental/normal-port-extender"):
        command += ["-I", str(directory)]
    sources = [out / "test.c", out / "registers.c"]
    sources += [TARGET / s for s in ("ak_touch_extender.c", "ak_touch_extender_hal.c", "ak_touch_extender_board.c")]
    sources += [ROOT / s for s in ("src/core/time.c", "src/core/touch.c", "src/core/pwm_math.c",
                "src/core/adc_math.c", "experimental/normal-port-extender/port_extender.c",
                "experimental/normal-port-extender/pe_spi_transport.c")]
    command += [str(p) for p in sources] + ["-o", str(out / "test")]
    subprocess.run(command, check=True, cwd=ROOT)
    subprocess.run([str(out / "test")], check=True, cwd=ROOT, timeout=30)


if __name__ == "__main__":
    main()
