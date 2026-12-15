//----------------------------------------------------------------------
// dac39j84.c
// FMC216 DAC39J84 programming
// Split out of app_qlaser1.c (v1.0.o). Function bodies unchanged.
//----------------------------------------------------------------------

#define REGMAP_DAC39J84_DEFINE_TABLES   // this file owns arr_reg_dac_defaults
#include "qlaser_common.h"
#include "qlaser_iic.h"
#include "qlaser_logic.h"
#include "qlaser_jesd.h"
#include "lmk04828.h"
#include "dac39j84.h"
#include "fmc216_board.h"
#include "regmap_dac39j84.h"


//----------------------------------------------------------------
// DAC39J84: 16-bit value for register index nReg (0..127 = config0..config127).
// Base: arr_reg_dac_defaults in regmap_dac39j84.h (TI SLASE48A defaults).
//
// System: DACCLK = 200 MHz (LMK Distribution Mode, external 200 MHz on CLKin1/Fin, DAC PLL
// bypassed). FMC216 wires 2 JESD lanes per DAC, so each DAC39J84 is an L=2 link. Per SLASE48A
// Table 11 there is NO L=2/M=4 interp=1 mode, so interpolation >= 2 is mandatory.  Chosen mode:
//   L=2, M=4, F=4, S=1, K=16, N=16, N'=16, HD=0, subclass 1, scrambling off, interpolation = 2x.
//   f_DAC(out)=200 MSPS, f_DATA(in)=100 MSPS -> one waveform point per 10 ns, which is the
//   requirement the 2x interpolation must not be allowed to erode.  Interpolation raises the
//   OUTPUT rate above f_DATA; it does not change the fact that f_DAC is set by DACCLK.
//   LMFC = 100M/(S*K) = 6.25 MHz = LMK SYSREF (Fin/32); 4.0 Gbps/lane.
// SLASE48A field encodings used below:
//   interp 11:8 = 0001 (2x); f_m1 = F-1 = 3; k_m1 = K-1 = 15; l_m1 = L-1 = 1;
//   clkjesd_div 15:13 = 000 => JESD digital clock = DACCLK (200 MHz).  Unchanged from the
//   100 MHz plan: f_DATA doubled too, so the JESD-clock-to-f_DATA ratio still 2.
// SerDes: ref = DACCLK/1 = 200 MHz (config59); Table 3 -> RATE=half means PLL output = 0.5x
//   line rate = 2.0 GHz (inside 1.5625-3.125 GHz), so MPY = 2000/200 = 10x + VRANGE=1
//   (config60), 20-bit bus (config62).  RATE=quarter would demand a 4.0 GHz VCO, out of range.
//   MPY dropped 20x -> 10x and the reference moved off the 100 MHz bottom edge toward TI's
//   300-800 MHz optimal band, both of which ease the SLASE48A caution on refclk jitter.
//----------------------------------------------------------------
static int dac39j84_reg_data(int nReg)
{
    int v;

    if (nReg < 0 || nReg >= NUM_REGS_DAC_39J84)
        return 0;
    v = arr_reg_dac_defaults[nReg];

    switch (nReg) {
    case ADR_CONFIG_0:
        return 0x0118;   /* interp=2x (bits 11:8=0001), inv_sinc off; was 0x0218 (4x) */
    case ADR_CONFIG_1:
        return 0x00A3;   /* daca_compliment (bit7) + dacc_compliment (bit5): FMC216 inverts the A and C
                          * board outputs for trace matching (UM061 §4.4.1 item 1: bits 7,6,5,4 = 1010) */
    case ADR_CONFIG_2:
        return 0x2082;   /* 4-wire SPI readback */
    case ADR_CONFIG_36:
        return 0x0020;   /* cdrvser_sysref_mode=010: sync clock dividers on the next SYSREF only (SLASE48A §8.3 step 9) */
    case ADR_CONFIG_37:
        return 0x0000;   /* clkjesd_div=000 (bits 15:13): full DACCLK to JESD clock (200 MHz) */
    case ADR_CONFIG_59:
        return 0x0000;   /* serdes_clk_sel=0 (DACCLK-from-pins, POR default for PLL-bypass), refclk div+1=1 => 200 MHz */
    case ADR_CONFIG_60:
        return 0x0250;   /* SerDes PLL: MPY=10x (Table 4 code 00101000 in bits8:1), VRANGE=1 (bit9, PLL out < 2.17 GHz);
                          * 200 MHz ref x10 = 2.0 GHz PLL output = 0.5 x 4.0 Gbps line rate at RATE=half */
    case ADR_CONFIG_61:
        return 0x0080;   /* rw_cfgrx0 upper: ENOC=1 (bit7) */
    case ADR_CONFIG_62:
        return 0x0128;   /* TERM=001 (bits 10:8, AC-coupled; 000 is Reserved per SLASE48A Table 1),
                          * RATE=half (bits 6:5=01) -> PLL out = 0.5 x line rate = 2.0 GHz (Table 3);
                          * BUSWIDTH=20b JESD (bits 4:2=010) */
    case ADR_CONFIG_75:
        return 0x0F03;   /* f_m1=3 (F=4 octets/frame), rbd_m1=15 (=k_m1) */
    case ADR_CONFIG_76:
        return 0x0F01;   /* k_m1=15 (K=16), l_m1=1 (L=2 lanes) */
    default:
        break;
    }
    return v;
}


