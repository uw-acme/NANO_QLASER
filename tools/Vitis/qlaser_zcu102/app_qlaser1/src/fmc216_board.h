//----------------------------------------------------------------------
// fmc216_board.h
// FMC216 board-level bring-up: clocks + DACs + JESD, output enables, ID dump
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef FMC216_BOARD_H
#define FMC216_BOARD_H

#include "qlaser_common.h"

void fmc216_outputs_enable(int nFMC, int nEnable);
void fmc216_boards_init(void);
void dump_regs_fmc(void);

#endif // FMC216_BOARD_H
