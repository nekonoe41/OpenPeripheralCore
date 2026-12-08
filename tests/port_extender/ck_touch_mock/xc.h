#ifndef CK_TOUCH_TEST_XC_H
#define CK_TOUCH_TEST_XC_H
#include <stdint.h>
/* Original register doubles, deliberately limited to the adapter's ownership. */
extern struct adc_bits { unsigned ADON; } ADCON1Lbits;
extern struct ptg_bits { unsigned PTGEN, PTGSTRT, PTGBUSY; } PTGCSTbits;
extern struct dma_bits { unsigned CHEN; } DMACH1bits, DMACH2bits, DMACH3bits;
extern struct ccp_bits { unsigned CCPON; } CCP3CON1Lbits, CCP4CON1Lbits;
extern uint16_t AMPCON1L, DAC1CONL, DAC2CONL, DAC3CONL;
extern uint16_t TRISA, TRISB, TRISC, TRISD;
extern uint16_t _PTG0IE, _PTG0IF, _PTG0IP, _ADC1MD, _PTGMD, _CCP3MD, _CCP4MD;
#endif