//---------------------------------------------------------
// Full DAC39J84 programming (TI SLASE48A §8.3 Initialization Set Up).
//
// The regmap image (dac39j84_reg_data) holds config74 with jesd_reset_n=0 and
// init_state=1111 so the JESD block stays in reset while every register is loaded
// (§8.3 steps 6-11).  This routine then honors the ordering-critical tail of §8.3:
//   step 12: verify the SerDes PLL locked (alarm_rw0_pll/alarm_rw1_pll in config108)
//   step 13: release JESD (config74: init_state=0000, jesd_reset_n=1) LAST
// SYSREF (§8.3 step 14) is already free-running from the LMK04828; data transmission
// (§8.3 step 15) is gated by the FMC216 hardware TXENABLE path (CPLD reg 3), unchanged.
//
// Abaco UM §4.4: all four DACs share RESET_DACS (CPLD reg 1 bit 2) — pulse once per
// board (nDAC==0).  DACCLK (200 MHz, LMK DCLKout, PLL bypassed) and SYSREF (6.25 MHz
// LMFC, SDCLKout3) must be present before this runs.  Which physical LMK output ties to
// DACCLK vs SYSREF is fixed on the FMC216/carrier schematic (Abaco UM), not here.
//---------------------------------------------------------
void fmc216_dac_init(int nFMC, int nDAC)
{
    int nReg;
    int nCtrl;
    int nAlarm;

    (void)nFMC;

    xil_printf ("fmc216_dac_init(FMC=%d, DAC=%d) full register load (L=2 M=4 F=4 S=1 K=16, interp 2x, 4.0 Gbps/lane)\r\n", nFMC, nDAC);

    if (nDAC == 0) {
        nCtrl = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl |  0x04));
        usleep(2000);
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl & ~0x04));
    }

    /* 8.3 steps 6-11: load all config registers with the JESD block held in reset
     * (config74 default = 0x031E: lanes 0-1 enabled, init_state=1111, jesd_reset_n=0). */
    for (nReg = 0; nReg < NUM_REGS_DAC_39J84; nReg++)
        (void)iic_write_dac_reg(nDAC, nReg, dac39j84_reg_data(nReg));

    /* 8.3 step 12: verify the SerDes PLL locked (config108, SLASE48A Table 139).
     * alarm_rw0_pll = bit3 (SerDes block0, RX0-3) and alarm_rw1_pll = bit2 (block1, RX4-7);
     * bit0 alarm_from_pll is the DAC clock-multiply PLL and is EXPECTED set (we sleep it).
     * The datasheet notes a false PLL alarm latches while the PLL is acquiring, so clear the
     * alarm bits (write-1-to-clear), wait, then re-read.  With L=2, our 2 lanes live in
     * block0, so a real problem shows as alarm_rw0_pll still set. */
    usleep(2000);   /* SerDes PLL acquisition time (datasheet ~us; generous) */
    /* config108 is "write to clear"; it is not clear from SLASE48A whether a 1 or a 0 clears.
     * Write 1s to the two PLL alarm bits, then 0 to the register, so either convention clears them. */
    (void)iic_write_dac_reg(nDAC, ADR_CONFIG_108, 0x000C);
    (void)iic_write_dac_reg(nDAC, ADR_CONFIG_108, 0x0000);
    usleep(1000);
    nAlarm = iic_read_reg_dac(nDAC, ADR_CONFIG_108) & 0xFFFF;
    if (nAlarm & 0x0008)   /* bit3 alarm_rw0_pll => our lanes 0-1 SerDes PLL not locked */
        xil_printf ("  DAC%d SerDes PLL alarm: config108=0x%04X (rw0_pll set) — check 2.0GHz PLL out/MPY=10x/RATE=half\r\n",
                    nDAC, nAlarm);
    else
        xil_printf ("  DAC%d SerDes PLL OK (config108=0x%04X)\r\n", nDAC, nAlarm);

    /* 8.3 step 13: start JESD204B link init LAST — init_state=0000, jesd_reset_n=1,
     * lanes 0-1 stay enabled (lane_ena=0x03).  config74 = 0x0301. */
    (void)iic_write_dac_reg(nDAC, ADR_CONFIG_74, 0x0301);

    xil_printf ("fmc216_dac_init(FMC=%d, DAC=%d) done (JESD released: config74=0x0301)\r\n", nFMC, nDAC);
}


//---------------------------------------------------------
// Read default values from all FMC216 DAC registers
// and compare with expected value
//---------------------------------------------------------
void test_regs_default_dac(u8 nDac)
{
    int nReg    = 0;
    int nRdata  = 0xCC;

    (void)xil_printf("test_regs_default_dac(%d)\r\n", nDac);

    // Compare register values with defaults
    for (nReg = 0; nReg < NUM_REGS_DAC_39J84 ; nReg++) 
    {
        nRdata = iic_read_reg_dac(nDac, nReg);

        (void)xil_printf("DAC%d[%03d] :  0x%04X", nDac, nReg, nRdata);
        if (nRdata == arr_reg_dac_defaults[nReg])
            (void)xil_printf(" PASS\r\n");
        else
            (void)xil_printf(" FAIL ****\r\n");
    }
}
