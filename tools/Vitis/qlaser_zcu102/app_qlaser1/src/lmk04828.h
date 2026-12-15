//----------------------------------------------------------------------
// lmk04828.h
// FMC216 LMK04828 clock generator / PLL programming and debug
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef LMK04828_H
#define LMK04828_H

#include "qlaser_common.h"

// PLL1 reference / clock topology selectors used by fmc216_boards_init_with_clkin_src()
// and fmc216_boards_init_distribution_extref() (both live in lmk04828.c)
#define LMK_PLL1_CLKIN_ONBOARD   2
#define LMK_PLL1_CLKIN_EXTERNAL  1
#define LMK_PLL1_CLKIN_TRIG      0
#define LMK_MODE_DUAL_LOOP    0
#define LMK_MODE_DISTRIBUTION 1

void set_lmk_pll2_div  (int nDiv);
void set_lmk_clk_src(void);
void lmk_dbg_emit_wr(int nReg, int nData);
void lmk_dump_pll1_debug(void);
void lmk_clksrc_sweep_test(void);
void debug_clocks_fmc(int nFMC);
void fmc216_clks_spi_unlock(void);
void fmc216_clks_spi_lock(void);
void fmc216_clks_init(int nFMC);
void fmc216_boards_init_with_clkin_src(int src);
void fmc216_boards_init_distribution_extref(void);
void test_regs_default_clk(void);

#endif // LMK04828_H
