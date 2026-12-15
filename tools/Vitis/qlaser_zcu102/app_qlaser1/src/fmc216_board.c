//----------------------------------------------------------------------
// fmc216_board.c
// FMC216 board-level bring-up: clocks + DACs + JESD, output enables, ID dump
// Split out of app_qlaser1.c (v1.0.o). Function bodies unchanged.
//----------------------------------------------------------------------

#include "qlaser_common.h"
#include "qlaser_iic.h"
#include "qlaser_logic.h"
#include "qlaser_jesd.h"
#include "lmk04828.h"
#include "dac39j84.h"
#include "fmc216_board.h"
#include "regmap_lmk04828_pll.h"
#include "regmap_dac39j84.h"



//---------------------------------------------------------
// FMC216 analog output path (UM061 Tables 12 and 13).
//
// CPLD register 2 : bits 3-0 power the four AD8000 output amplifier banks
//                   (CH0-3, CH4-7, CH8-11, CH12-15); bits 7-4 are the per-DAC
//                   sleep lines and must be 0 for normal operation.
// CPLD register 3 : bits 3-0 are the DAC39J84 TXENABLE lines.  While a TXENABLE
//                   is low that DAC's outputs stay at midscale whatever the JESD
//                   link is carrying.  Bits 5-4 select the SYNC source and are
//                   preserved here.
//
// The SMA outputs are dead until both registers are set, so this runs at the end
// of board init.  Call with the target FMC already selected on the I2C mux.
//---------------------------------------------------------
void fmc216_outputs_enable(int nFMC, int nEnable)
{
    int nCtrlDac;
    int nEnOut;

    nCtrlDac = iic_read_cpld_reg(IIC_CPLD_REG_CTRL_DAC) & 0xFF;
    nEnOut   = iic_read_cpld_reg(IIC_CPLD_REG_EN_OUT)   & 0xFF;

    if (nEnable) {
        /* amplifier banks on, all four DACs out of sleep */
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL_DAC, (u8)0x0F);
        /* TXENABLE on all four DACs, keep the SYNC source selection */
        iic_write_cpld_reg(IIC_CPLD_REG_EN_OUT,   (u8)((nEnOut & 0xF0) | 0x0F));
    } else {
        iic_write_cpld_reg(IIC_CPLD_REG_EN_OUT,   (u8)(nEnOut & 0xF0));
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL_DAC, (u8)(nCtrlDac & 0xF0));
    }

    xil_printf ("fmc216_outputs_enable(FMC=%d, %s): CPLD reg2=0x%02X reg3=0x%02X\r\n",
                nFMC, nEnable ? "on" : "off",
                iic_read_cpld_reg(IIC_CPLD_REG_CTRL_DAC) & 0xFF,
                iic_read_cpld_reg(IIC_CPLD_REG_EN_OUT)   & 0xFF);
}


//---------------------------------------------------------
// Program any connected FMC216 boards
//---------------------------------------------------------
void fmc216_boards_init()
{
    xil_printf ("fmc216_boards_init()\r\n");

    int nFmc0_detected  = is_present_fmc(FMC_BOARD_0);
    int nFmc1_detected  = is_present_fmc(FMC_BOARD_1);

    /* 1. Program the LMK04828 on each board.  The GT reference clock
     *    (fmcN_tx_refclk) only exists after this step. */
    if (nFmc0_detected == 1)
    {
        iic_enable_fmc      (FMC0);
        fmc216_clks_init    (FMC0);
    }

#if JESD_HAS_FMC1
    if (nFmc1_detected == 1)
    {
        iic_enable_fmc      (FMC1);
        fmc216_clks_init    (FMC1);
    }
#endif

    /* 2. Re-run the JESD/GT reset now that the refclk is up, and wait for
     *    tx_reset_done.  The reset that ran at FPGA configuration could not
     *    finish (no refclk, CPLL unlocked), and while tx_reset_done is low the
     *    JESD204C core is held in reset (PG242).  Writing its registers in that
     *    state hangs the AXI bus, so the writes must come after this. */
    {
        unsigned wait_mask = 0u;
        if (nFmc0_detected == 1)
            wait_mask |= (unsigned)BIT_GPI_FMC0_TX_RESET_DONE;
#if JESD_HAS_FMC1
        if (nFmc1_detected == 1)
            wait_mask |= (unsigned)BIT_GPI_FMC1_TX_RESET_DONE;
#endif
        if (wait_mask != 0u) {
            jesd_tx_phy_reset_pulse();
            if (jesd_tx_wait_reset_done(wait_mask, 500) != 0) {
                xil_printf ("**** JESD PHY reset not done: skipping JESD IP and DAC init (would hang AXI) ****\r\n");
                xil_printf ("fmc216_boards_init() aborted\r\n");
                return;
            }
        }

        /* 3. Configure the JESD204C IP. */
        if (nFmc0_detected == 1)
            xil_jesd_ip_init    (FMC0);
#if JESD_HAS_FMC1
        if (nFmc1_detected == 1)
            xil_jesd_ip_init    (FMC1);
#endif

        /* 4. Reset again so the core restarts with the new framing parameters
         *    (PG242: reset after significant configuration changes). */
        if (wait_mask != 0u) {
            jesd_tx_phy_reset_pulse();
            (void)jesd_tx_wait_reset_done(wait_mask, 500);
        }
    }

    if (nFmc0_detected == 1)
    {
        iic_enable_fmc      (FMC0);     /* the I2C mux may have been left on FMC1 above */
        fmc216_dac_init     (FMC0, 0);
        fmc216_dac_init     (FMC0, 1);
        fmc216_dac_init     (FMC0, 2);
        fmc216_dac_init     (FMC0, 3);
        fmc216_outputs_enable(FMC0, 1);

        xil_printf ("FMC0 initialized\r\n");
    }

#if JESD_HAS_FMC1
    if (nFmc1_detected == 1)
    {
        iic_enable_fmc      (FMC1);
        fmc216_dac_init     (FMC1, 0);
        fmc216_dac_init     (FMC1, 1);
        fmc216_dac_init     (FMC1, 2);
        fmc216_dac_init     (FMC1, 3);
        fmc216_outputs_enable(FMC1, 1);
        xil_printf ("FMC1 initialized\r\n");
    }
#else
    if (nFmc1_detected == 1)
        xil_printf ("FMC1 mezzanine present but JESD_HAS_FMC1=0” skipping FMC1 JESD/DAC init\r\n");
#endif

    // No boards present
    if ((nFmc0_detected == 0) && (nFmc1_detected == 0))
    {
        xil_printf ("**** NO FMC boards in the system ****\r\n");
    }

    xil_printf ("fmc216_boards_init() done\r\n");
}


