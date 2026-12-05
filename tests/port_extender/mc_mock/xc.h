#ifndef MC_NE_MOCK_XC_H
#define MC_NE_MOCK_XC_H
#include <stdint.h>
#include <stdbool.h>
/* Host register model of ONLY the exact MC slave driver's used SFR fields.
 * Offsets/electrical behavior are not simulated. Constants audited against
 * PIC32CM-MC_DFP 1.5.244 for PIC32CM1216MC00048; real compiler remains required. */
typedef struct {
    volatile uint32_t SERCOM_CTRLA, SERCOM_CTRLB, SERCOM_SYNCBUSY, SERCOM_DATA;
    volatile uint8_t SERCOM_INTENCLR, SERCOM_INTFLAG;
    volatile uint16_t SERCOM_STATUS;
} mc_mock_spi_t;
typedef struct { mc_mock_spi_t SPI; } mc_mock_sercom_t;
typedef struct {
    volatile uint32_t PORT_DIRCLR, PORT_DIRSET, PORT_OUTSET, PORT_OUTCLR, PORT_IN;
    volatile uint8_t PORT_PMUX[16], PORT_PINCFG[32];
} port_group_registers_t;
typedef struct { port_group_registers_t GROUP[2]; } mc_mock_port_t;
typedef struct {
    volatile uint32_t GCLK_GENCTRL[9], GCLK_PCHCTRL[64];
} mc_mock_gclk_t;
typedef struct { volatile uint32_t MCLK_APBCMASK; volatile uint8_t MCLK_CPUDIV; } mc_mock_mclk_t;
typedef struct { volatile uint8_t OSCCTRL_OSC48MDIV; } mc_mock_osc_t;
typedef struct { volatile uint32_t CTRL, LOAD, VAL; } mc_mock_systick_t;
extern mc_mock_sercom_t mc_mock_sercom, mc_mock_sercom1;
extern mc_mock_port_t mc_mock_port;
extern mc_mock_gclk_t mc_mock_gclk;
extern mc_mock_mclk_t mc_mock_mclk;
extern mc_mock_osc_t mc_mock_osc;
extern mc_mock_systick_t mc_mock_systick;
extern uint32_t mc_mock_primask;
#define SERCOM0_REGS (&mc_mock_sercom)
#define SERCOM1_REGS (&mc_mock_sercom1)
#define PORT_REGS (&mc_mock_port)
#define GCLK_REGS (&mc_mock_gclk)
#define MCLK_REGS (&mc_mock_mclk)
#define OSCCTRL_REGS (&mc_mock_osc)
#define SysTick (&mc_mock_systick)
static inline uint32_t __get_PRIMASK(void) { return mc_mock_primask; }
static inline uint32_t SysTick_Config(uint32_t ticks) {
    if (ticks == 0u || ticks > 0x1000000u) { return 1u; }
    SysTick->LOAD = ticks - 1u; SysTick->VAL = 0u; SysTick->CTRL = 7u; return 0u;
}
void mc_ne_mock_hook(unsigned event);
#define MC_NE_HOOK(event) mc_ne_mock_hook(event)
#define SERCOM_SPI_CTRLA_SWRST_Msk UINT32_C(1)
#define SERCOM_SPI_CTRLA_ENABLE_Msk UINT32_C(2)
#define SERCOM_SPI_CTRLA_MODE_SPI_SLAVE UINT32_C(8)
#define SERCOM_SPI_CTRLA_IBON_Msk UINT32_C(0x100)
#define SERCOM_SPI_CTRLA_DOPO(value) (((uint32_t)(value) & 3u) << 16u)
#define SERCOM_SPI_CTRLA_DIPO(value) (((uint32_t)(value) & 3u) << 20u)
#define SERCOM_SPI_CTRLA_CPOL_IDLE_LOW UINT32_C(0)
#define SERCOM_SPI_CTRLA_CPHA_LEADING_EDGE UINT32_C(0)
#define SERCOM_SPI_CTRLA_DORD_MSB UINT32_C(0)
#define SERCOM_SPI_CTRLB_CHSIZE_8_BIT UINT32_C(0)
#define SERCOM_SPI_CTRLB_PLOADEN_Msk UINT32_C(0x40)
#define SERCOM_SPI_CTRLB_SSDE_Msk UINT32_C(0x200)
#define SERCOM_SPI_CTRLB_RXEN_Msk UINT32_C(0x20000)
#define SERCOM_SPI_INTENCLR_Msk UINT8_C(0x8f)
#define SERCOM_SPI_INTFLAG_DRE_Msk UINT8_C(1)
#define SERCOM_SPI_INTFLAG_TXC_Msk UINT8_C(2)
#define SERCOM_SPI_INTFLAG_RXC_Msk UINT8_C(4)
#define SERCOM_SPI_INTFLAG_SSL_Msk UINT8_C(8)
#define SERCOM_SPI_INTFLAG_ERROR_Msk UINT8_C(0x80)
#define SERCOM_SPI_STATUS_BUFOVF_Msk UINT16_C(4)
#define PORT_PINCFG_PMUXEN_Msk UINT8_C(1)
#define PORT_PINCFG_INEN_Msk UINT8_C(2)
#define PORT_PINCFG_PULLEN_Msk UINT8_C(4)
#define GCLK_GENCTRL_SRC_Msk UINT32_C(7)
#define GCLK_GENCTRL_SRC_OSC48M UINT32_C(6)
#define GCLK_GENCTRL_GENEN_Msk UINT32_C(0x100)
#define GCLK_GENCTRL_DIVSEL_Msk UINT32_C(0x1000)
#define GCLK_GENCTRL_DIV_Msk UINT32_C(0xffff0000)
#define GCLK_GENCTRL_DIV(value) ((uint32_t)(value) << 16u)
#define GCLK_PCHCTRL_GEN_GCLK0 UINT32_C(0)
#define GCLK_PCHCTRL_CHEN_Msk UINT32_C(0x40)
#define MCLK_CPUDIV_CPUDIV_DIV1 UINT8_C(1)
#define OSCCTRL_OSC48MDIV_DIV_DIV12 UINT8_C(11)
#define MCLK_APBCMASK_SERCOM0_Msk UINT32_C(2)
#define MCLK_APBCMASK_SERCOM1_Msk UINT32_C(4)
#define MCLK_APBCMASK_TCC0_Msk UINT32_C(0x200)
#define MCLK_APBCMASK_ADC0_Msk UINT32_C(0x20000)
#define SERCOM0_GCLK_ID_CORE 19u
#define SERCOM1_GCLK_ID_CORE 20u
#define TCC0_GCLK_ID 23u
#define ADC0_GCLK_ID 28u
#endif
