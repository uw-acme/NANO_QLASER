//----------------------------------------------------------------------
// dac39j84.h
// FMC216 DAC39J84 programming
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef DAC39J84_H
#define DAC39J84_H

#include "qlaser_common.h"

void fmc216_dac_init(int nFMC, int nDAC);
void test_regs_default_dac(u8 nDac);

#endif // DAC39J84_H