//---------------------------------------------------------
// Print first 3 DAC regs from currently enabled FMC216 board.
// Print the Clock chip ID regs
//   0x003 ID_DEVICE_TYPE
//   0x004 ID_PROD[15:8]
//   0x005 ID_PROD[7:0]
//   0x006 ID_MASKREV
//   0x00C ID_VNDR[15:8]
//   0x00D ID_VNDR[7:0]
//---------------------------------------------------------
void dump_regs_fmc()
{
    int nDac    = 0;
    int nRdata  = 0xCC;

    (void)xil_printf("dump_regs_fmc()\r\n");

    //-----------------------------------------------------
    // Print the ID registers from all four DAC chips
    for (nDac = 0; nDac < 4 ; nDac++) {
        nRdata = iic_read_reg_dac(nDac, 0x0000);
        (void)xil_printf("DAC%d[0] :  0x%04X\r\n", nDac, nRdata);   // Default 0x0218

        nRdata = iic_read_reg_dac(nDac, 0x0001);
        (void)xil_printf("DAC%d[1] :  0x%04X\r\n", nDac, nRdata);   // Default 0x0003

        nRdata = iic_read_reg_dac(nDac, 0x0002);
        (void)xil_printf("DAC%d[2] :  0x%04X\r\n", nDac, nRdata);   // Default 0x2002 w. 4 wire 0x2082

        (void)xil_printf("\r\n");
    }

    //-----------------------------------------------------
    // Print the Clock chip ID regs
    //   0x003 ID_DEVICE_TYPE
    //   0x004 ID_PROD[15:8]
    //   0x005 ID_PROD[7:0]
    //   0x006 ID_MASKREV
    //   0x00C ID_VNDR[15:8]
    //   0x00D ID_VNDR[7:0]
   nRdata = iic_read_clk_reg(ADR_REG_LMK_RESET);
   (void)xil_printf("LMK04821[LMK_RESET]            :  0x%03X\r\n",  nRdata);

   nRdata = iic_read_clk_reg(ADR_REG_LMK_PWR_DOWN);
   (void)xil_printf("LMK04821[LMK_PWR_DOWN]         :  0x%03X\r\n",  nRdata);

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_DEVICE_TYPE);
   (void)xil_printf("LMK04821[LMK_ID_DEVICE_TYPE]   :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_DEVICE_TYPE)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_DEVICE_TYPE);
   else
       (void)xil_printf("\r\n");

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_PROD1);
   (void)xil_printf("LMK04821[LMK_ID_PROD1]         :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_PROD1)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_PROD1);
   else
       (void)xil_printf("\r\n");

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_PROD0);
   (void)xil_printf("LMK04821[LMK_ID_PROD0]         :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_PROD0)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_PROD0);
   else
       (void)xil_printf("\r\n");

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_MASKREV);
   (void)xil_printf("LMK04821[LMK_ID_MASKREV]       :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_MASKREV)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_MASKREV);
   else
       (void)xil_printf("\r\n");

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_VNDR1);
   (void)xil_printf("LMK04821[LMK_ID_VNDR1]         :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_VNDR1)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_VNDR1);
   else
       (void)xil_printf("\r\n");

   nRdata = iic_read_clk_reg(ADR_REG_LMK_ID_VNDR0);
   (void)xil_printf("LMK04821[LMK_ID_VNDR0]         :  0x%03X",  nRdata);
   if (nRdata != DEF_LMK_ID_VNDR0)
       (void)xil_printf("** FAIL **  expected 0x%03X\r\n",  DEF_LMK_ID_VNDR0);
   else
       (void)xil_printf("\r\n");}
