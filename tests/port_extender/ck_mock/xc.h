#ifndef CK_NORMAL_MOCK_XC_H
#define CK_NORMAL_MOCK_XC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t ENHBUF:1, SPIFE:1, MCLKEN:1, DISSCK:1, DISSDI:1, MSTEN:1;
    uint16_t CKP:1, SSEN:1, CKE:1, SMP:1, MODE16:1, MODE32:1;
    uint16_t DISSDO:1, SPISIDL:1, reserved:1, SPIEN:1;
} ck_spi_con1l_bits_t;
typedef struct {
    uint16_t SPIRBF:1, SPITBF:1, r2:1, SPITBE:1, r4:1, SPIRBE:1;
    uint16_t SPIROV:1, SRMT:1, SPITUR:1, r9:2, SPIBUSY:1, FRMERR:1;
} ck_spi_statl_bits_t;
typedef union { uint16_t value; ck_spi_con1l_bits_t bits; } ck_ne_spi_con_t;
typedef union { uint16_t value; ck_spi_statl_bits_t bits; } ck_ne_spi_stat_t;
extern volatile ck_ne_spi_con_t ck_ne_spi_con;
extern volatile ck_ne_spi_stat_t ck_ne_spi_stat;
#define SPI1CON1L ck_ne_spi_con.value
#define SPI1CON1Lbits ck_ne_spi_con.bits
#define SPI1STATL ck_ne_spi_stat.value
#define SPI1STATLbits ck_ne_spi_stat.bits

typedef struct {
    unsigned I2CEN:1;
    unsigned SEN:1;
    unsigned RSEN:1;
    unsigned PEN:1;
    unsigned RCEN:1;
    unsigned ACKEN:1;
    unsigned ACKDT:1;
} ck_i2c_conl_bits_t;

typedef struct {
    unsigned ACKSTAT:1;
    unsigned IWCOL:1;
    unsigned BCL:1;
    unsigned I2COV:1;
    unsigned TRSTAT:1;
    unsigned TBF:1;
    unsigned RBF:1;
} ck_i2c_stat_bits_t;

typedef struct { unsigned ADON:1; } ck_adcon1l_bits_t;
typedef struct { unsigned SWCTRG:1; unsigned CNVCHSEL:6; } ck_adcon3l_bits_t;
typedef struct { unsigned C0EN:1; } ck_adcon3h_bits_t;
typedef struct { unsigned C0PWR:1; unsigned C0RDY:1; } ck_adcon5l_bits_t;
typedef struct { unsigned WARMTIME:4; } ck_adcon5h_bits_t;
typedef struct { unsigned AN0RDY:1; } ck_adstatl_bits_t;
typedef struct { unsigned ON:1; } ck_wdtconl_bits_t;
typedef struct { unsigned SCK1R:8; unsigned SDI1R:8; } ck_rpinr20_bits_t;
typedef struct { unsigned RP72R:8; } ck_rpor20_bits_t;
typedef struct { unsigned RP70R:8; } ck_rpor19_bits_t;

extern volatile uint16_t LATD, PORTD, TRISD, ANSELD, ODCD;
extern volatile uint16_t TRISB, ANSELB;
extern volatile uint16_t SPI1CON1H, SPI1CON2L;
extern volatile uint16_t SPI1BRGL, SPI1BUFL;
extern volatile uint16_t I2C1CONL, I2C1STAT, I2C1BRG, I2C1TRN, I2C1RCV;
extern volatile ck_i2c_conl_bits_t I2C1CONLbits;
extern volatile ck_i2c_stat_bits_t I2C1STATbits;
extern volatile uint16_t ADCON1L, ADCON1H, ADCON2L, ADCON2H;
extern volatile uint16_t ADCON3L, ADCON3H, ADCON4L, ADCON4H;
extern volatile uint16_t ADCON5H, ADMOD0L, ADMOD0H, ADMOD1L, ADMOD1H;
extern volatile uint16_t ADIEL, ADIEH, ADCORE0L, ADCORE0H, ADTRIG0L;
extern volatile uint16_t TRISA, ANSELA, ADCBUF0;
extern volatile uint16_t AMPCON1L;
extern volatile ck_adcon1l_bits_t ADCON1Lbits;
extern volatile ck_adcon3l_bits_t ADCON3Lbits;
extern volatile ck_adcon3h_bits_t ADCON3Hbits;
extern volatile ck_adcon5l_bits_t ADCON5Lbits;
extern volatile ck_adcon5h_bits_t ADCON5Hbits;
extern volatile ck_adstatl_bits_t ADSTATLbits;
extern volatile uint16_t WDTCONH;
extern volatile ck_wdtconl_bits_t WDTCONLbits;
extern volatile ck_rpinr20_bits_t RPINR20bits;
extern volatile ck_rpor20_bits_t RPOR20bits;
extern volatile ck_rpor19_bits_t RPOR19bits;

void ck_mock_write_rpcon(uint16_t value);
void ck_mock_hook(unsigned event);
void ck_mock_reset(void);

