#ifndef CK_MTCH2120_MOCK_XC_H
#define CK_MTCH2120_MOCK_XC_H
#include <stdint.h>
/* Independent register test double; bit positions checked against exact DFP. */
typedef union {
    uint16_t value;
    struct {
        uint16_t SEN:1, RSEN:1, PEN:1, RCEN:1, ACKEN:1, ACKDT:1;
        uint16_t STREN:1, GCEN:1, SMEN:1, DISSLW:1, A10M:1, STRICT:1;
        uint16_t SCLREL:1, I2CSIDL:1, reserved:1, I2CEN:1;
    } bits;
} ck_mtch_con_t;
typedef union {
    uint16_t value;
    struct {
        uint16_t TBF:1, RBF:1, R_W:1, S:1, P:1, D_A:1, I2COV:1, IWCOL:1;
        uint16_t ADD10:1, GCSTAT:1, BCL:1, reserved:2, ACKTIM:1, TRSTAT:1, ACKSTAT:1;
    } bits;
} ck_mtch_stat_t;
extern volatile ck_mtch_con_t ck_mtch_con;
extern volatile ck_mtch_stat_t ck_mtch_stat;
#define I2C1CONL ck_mtch_con.value
#define I2C1CONLbits ck_mtch_con.bits
#define I2C1STAT ck_mtch_stat.value
#define I2C1STATbits ck_mtch_stat.bits
extern volatile uint16_t I2C1CONH, I2C1BRG, I2C1TRN, I2C1RCV;
extern volatile uint16_t PORTB, PORTD, TRISB, ANSELB;
typedef struct { unsigned I2C1MD:1; } ck_mtch_pmd_t;
typedef struct { unsigned MI2C1IE:1, SI2C1IE:1; } ck_mtch_iec_t;
extern volatile ck_mtch_pmd_t PMD1bits;
extern volatile ck_mtch_iec_t IEC1bits;
void ck_mtch_hook(unsigned event);
#define CK_MTCH2120_I2C_HOOK(event) ck_mtch_hook(event)
#endif