extern bool ck_mock_hold_spi_rx;
extern uint8_t ck_mock_spi_reply;
extern bool ck_mock_i2c_nack_next;
extern bool ck_mock_i2c_collision_next;
extern uint8_t ck_mock_i2c_rx_data[16];
extern size_t ck_mock_i2c_rx_length;
extern size_t ck_mock_i2c_rx_index;
extern unsigned ck_mock_i2c_events[64];
extern size_t ck_mock_i2c_event_count;
extern bool ck_mock_hold_adc_power;
extern bool ck_mock_hold_adc_conversion;
extern uint16_t ck_mock_adc_result;

#define __builtin_write_RPCON(value) ck_mock_write_rpcon((uint16_t)(value))
#define CK_HAL_TEST_HOOK(event) ck_mock_hook((unsigned)(event))

typedef struct { uint16_t SS1R:8; } ck_ne_rpinr21_t;
extern volatile ck_ne_rpinr21_t RPINR21bits;
extern volatile uint16_t RPOR16, RPOR17, RPOR18, RPOR19;
extern volatile uint16_t RPOR20, RPOR21, RPOR22, RPOR23;
extern volatile uint16_t SPI1IMSKL, SPI1IMSKH;
typedef struct { uint16_t MOD:4, CCSEL:1, T32:1, TMRPS:2, CLKSEL:3;
    uint16_t TMRSYNC:1, CCPSLP:1, CCPSIDL:1, reserved:1, CCPON:1;
} ck_ne_ccp_bits_t;
typedef union { uint16_t value; ck_ne_ccp_bits_t bits; } ck_ne_ccp_t;
extern volatile ck_ne_ccp_t ck_ne_ccp;
#define CCP9CON1L ck_ne_ccp.value
#define CCP9CON1Lbits ck_ne_ccp.bits
extern volatile uint16_t CCP9CON1H, CCP9CON2L, CCP9CON2H, CCP9CON3L, CCP9CON3H;
extern volatile uint16_t CCP9TMRL, CCP9TMRH, CCP9PRL, CCP9PRH;
typedef struct { unsigned COSC:3, OSWEN:1; } ck_ne_osc_t;
typedef struct { unsigned FRCDIV:3, DOZEN:1; } ck_ne_clkdiv_t;
extern volatile ck_ne_osc_t OSCCONbits;
extern volatile ck_ne_clkdiv_t CLKDIVbits;
typedef struct { unsigned SPI1MD:1; } ck_ne_pmd1_t;
typedef struct { unsigned CCP9MD:1; } ck_ne_pmd2_t;
extern volatile ck_ne_pmd1_t PMD1bits;
extern volatile ck_ne_pmd2_t PMD2bits;
typedef struct { unsigned SPI1RXIE:1, SPI1TXIE:1; } ck_ne_iec0_t;
typedef struct { unsigned SPI1IE:1; } ck_ne_iec7_t;
typedef struct { unsigned CCP9IE:1, CCT9IE:1; } ck_ne_iec11_t;
extern volatile ck_ne_iec0_t IEC0bits;
extern volatile ck_ne_iec7_t IEC7bits;
extern volatile ck_ne_iec11_t IEC11bits;
typedef struct { uint16_t MODSEL:3, CLKSEL:2, r5:2, HREN:1, TRGCNT:3;
    uint16_t r11:4, ON:1; } ck_ne_pg_con_bits_t;
typedef union { uint16_t value; ck_ne_pg_con_bits_t bits; } ck_ne_pg_con_t;
extern volatile ck_ne_pg_con_t ck_ne_pg_con;
#define PG1CONL ck_ne_pg_con.value
#define PG1CONLbits ck_ne_pg_con.bits
extern volatile uint16_t PG1CONH, PG1STAT, PG1IOCONL, PG1IOCONH, PG1PER, PG1DC;
typedef struct { unsigned UPDMOD:3; } ck_ne_pg_conh_t;
typedef struct { unsigned UPDREQ:1; } ck_ne_pg_stat_t;
typedef struct { unsigned OVRENH:1, OVRDAT:2, OSYNC:2; } ck_ne_pg_ioconl_t;
typedef struct { unsigned PENH:1, POLH:1; } ck_ne_pg_ioconh_t;
extern volatile ck_ne_pg_conh_t PG1CONHbits;
extern volatile ck_ne_pg_stat_t PG1STATbits;
extern volatile ck_ne_pg_ioconl_t PG1IOCONLbits;
extern volatile ck_ne_pg_ioconh_t PG1IOCONHbits;
extern volatile uint16_t PCLKCON;
typedef struct { unsigned LOCK:1; } ck_ne_pclk_t;
extern volatile ck_ne_pclk_t PCLKCONbits;
void ck_ne_hook(unsigned event);
void ck_ne_pwm_hook(unsigned event);
void ck_ne_clock_advance(uint32_t ticks);
void ck_ne_clock_byte(uint8_t value);
extern uint8_t ck_ne_transmitted[128];
extern size_t ck_ne_transmitted_count;
extern bool ck_ne_time_rollover;
#define CK_NORMAL_EXTENDER_HOOK(event) ck_ne_hook((unsigned)(event))
#define CK_PWM_TEST_HOOK(event) ck_ne_pwm_hook((unsigned)(event))
#endif
