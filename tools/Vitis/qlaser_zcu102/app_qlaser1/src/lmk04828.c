//----------------------------------------------------------------------
// lmk04828.c
// FMC216 LMK04828 clock generator / PLL programming and debug
// Split out of app_qlaser1.c (v1.0.o). Function bodies unchanged.
//----------------------------------------------------------------------

#define REGMAP_LMK04828_DEFINE_TABLES   // this file owns arr_reg_addr_clk / arr_reg_default_clk
#include "qlaser_common.h"
#include "qlaser_iic.h"
#include "qlaser_logic.h"
#include "qlaser_jesd.h"
#include "lmk04828.h"
#include "dac39j84.h"
#include "fmc216_board.h"
#include "regmap_lmk04828_pll.h"



//---------------------------------------------------------
// Set the PLL2 divisor
//---------------------------------------------------------
void set_lmk_pll2_div  (int nDiv)
{
	int nWdata = nDiv & 0x0FFF;

    xil_printf ("fmc216 set PLL2 clk divisor = %d\r\n", nDiv);

    iic_write_clk_reg(ADR_REG_LMK_PLL2_R1, (nWdata >> 8));   // Upper 4 bits
    iic_write_clk_reg(ADR_REG_LMK_PLL2_R0, (nWdata & 0xFF)); // Lower 8 bits
}

//---------------------------------------------------------
// PLL1 reference selector (which LMK04828 CLKinX to use, dual-loop mode).
//   2 = on-board CCLD-033-50 100 MHz   (Dual-Loop 'F'; FMC216 native build)
//   1 = front-panel EXT CLK IN         (Dual-Loop 'X' expects 100 MHz so PLL1_R=1250;
//                                       Distribution 'B' uses 200 MHz on this same SMA)
//   0 = trigger MUX path               (CLKin0; not normally a clock source)
//
// All three downstream targets (DACCLK, GT refclk, SYSREF) are unchanged
// across these choices because PLL2 is steered by OSCin (491.52 MHz VCXO),
// and OSCin = CLKinX * PLL1_N / CLKinX_R = 100 MHz * 6144 / 1250 = 491.52 MHz
// for any of the three sources as long as CLKin?_R is programmed to 1250.
//---------------------------------------------------------
// #define LMK_PLL1_CLKIN_ONBOARD   2   (moved to lmk04828.h)
// #define LMK_PLL1_CLKIN_EXTERNAL  1   (moved to lmk04828.h)
// #define LMK_PLL1_CLKIN_TRIG      0   (moved to lmk04828.h)

static int s_lmk_pll1_clkin = LMK_PLL1_CLKIN_ONBOARD;

//---------------------------------------------------------
// LMK04828 clock topology selector (TI SNAS605 §9.4).
//
//   LMK_MODE_DUAL_LOOP   : PLL1 (CLKin → VCXO) + PLL2 (VCXO → internal VCO 2400 MHz)
//                          → DCLKoutX = 100 MHz (÷24), SYSREF = 3.125 MHz (÷768).
//                          Datasheet §9.4.1, Table 5.  Native FMC216 use case.
//
//   LMK_MODE_DISTRIBUTION: Both PLLs and OSCin powered down.  External CLKin1/Fin
//                          drives the device clock and SYSREF dividers directly via
//                          VCO_MUX = External.  Bring-up Fin = 200 MHz:
//                              DAC DCLKoutX = Fin (DCLKoutX_MUX = 2 Bypass)
//                              DCLKout10    = Fin / 2 = 100 MHz (FPGA GT refclk)
//                              SYSREF       = Fin / 32 = 6.25 MHz
//                          Datasheet §9.4.5, Table 10 + §9.7.2.1 footnote + §9.7.3.3.
//                          No PLL lock required → useful as a fallback when the VCXO
//                          / PLL1 path is unavailable or fails to lock.
//
// In Distribution Mode, the PLL1 CLKinX selector still chooses which input pin Fin
// listens to.  For the FMC216 the SMA is wired to CLKin1, so the natural pairing is
// LMK_MODE_DISTRIBUTION + LMK_PLL1_CLKIN_EXTERNAL.
//---------------------------------------------------------
// #define LMK_MODE_DUAL_LOOP    0   (moved to lmk04828.h)
// #define LMK_MODE_DISTRIBUTION 1   (moved to lmk04828.h)

static int s_lmk_mode = LMK_MODE_DUAL_LOOP;

static const char *lmk_mode_str(int mode)
{
    switch (mode) {
        case LMK_MODE_DUAL_LOOP:    return "Dual-Loop (PLL1+PLL2, VCO=2400 MHz)";
        case LMK_MODE_DISTRIBUTION: return "Distribution (PLLs bypassed, Fin -> dividers)";
        default:                    return "?";
    }
}

static const char *lmk_pll1_clkin_str(int src)
{
    switch (src) {
        case 0: return "CLKin0 (trigger MUX)";
        case 1: return "CLKin1 (external SMA)";
        case 2: return "CLKin2 (on-board 100 MHz CCLD-033-50)";
        default: return "?";
    }
}

//---------------------------------------------------------
// Override the regmap defaults for whichever CLKinX is currently
// selected as the PLL1 reference.  This is called from fmc216_clks_init()
// AFTER the sorted 0x002..0x165 regmap write, so it can correct three
// things that the static regmap can't know about at compile time:
//
//   1. CLKin?_R divider: must be 1250 (= 100 MHz / 80 kHz) on whichever
//      input is wired to a 100 MHz reference.  The default regmap programs
//      CLKin2_R = 1250 but leaves CLKin0_R = 120 and CLKin1_R = 150 (POR
//      placeholders for unused inputs), so switching to CLKin1 without
//      this override would put f_PD1 at ~667 kHz and OSCin at ~4.1 GHz.
//
//   2. CLKin?_TYPE in 0x146:
//        - on-board CCLD-033-50 on CLKin2 is single-ended LVCMOS  -> MOS
//        - external SMA on CLKin1 is AC-coupled sine/square      -> bipolar
//      (CLKin0 left at bipolar; this path isn't used for PLL1.)
//
//   3. CLKin_SEL_MODE in 0x147[6:4]: selects the manual override source.
//
// f_PD1, OSCin, f_VCO, DCLKout, and SYSREF are all unchanged after this
// override completes for any choice of s_lmk_pll1_clkin.
//---------------------------------------------------------
static void lmk_apply_clkin_source_overrides(void)
{
    int r146 = iic_read_clk_reg(ADR_REG_LMK_CLKIN) & 0xFF;
    int r147 = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;

    xil_printf("fmc216 PLL1 reference source -> %s\r\n",
               lmk_pll1_clkin_str(s_lmk_pll1_clkin));

    switch (s_lmk_pll1_clkin) {
        case LMK_PLL1_CLKIN_TRIG:
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN0_R1, 0x04);    /* CLKin0_R[13:8] = 0x04 */
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN0_R0, 0xE2);    /* CLKin0_R[7:0]  = 0xE2 -> R=1250 */
            r146 &= ~0x01;                                            /* CLKin0_TYPE = 0 (bipolar) */
            r147 = (r147 & 0x0F) | (0 << 4);                          /* CLKin_SEL_MODE = 0 (CLKin0 manual) */
            break;

        case LMK_PLL1_CLKIN_EXTERNAL:
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN1_R1, 0x04);    /* CLKin1_R[13:8] = 0x04 */
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN1_R0, 0xE2);    /* CLKin1_R[7:0]  = 0xE2 -> R=1250 */
            r146 &= ~0x02;                                            /* CLKin1_TYPE = 0 (bipolar; AC-coupled SMA) */
            r147 = (r147 & 0x0F) | (1 << 4);                          /* CLKin_SEL_MODE = 1 (CLKin1 manual) */
            break;

        case LMK_PLL1_CLKIN_ONBOARD:
        default:
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN2_R1, 0x04);    /* CLKin2_R[13:8] = 0x04 */
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN2_R0, 0xE2);    /* CLKin2_R[7:0]  = 0xE2 -> R=1250 */
            r146 |= 0x04;                                             /* CLKin2_TYPE = 1 (MOS; single-ended LVCMOS) */
            r147 = (r147 & 0x0F) | (2 << 4);                          /* CLKin_SEL_MODE = 2 (CLKin2 manual) */
            break;
    }

    (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN,     r146);
    (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, r147);
}

//---------------------------------------------------------
// Program LMK04828 for Distribution Mode with an external 200 MHz reference on
// CLKin1 / Fin (FMC216 SMA).  After this returns, the chip routes:
//     Fin (200 MHz) -> VCO_MUX (External) -> per-output dividers
//
// Produces (no PLL lock required):
//     DCLKout0/2/4/6/8/12 = 200 MHz  (DCLKoutX_MUX = 2 Bypass)
//     DCLKout10           = 100 MHz  (divider = 2, FPGA GT refclk)
//     SDCLKout3 = SYSREF  = 6.25 MHz (SYSREF_DIV = 32)
//
// Datasheet references (SNAS605AS):
//   �9.4.5 Distribution Mode + Table 10  : power-down map and VCO_MUX = External
//   �9.7.3.1 Table 26 (0x138)            : VCO_MUX field encoding
//   �9.7.3.7 Table 32 (0x140)            : PLL1/VCO/OSCin power-down bits
//   �9.7.4.2 Table 41 (0x147)            : CLKin_SEL_MODE / CLKin1_OUT_MUX = Fin
//   �9.7.2.1 Table 19 + footnote (1)     : DCLKoutX_MUX = 2 Bypass → effective ÷1
//   �9.7.3.3 Table 28 (0x13A/13B)        : SYSREF_DIV (8..8191); 32 valid
//   �10.3.1/10.3.2                       : CLKin1 receiver bipolar for AC-coupled
// FMC216 UM061 �3.7 ("External clock"):
//   Both on-board oscillators (OSC100_EN, OSC491_EN in CPLD reg1) MUST be off when
//   in Distribution Mode to keep them from leaking into the LMK or out of the SMA.
//   That gating is handled in fmc216_clks_init() before this function runs, not here.
//
// This is called from fmc216_clks_init() AFTER the sorted 0x002..0x165 regmap write
// (which establishes the Dual-Loop defaults), overriding only the fields that have
// to change for Distribution Mode.  All PLL waits and 0x166..0x174 PLL2-path
// writes in fmc216_clks_init() are skipped when s_lmk_mode == LMK_MODE_DISTRIBUTION.
//---------------------------------------------------------
/* Device-clock pairs that run straight through (DCLKoutX_MUX = 2, Bypass).
 * DCLKout2 and DCLKout10 are deliberately absent: they feed the FPGA (core clock on
 * FMC CLK0_M2C, GT reference clock on GBTCLK1) at 100 MHz and use the divider path
 * instead. See LMK_DIST_DCLK10_DIV below. */
static const int s_lmk_dclk_mux_addrs[5] = {
    ADR_REG_LMK_DCLK0_ADLY, ADR_REG_LMK_DCLK4_ADLY,
    ADR_REG_LMK_DCLK6_ADLY, ADR_REG_LMK_DCLK8_ADLY, ADR_REG_LMK_DCLK12_ADLY,
};

/* DCLKout10 -> FMC216 GBTCLK1 -> FPGA fmc0/1_tx_refclk.  The DAC device clocks
 * follow Fin, but the GT reference must stay at 100 MHz, so with Fin = 200 MHz
 * this divider is 2.  Valid range 2..31 (1 is illegal with DCLKoutX_MUX = 0;
 * use bypass for divide-by-1).  SNAS605 Table 19. */
#define LMK_DIST_DCLK10_DIV     2

/* Name is leftover: Fin is 200 MHz. DAC clocks bypass; DCLKout10 is ÷2. */
static void lmk_apply_distribution_overrides_fin_100m(void)
{
    int r140, r147, r138;
    unsigned i;

    xil_printf("fmc216 LMK04828 -> Distribution Mode (CLKin1/Fin = 200 MHz)\r\n");
    xil_printf("  Target DACCLK = 200 MHz (bypass), DCLKout10 = 100 MHz (÷2), SYSREF = 6.25 MHz (÷32)\r\n");

    /* --- 0x140 power-downs (Table 10): PLL1, VCO_LDO, VCO, OSCin off; SYSREF block on ---
     * PLL1_PD=1 VCO_LDO_PD=1 VCO_PD=1 OSCin_PD=1 SYSREF_GBL_PD=0 SYSREF_PD=0
     * SYSREF_DDLY_PD=0 SYSREF_PLSR_PD=1.  Value = 0xF1.  Bit assignment per Table 32. */
    r140 = 0xF1;
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL1, r140);

    /* --- 0x173 PLL2_PRE_PD=1, PLL2_PD=1 (Table 10) --- */
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_PRE_PD, 0x60);

    /* --- 0x138 VCO_MUX = 2 (External via CLKin1/Fin), OSCout_FMT = 0 (powerdown OSCout)
     * Bits [6:5] = VCO_MUX, bit 4 = OSCout_MUX, bits [3:0] = OSCout_FMT.
     * In Distribution Mode the on-board VCXO/OSCin is powered down, so OSCout must
     * be powered down too (0x40, OSCout_FMT = 0).  See Tables 10 and 26. */
    r138 = 0x40;
    (void)iic_write_clk_reg(ADR_REG_LMK_OSC, r138);

    /* --- 0x147 (Table 41) ---
     * CLKin_SEL_MODE = 1 (CLKin1 manual) [bits 6:4]
     * CLKin1_OUT_MUX = 0 (Fin)            [bits 3:2]
     * CLKin0_OUT_MUX = 0 (SYSREF mux)     [bits 1:0]  (CLKin0 not used here)
     * Result = 0x10 */
    r147 = 0x10;
    (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, r147);

    /* --- 0x146: keep CLKin1 enabled, bipolar receiver (already 0x3C from regmap default)
     * No write needed; lmk_apply_clkin_source_overrides() is NOT called for Distribution. */

    /* --- DCLKoutX_MUX = 2 (Bypass) for the six DAC device-clock pairs (Table 19 + footnote (1)).
     * Each ADLY register 0x103/0x10B/.../0x133 has DCLKoutX_MUX in bits [1:0].
     * Bypass makes the output equal to VCO_MUX source (= Fin in our case),
     * effective divide of 1 regardless of the DIV field in 0x100/0x108/... */
    for (i = 0; i < sizeof(s_lmk_dclk_mux_addrs)/sizeof(s_lmk_dclk_mux_addrs[0]); i++) {
        int addr = s_lmk_dclk_mux_addrs[i];
        int v = iic_read_clk_reg(addr) & 0xFC;   /* preserve ADLY + ADLY_MUX bits */
        v |= 0x02;                                /* DCLKoutX_MUX = 2 (Bypass) */
        (void)iic_write_clk_reg(addr, v);
    }

    /* --- DCLKout10 = Fin / LMK_DIST_DCLK10_DIV (FPGA GT reference clock) ---
     * 0x128[4:0] = DCLKout10_DIV (Table 19), bits 6:5 (ODL/IDL) preserved.
     * 0x12B[1:0] = DCLKout10_MUX = 0 (Divider only, Table 21); ADLY/ADLY_MUX
     * preserved.  The divider is started/aligned by the SPI SYNC event that
     * fmc216_clks_init() issues after the register image is loaded. */
    {
        int v128 = (iic_read_clk_reg(ADR_REG_LMK_CLK10_11_ODL) & 0x60) | (LMK_DIST_DCLK10_DIV & 0x1F);
        int v12b =  iic_read_clk_reg(ADR_REG_LMK_DCLK10_ADLY)  & 0xFC;
        (void)iic_write_clk_reg(ADR_REG_LMK_CLK10_11_ODL, v128);
        (void)iic_write_clk_reg(ADR_REG_LMK_DCLK10_ADLY,  v12b);
        xil_printf("  DCLKout10 (FPGA GT refclk) = Fin / %d  [0x128=%02X 0x12B=%02X]\r\n",
                   LMK_DIST_DCLK10_DIV, v128, v12b);
    }

    /* --- DCLKout2 = Fin / LMK_DIST_DCLK10_DIV -> FMC CLK0_M2C (FPGA JESD core clock) ---
     * Same divider setup as DCLKout10 so the FPGA core clock is 100 MHz and comes from
     * the same Fin as the GT refclk and SYSREF.  0x108[4:0] = DCLKout2_DIV,
     * 0x10B[1:0] = DCLKout2_MUX = 0 (divider only).  Output format is LVDS from the
     * regmap (0x10F CLKout2_FMT = 001). */
    {
        int v108 = (iic_read_clk_reg(ADR_REG_LMK_CLK2_3_ODL) & 0x60) | (LMK_DIST_DCLK10_DIV & 0x1F);
        int v10b =  iic_read_clk_reg(ADR_REG_LMK_DCLK2_ADLY)  & 0xFC;
        (void)iic_write_clk_reg(ADR_REG_LMK_CLK2_3_ODL, v108);
        (void)iic_write_clk_reg(ADR_REG_LMK_DCLK2_ADLY,  v10b);
        xil_printf("  DCLKout2  (FPGA core clk, CLK0_M2C) = Fin / %d  [0x108=%02X 0x10B=%02X]\r\n",
                   LMK_DIST_DCLK10_DIV, v108, v10b);
    }

    /* --- SYSREF_DIV = 32 → SDCLKout3 = 200 MHz / 32 = 6.25 MHz (Table 28, §9.7.3.3) ---
     * 0x13A[4:0] = SYSREF_DIV[12:8] = 0; 0x13B[7:0] = SYSREF_DIV[7:0] = 32.  Valid range 8..8191. */
    (void)iic_write_clk_reg(ADR_REG_LMK_SYSREF_DIV1, 0x00);
    (void)iic_write_clk_reg(ADR_REG_LMK_SYSREF_DIV0, 0x20);
}

//---------------------------------------------------------
// Set CLKin_SEL_MODE in 0x147[6:4] to whichever CLKinX is currently
// the configured PLL1 reference (s_lmk_pll1_clkin).
// Bit 7 is CLKin_SEL_POL (active high). The lower nibble
// (CLKin1_OUT_MUX, CLKin0_OUT_MUX) is preserved from readback.
//---------------------------------------------------------
void set_lmk_clk_src()
{
    int nRdata = 0;
    int nWdata = 0;
    int src = s_lmk_pll1_clkin & 0x7;

    xil_printf ("fmc216 set clk source to clkin%d (%s)\r\n",
                src, lmk_pll1_clkin_str(src));

    // Read current value of 0x147 to preserve CLKinX_OUT_MUX bits
    nRdata = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL);

    // Set CLKin_SEL_MODE [6:4] to the chosen manual source, preserve other bits
    nWdata = (nRdata & 0x0F) | (src << 4);
    iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, nWdata);

    xil_printf ("fmc216 set clk source done (0x147 = 0x%02X)\r\n", nWdata);
}


//----------------------------------------------------------------
// LMK04828 SPI write trace (enabled only during fmc216_clks_init).
// Logs every iic_write_clk_reg: sequence, phase label, addr, 8-bit data.
//----------------------------------------------------------------
static unsigned int s_lmk_dbg_seq;
static int          s_lmk_dbg_on;
static const char  *s_lmk_dbg_phase = "";

static void lmk_dbg_set_phase(const char *phase)
{
    s_lmk_dbg_phase = (phase != NULL) ? phase : "";
    xil_printf("\r\n--- LMK04828 phase: %s ---\r\n", s_lmk_dbg_phase);
}

void lmk_dbg_emit_wr(int nReg, int nData)
{
    int addr = nReg & 0x1FFF;
    int data8 = nData & 0xFF;

    if (!s_lmk_dbg_on)
        return;
    s_lmk_dbg_seq++;
    (void)xil_printf("LMK %5u  %-30s  0x%03X <- 0x%02X\r\n",
        s_lmk_dbg_seq, s_lmk_dbg_phase, addr, data8);
}

//----------------------------------------------------------------
// LMK04828: map register address to programming value.
// Uses arr_reg_addr_clk / arr_reg_default_clk (regmap_lmk04828_pll.h);
// missing addresses default to 0. TI §9.5.1: 0x145 must be 0x7F;
// 0x171/0x172 must be 0xAA / 0x02 (not the POR placeholders in the table).
//----------------------------------------------------------------
static int lmk04828_reg_data(unsigned int addr)
{
    int i;

    for (i = 0; i < NUM_REGS_LMK04828; i++) {
        if ((unsigned int)arr_reg_addr_clk[i] == addr) {
            int v = arr_reg_default_clk[i];

            if (addr == ADR_REG_LMK_CONST0)
                return 0x7F;
            if (addr == ADR_REG_LMK_CONST1)
                return 0xAA;
            if (addr == ADR_REG_LMK_CONST2)
                return 0x02;
            return v;
        }
    }
    if (addr == ADR_REG_LMK_CONST0)
        return 0x7F;
    if (addr == ADR_REG_LMK_CONST1)
        return 0xAA;
    if (addr == ADR_REG_LMK_CONST2)
        return 0x02;
    return 0;
}

static int lmk_addr_cmp(const void *pa, const void *pb)
{
    int a = *(const int *)pa;
    int b = *(const int *)pb;
    if (a < b)
        return -1;
    if (a > b)
        return 1;
    return 0;
}

static void lmk04828_write_addrs_sorted_unique(int *addrs, int na)
{
    int j, last = -1;

    if (na <= 0)
        return;
    qsort(addrs, (size_t)na, sizeof(int), lmk_addr_cmp);
    for (j = 0; j < na; j++) {
        if (addrs[j] == last)
            continue;
        last = addrs[j];
        (void)iic_write_clk_reg(last, lmk04828_reg_data(last));
    }
}

static int lmk04828_fill_addrs_from_table(int min_a, int max_a, int *out, int maxout)
{
    int i, n = 0;

    for (i = 0; i < NUM_REGS_LMK04828 && n < maxout; i++) {
        int a = arr_reg_addr_clk[i];
        if (a >= min_a && a <= max_a)
            out[n++] = a;
    }
    return n;
}

static void lmk_report_reg(const char *label, int addr, int expected, int check_expected)
{
    int rd = iic_read_clk_reg(addr) & 0xFF;
    if (check_expected) {
        (void)xil_printf("LMK %-20s [0x%03X] = 0x%02X (exp 0x%02X) %s\r\n",
            label, addr & 0x1FFF, rd, expected & 0xFF,
            (rd == (expected & 0xFF)) ? "PASS" : "FAIL");
    } else {
        (void)xil_printf("LMK %-20s [0x%03X] = 0x%02X\r\n",
            label, addr & 0x1FFF, rd);
    }
}

//----------------------------------------------------------------
// LMK04828 PLL2_P[2:0] field encoding (SNAS605 Table for PLL2_P).
//   field code (bits 7:5 of 0x162) → physical prescaler value
//----------------------------------------------------------------
static int lmk_decode_pll2_p(int field)
{
    /* LMK04828 datasheet Table 66, register 0x162[7:5].  Field 0 → P = 8 (NOT 2).
     * The previous LUT had this off-by-one, which caused the diagnostic to report
     * a fictitious "P = 2" while the silicon actually used P = 8 — masking an
     * f_VCO ~9.6 GHz that's outside both VCO bands (i.e. PLL2 FCAL never locked). */
    static const int p_lut[8] = { 8, 2, 2, 3, 4, 5, 6, 7 };
    return p_lut[field & 0x7];
}

//----------------------------------------------------------------
// Read PLL1/PLL2 lock status, dividers, and CLKin/LOS.  Compute the
// implied f_VCO assuming OSCin = LMK_OSCIN_MHZ_X1000 and flag whether
// PLL2 is locked + lying inside a usable VCO band.
//
// Dual-Loop diagnostic: implied f_VCO from OSCin and PLL2 dividers.
// In Distribution 'B' both PLLs are off — lock bits and the ÷24 DCLKout
// print are not meaningful. SYSREF is then Fin/SYSREF_DIV (200/32 = 6.25 MHz),
// not LMK_TARGET_SYSREF_MHZ_X1000 (3.125 MHz Dual-Loop table).
//----------------------------------------------------------------
static void lmk_dump_pll_state(void)
{
    int rb182 = iic_read_clk_reg(ADR_REG_LMK_PLL1_LD_LOST) & 0xFF;
    int rb183 = iic_read_clk_reg(ADR_REG_LMK_PLL2_LD_LOST) & 0xFF;
    int rb184 = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE1) & 0xFF;
    int osc   = iic_read_clk_reg(ADR_REG_LMK_OSC) & 0xFF;
    int p162  = iic_read_clk_reg(ADR_REG_LMK_PLL2_P) & 0xFF;
    int r1    = iic_read_clk_reg(ADR_REG_LMK_PLL2_R1) & 0xFF;
    int r0    = iic_read_clk_reg(ADR_REG_LMK_PLL2_R0) & 0xFF;
    int n2    = iic_read_clk_reg(ADR_REG_LMK_PLL2_FCAL) & 0xFF;
    int n1    = iic_read_clk_reg(ADR_REG_LMK_PLL2_N1) & 0xFF;
    int n0    = iic_read_clk_reg(ADR_REG_LMK_PLL2_N0) & 0xFF;
    int n2i   = lmk04828_reg_data((unsigned int)ADR_REG_LMK_PLL2_FCAL) & 0xFF;
    int n1i   = lmk04828_reg_data((unsigned int)ADR_REG_LMK_PLL2_N1)   & 0xFF;
    int n0i   = lmk04828_reg_data((unsigned int)ADR_REG_LMK_PLL2_N0)   & 0xFF;
    int misc2 = iic_read_clk_reg(ADR_REG_LMK_PLL2_MISC) & 0xFF;
    int pwrdn = iic_read_clk_reg(ADR_REG_LMK_PLL2_PRE_PD) & 0xFF;
    int pll140= iic_read_clk_reg(ADR_REG_LMK_PLL1) & 0xFF;
    int sd1   = iic_read_clk_reg(ADR_REG_LMK_SYSREF_DIV1) & 0xFF;
    int sd0   = iic_read_clk_reg(ADR_REG_LMK_SYSREF_DIV0) & 0xFF;
    int clkin = iic_read_clk_reg(ADR_REG_LMK_CLKIN) & 0xFF;
    int polmx = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;
    int ck2r1 = iic_read_clk_reg(ADR_REG_LMK_CLKIN2_R1) & 0xFF;
    int ck2r0 = iic_read_clk_reg(ADR_REG_LMK_CLKIN2_R0) & 0xFF;
    int p1n1  = iic_read_clk_reg(ADR_REG_LMK_PLL1_N1) & 0xFF;
    int p1n0  = iic_read_clk_reg(ADR_REG_LMK_PLL1_N0) & 0xFF;
    int cpld1 = iic_read_cpld_reg(IIC_CPLD_REG_CTRL) & 0xFF;

    int pll1_locked = (rb182 & LMK_RB_PLL1_LD_BIT) ? 1 : 0;
    int pll1_lost   = (rb182 & 0x04) ? 1 : 0;   /* RB_PLL1_LD_LOST sticky */
    int pll2_locked = (rb183 & LMK_RB_PLL2_LD_BIT) ? 1 : 0;
    int pll2_lost   = (rb183 & 0x04) ? 1 : 0;   /* RB_PLL2_LD_LOST sticky */
    int vco_mux     = (osc >> 5) & 0x3;
    int oscout_fmt  =  osc       & 0xF;
    int p_field     = (p162 >> 5) & 0x7;
    int p_val       = lmk_decode_pll2_p(p_field);
    int doubler     = (p162 & 0x1) ? 2 : 1;
    int xtal_en     = (p162 >> 1) & 0x1;
    int oscfreq     = (p162 >> 2) & 0x7;
    int pll2_r      = ((r1 & 0x0F) << 8) | r0;
    int pll2_n_spi  = ((n2 & 0x03) << 16) | (n1 << 8) | n0;
    int pll2_n_map  = ((n2i & 0x03) << 16) | (n1i << 8) | n0i;
    /* After soft reset, 0x166..0x168 stay at POR until pll2_path runs.  Reading them early
     * (e.g. pll1_wait_lock failed → dump before pll2_path) yields N_spi≈12 and bogus f_VCO.
     * Frequency math below uses regmap target whenever SPI disagrees with intent. */
    int pll2_n_math = (pll2_n_spi != pll2_n_map) ? pll2_n_map : pll2_n_spi;
    int sysref_div  = ((sd1 & 0x1F) << 8) | sd0;
    int ck2_en      = (clkin >> 5) & 0x1;
    int ck1_en      = (clkin >> 4) & 0x1;
    int ck0_en      = (clkin >> 3) & 0x1;
    int ck2_typ     = (clkin >> 2) & 0x1;
    int ck1_typ     = (clkin >> 1) & 0x1;
    int ck0_typ     = (clkin     ) & 0x1;
    int sel_mode    = (polmx >> 4) & 0x7;
    int clkin2_r    = ((ck2r1 & 0x3F) << 8) | ck2r0;
    int pll1_n      = ((p1n1  & 0x3F) << 8) | p1n0;

    /* Implied f_VCO and downstream clocks assuming OSCin = LMK_OSCIN_MHZ_X1000 */
    long long oscin_x1000  = (long long)LMK_OSCIN_MHZ_X1000;
    long long fpd2_x1000   = (pll2_r > 0) ? (oscin_x1000 * doubler) / pll2_r : 0;
    long long fvco_x1000   = fpd2_x1000 * (long long)p_val * (long long)pll2_n_math;
    long long fdclk_x1000  = (fvco_x1000 / 24);                /* DCLKoutX_DIV = 24 in regmap */
    long long fsysref_x1k  = (sysref_div > 0) ? (fvco_x1000 / sysref_div) : 0;
    long long fvco_mhz     = fvco_x1000 / 1000;

    int in_vco0 = (fvco_mhz >= LMK_VCO0_MIN_MHZ && fvco_mhz <= LMK_VCO0_MAX_MHZ);
    int in_vco1 = (fvco_mhz >= LMK_VCO1_MIN_MHZ && fvco_mhz <= LMK_VCO1_MAX_MHZ);

    (void)xil_printf("---- LMK PLL state ----\r\n");
    (void)xil_printf("  CPLD reg1 (osc gates)      = 0x%02X (OSC100_EN=%d OSC491_EN=%d RST_DACS_L=%d LMK_RST=%d)\r\n",
                     cpld1,
                     (cpld1     ) & 0x1,
                     (cpld1 >> 1) & 0x1,
                     (cpld1 >> 2) & 0x1,
                     (cpld1 >> 3) & 0x1);
    /* Sanity hint vs current mode (UM061 §3.7 + dual-loop default). */
    {
        int osc_on = (cpld1 & 0x03) == 0x03;
        int osc_off = (cpld1 & 0x03) == 0x00;
        if (s_lmk_mode == LMK_MODE_DISTRIBUTION && !osc_off) {
            (void)xil_printf("    !! Distribution Mode expects OSC100_EN=0 AND OSC491_EN=0 (UM061 §3.7).\r\n");
        } else if (s_lmk_mode == LMK_MODE_DUAL_LOOP && !osc_on) {
            (void)xil_printf("    !! Dual-Loop expects OSC100_EN=1 AND OSC491_EN=1 — PLL1/PLL2 cannot lock otherwise.\r\n");
        }
    }
    (void)xil_printf("  PLL1 lock (0x182=%02X bit1) = %d  (LD_LOST sticky bit2 = %d → %s)\r\n",
                     rb182, pll1_locked, pll1_lost,
                     pll1_lost ? "LOCKED then LOST (marginal noise)" :
                                 (pll1_locked ? "currently LOCKED" : "never LOCKED (no signal at receiver?)"));
    (void)xil_printf("  PLL2 lock (0x183=%02X bit1) = %d  (LD_LOST sticky bit2 = %d → %s)\r\n",
                     rb183, pll2_locked, pll2_lost,
                     pll2_lost ? "LOCKED then LOST" :
                                 (pll2_locked ? "currently LOCKED" : "never LOCKED"));
    (void)xil_printf("  CLKin status (0x184)       = %02X (CLKin2_SEL=%d CLKin1_SEL=%d CLKin0_SEL=%d  CLKin1_LOS=%d CLKin0_LOS=%d)\r\n",
                     rb184,
                     (rb184 >> 5) & 0x1,
                     (rb184 >> 4) & 0x1,
                     (rb184 >> 3) & 0x1,
                     (rb184 >> 1) & 0x1,
                     (rb184     ) & 0x1);
    (void)xil_printf("  CLKin enable/type (0x146)  = %02X (CLKin2_EN=%d type=%s, CLKin1_EN=%d type=%s, CLKin0_EN=%d type=%s)\r\n",
                     clkin,
                     ck2_en, ck2_typ ? "MOS" : "bipolar",
                     ck1_en, ck1_typ ? "MOS" : "bipolar",
                     ck0_en, ck0_typ ? "MOS" : "bipolar");
    (void)xil_printf("  CLKin_SEL_MODE (0x147[6:4])= %d (%s)\r\n",
                     sel_mode,
                     (sel_mode == 0) ? "CLKin0 manual" :
                     (sel_mode == 1) ? "CLKin1 manual" :
                     (sel_mode == 2) ? "CLKin2 manual" :
                     (sel_mode == 3) ? "Pin select" :
                     (sel_mode == 4) ? "Auto" : "reserved");
    (void)xil_printf("  PLL1 dividers              : CLKin2_R=%d  PLL1_N=%d  ⇒ f_PD1 = %lu Hz\r\n",
                     clkin2_r, pll1_n,
                     (clkin2_r > 0) ? (unsigned long)((LMK_CLKIN2_MHZ_X1000 * 1000UL) / (unsigned)clkin2_r) : 0UL);
    (void)xil_printf("  VCO_MUX / OSCout_FMT (0x138)= %02X  VCO=%s, OSCout_FMT=%d (%s)\r\n",
                     osc,
                     (vco_mux == 0) ? "VCO0" : (vco_mux == 1) ? "VCO1" : "external",
                     oscout_fmt,
                     (oscout_fmt == 0)  ? "powerdown (no DC bias on shared CLKin2 pins)" :
                     (oscout_fmt == 1)  ? "LVDS (weak driver, preserves DC bias)" :
                     (oscout_fmt == 4)  ? "LVPECL 1600 mVpp" :
                     (oscout_fmt == 5)  ? "LVPECL 2000 mVpp" :
                     (oscout_fmt == 14) ? "LVCMOS Off/Off" : "other");
    if (pll2_n_spi != pll2_n_map) {
        (void)xil_printf("  PLL2 N: SPI readback=%d (0x166..168=%02X %02X %02X) ≠ regmap=%d — frequency math uses regmap\r\n",
                         pll2_n_spi, n2, n1, n0, pll2_n_map);
        (void)xil_printf("        (Expected before pll2_path on first boot; if persistent after pll2_path, SPI/load fault.)\r\n");
    }
    (void)xil_printf("  PLL2 dividers              : R=%d  P=%d (field=%d)  N_spi=%d  N_regmap=%d  doubler=%dx  XTAL=%d  OSCin_FREQ=%d\r\n",
                     pll2_r, p_val, p_field, pll2_n_spi, pll2_n_map, doubler, xtal_en, oscfreq);
    {
        int cp_gain = (misc2 >> 3) & 0x3;
        int cp_pol  = (misc2 >> 2) & 0x1;
        int cp_tri  = (misc2 >> 1) & 0x1;
        int wnd     = (misc2 >> 5) & 0x3;
        static const int cp_uA_lut[4] = { 100, 400, 1600, 3200 };
        (void)xil_printf("  PLL2_MISC (0x169)          = %02X  CP_GAIN=%d (%d µA)  CP_POL=%d (%s)  CP_TRI=%d  WND_SIZE=%d (%s)\r\n",
                         misc2, cp_gain, cp_uA_lut[cp_gain & 0x3],
                         cp_pol, cp_pol ? "positive-slope (WRONG for internal VCO)" : "negative-slope (correct)",
                         cp_tri,
                         wnd, (wnd == 2) ? "3.7 ns (correct)" : "INVALID");
        (void)xil_printf("  PLL2_PRE_PD/PLL2_PD (0x173)= %02X  PLL2_PRE_PD=%d  PLL2_PD=%d  (%s)\r\n",
                         pwrdn, (pwrdn >> 6) & 1, (pwrdn >> 5) & 1,
                         ((pwrdn >> 6) & 1) || ((pwrdn >> 5) & 1) ? "BLOCKED — PLL2 cannot lock" : "PLL2 powered up");
        (void)xil_printf("  Power-downs (0x140)        = %02X  PLL1_PD=%d VCO_LDO_PD=%d VCO_PD=%d OSCin_PD=%d\r\n",
                         pll140,
                         (pll140 >> 7) & 1,
                         (pll140 >> 6) & 1,
                         (pll140 >> 5) & 1,
                         (pll140 >> 4) & 1);
    }
    (void)xil_printf("  SYSREF_DIV (0x13A/B)       = %d\r\n", sysref_div);
    (void)xil_printf("  Assumed OSCin              = %lu.%03lu MHz\r\n",
                     (unsigned long)(oscin_x1000 / 1000), (unsigned long)(oscin_x1000 % 1000));
    (void)xil_printf("  Computed f_PD2             = %lu.%03lu MHz\r\n",
                     (unsigned long)(fpd2_x1000 / 1000), (unsigned long)(fpd2_x1000 % 1000));
    (void)xil_printf("  Computed f_VCO             = %lu.%03lu MHz  [%s]\r\n",
                     (unsigned long)(fvco_x1000 / 1000), (unsigned long)(fvco_x1000 % 1000),
                     in_vco0 ? "in VCO0 band" : in_vco1 ? "in VCO1 band" : "OUTSIDE BOTH BANDS — PLL2 cannot lock!");
    (void)xil_printf("  Computed DCLKoutX (÷24)    = %lu.%03lu MHz\r\n",
                     (unsigned long)(fdclk_x1000 / 1000), (unsigned long)(fdclk_x1000 % 1000));
    (void)xil_printf("  Computed SYSREF            = %lu.%03lu MHz  (target %lu.%03lu MHz)\r\n",
                     (unsigned long)(fsysref_x1k / 1000), (unsigned long)(fsysref_x1k % 1000),
                     (unsigned long)(LMK_TARGET_SYSREF_MHZ_X1000 / 1000),
                     (unsigned long)(LMK_TARGET_SYSREF_MHZ_X1000 % 1000));
    if (!pll2_locked) {
        if (!pll1_locked) {
            (void)xil_printf("  >>> PLL2 NOT LOCKED <<<  PLL1 is not locked — fix PLL1 first (OSCin/VCXO, CLKin refs, scope).\r\n");
            (void)xil_printf("      PLL2 cannot be diagnosed meaningfully until OSCin is steered by PLL1.\r\n");
        } else {
            (void)xil_printf("  >>> PLL2 NOT LOCKED <<<  Verify (a) OSCin from VCXO after PLL1 lock,\r\n");
            (void)xil_printf("      (b) LMK_OSCIN_MHZ_X1000=%d kHz matches hardware, and\r\n",
                             LMK_OSCIN_MHZ_X1000);
            (void)xil_printf("      (c) computed f_VCO lies inside VCO0 (%d-%d) or VCO1 (%d-%d) MHz.\r\n",
                             LMK_VCO0_MIN_MHZ, LMK_VCO0_MAX_MHZ, LMK_VCO1_MIN_MHZ, LMK_VCO1_MAX_MHZ);
        }
    }
    (void)xil_printf("------------------------\r\n");
}

//----------------------------------------------------------------
// PLL1-only deep diagnostic: RB_DAC (VCXO tuning word), static vs
// moving DAC over 50 ms, manual-DAC / holdover / LOS controls, and
// divider readback vs regmap.  Does not change PLL programming.
// Prerequisites: FMC selected, LMK SPI unlocked (same as J sweep).
//----------------------------------------------------------------
void lmk_dump_pll1_debug(void)
{
    int rb182;
    int rb184_a, rb185_a, rb184_b, rb185_b;
    int dac_a, dac_b, dac_delta;
    int r146, r147, r13f, r143, r14b, r14c, r150;
    int r157, r158, r159, r15a, r15b, r15c, r15d, r15f;
    int clk2_r_spi, pll1_n_spi, pll1_dld;
    int clk2_r_map, pll1_n_map;
    int misc, cp_gain, cp_pol, cp_tri, wnd;
    int rb188;
    unsigned long f_pd1_hz;
    unsigned long lock_floor_us;

    (void)xil_printf("\r\n==== LMK PLL1 deep diagnostic (RB_PLL1_LD path) ====\r\n");

    rb182 = iic_read_clk_reg(ADR_REG_LMK_PLL1_LD_LOST) & 0xFF;
    rb184_a = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE1) & 0xFF;
    rb185_a = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE0) & 0xFF;
    dac_a = (((rb184_a >> 6) & 3) << 8) | rb185_a;

    (void)xil_printf("[A] 0x182 status = 0x%02X  RB_PLL1_LD(bit1)=%d  RB_PLL1_LD_LOST(bit2)=%d\r\n",
                     rb182, (rb182 >> 1) & 1, (rb182 >> 2) & 1);

    (void)xil_printf("[B] RB_DAC (PLL1 VCXO tuning) 0x184/185 = %02X %02X  -> 10-bit=%d /1023\r\n",
                     rb184_a, rb185_a, dac_a);
    if (dac_a <= 32)
        (void)xil_printf("    DAC near LOW rail — wrong CP_POL, no OSCin feedback, MAN_DAC, or VCXO fault\r\n");
    else if (dac_a >= (1023 - 32))
        (void)xil_printf("    DAC near HIGH rail — same class of analog/config faults\r\n");

    (void)xil_printf("    0x184 CLKin mirror: SEL2=%d SEL1=%d SEL0=%d  LOS1=%d LOS0=%d\r\n",
                     (rb184_a >> 5) & 1, (rb184_a >> 4) & 1, (rb184_a >> 3) & 1,
                     (rb184_a >> 1) & 1, rb184_a & 1);
    (void)xil_printf("    (TI: no CLKin2_LOS in this byte — dead CLKin2 does not show LOS here.)\r\n");

    usleep(50 * 1000);
    rb184_b = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE1) & 0xFF;
    rb185_b = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE0) & 0xFF;
    dac_b = (((rb184_b >> 6) & 3) << 8) | rb185_b;
    dac_delta = dac_b - dac_a;
    (void)xil_printf("[C] RB_DAC after 50 ms: %02X %02X -> 10-bit=%d  delta=%+d\r\n",
                     rb184_b, rb185_b, dac_b, dac_delta);
    if (dac_delta == 0)
        (void)xil_printf("    STATIC DAC — phase detector quiet (no CLKin?), MAN_DAC/holdover, or stuck rail\r\n");
    else
        (void)xil_printf("    DAC moved — charge pump active; if RB_PLL1_LD still 0, freq may be outside DLD window\r\n");

    r146 = iic_read_clk_reg(ADR_REG_LMK_CLKIN) & 0xFF;
    r147 = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;
    r13f = iic_read_clk_reg(ADR_REG_LMK_NCLK) & 0xFF;
    r143 = iic_read_clk_reg(ADR_REG_LMK_DDLY_CLR) & 0xFF;
    r14b = iic_read_clk_reg(ADR_REG_LMK_LOS_TIMEOUT) & 0xFF;
    r14c = iic_read_clk_reg(ADR_REG_LMK_MAN_DAC) & 0xFF;
    r150 = iic_read_clk_reg(ADR_REG_LMK_OVERRIDE) & 0xFF;
    r157 = iic_read_clk_reg(ADR_REG_LMK_CLKIN2_R1) & 0xFF;
    r158 = iic_read_clk_reg(ADR_REG_LMK_CLKIN2_R0) & 0xFF;
    r159 = iic_read_clk_reg(ADR_REG_LMK_PLL1_N1) & 0xFF;
    r15a = iic_read_clk_reg(ADR_REG_LMK_PLL1_N0) & 0xFF;
    r15b = iic_read_clk_reg(ADR_REG_LMK_PLL1_MISC) & 0xFF;
    r15c = iic_read_clk_reg(ADR_REG_LMK_PLL1_DLD_CNT1) & 0xFF;
    r15d = iic_read_clk_reg(ADR_REG_LMK_PLL1_DLD_CNT0) & 0xFF;
    r15f = iic_read_clk_reg(ADR_REG_LMK_PLL1_LDS) & 0xFF;
    rb188 = iic_read_clk_reg(ADR_REG_LMK_RB_HOLDOVER) & 0xFF;

    clk2_r_spi = ((r157 & 0x3F) << 8) | r158;
    pll1_n_spi = ((r159 & 0x3F) << 8) | r15a;
    pll1_dld = ((r15c & 0x3F) << 8) | r15d;

    clk2_r_map = ((lmk04828_reg_data((unsigned int)ADR_REG_LMK_CLKIN2_R1) & 0x3F) << 8)
               | (lmk04828_reg_data((unsigned int)ADR_REG_LMK_CLKIN2_R0) & 0xFF);
    pll1_n_map = ((lmk04828_reg_data((unsigned int)ADR_REG_LMK_PLL1_N1) & 0x3F) << 8)
               | (lmk04828_reg_data((unsigned int)ADR_REG_LMK_PLL1_N0) & 0xFF);

    (void)xil_printf("[D] CLKin 0x146=%02X  CLKin_POL/mux 0x147=%02X  NCLK 0x13F=%02X  DDLY_CLR 0x143=%02X\r\n",
                     r146, r147, r13f, r143);

    (void)xil_printf("[E] Dividers: CLKin2_R spi=%d regmap=%d | PLL1_N spi=%d regmap=%d\r\n",
                     clk2_r_spi, clk2_r_map, pll1_n_spi, pll1_n_map);
    if (clk2_r_spi != clk2_r_map || pll1_n_spi != pll1_n_map)
        (void)xil_printf("    WARNING: SPI readback differs from regmap table.\r\n");

    f_pd1_hz = (clk2_r_spi > 0)
        ? (unsigned long)((LMK_CLKIN2_MHZ_X1000 * 1000UL) / (unsigned long)clk2_r_spi) : 0UL;
    lock_floor_us = (f_pd1_hz > 0UL && pll1_dld > 0)
        ? ((unsigned long)pll1_dld * 1000000UL) / f_pd1_hz : 0UL;
    (void)xil_printf("    Using LMK_CLKIN2_MHZ_X1000=%d: f_PD1=%lu Hz  PLL1_DLD_CNT=%d -> floor ~%lu us\r\n",
                     LMK_CLKIN2_MHZ_X1000, f_pd1_hz, pll1_dld, lock_floor_us);
    if (pll1_n_spi > 0 && clk2_r_spi > 0) {
        unsigned long long ratio_x1000 =
            (unsigned long long)pll1_n_spi * 1000ULL / (unsigned long long)clk2_r_spi;
        (void)xil_printf("    Ratio PLL1_N/CLKin2_R = %lu.%03lu (OSCin/CLKin if loop locks)\r\n",
                         (unsigned long)(ratio_x1000 / 1000UL),
                         (unsigned long)(ratio_x1000 % 1000UL));
    }

    misc = r15b & 0xFF;
    cp_gain = misc & 0x0F;
    cp_pol = (misc >> 4) & 1;
    cp_tri = (misc >> 5) & 1;
    wnd = (misc >> 6) & 3;
    (void)xil_printf("[F] PLL1_MISC 0x15B=%02X  WND=%d CP_TRI=%d CP_POL=%d CP_GAIN=%d",
                     misc, wnd, cp_tri, cp_pol, cp_gain);
    (void)xil_printf("  (FMC216 VCXO expects CP_POL=1 pos-slope per regmap comments)\r\n");

    (void)xil_printf("[G] PLL1_LD_MUX/type 0x15F=%02X  LD_MUX=%d LD_TYPE=%d\r\n",
                     r15f, (r15f >> 3) & 0x1F, r15f & 7);

    /* TI SNAS605 / E2E plain-text map: 0x14B LOS_TIMEOUT[7:6], LOS_EN[5], TRACK[4],
     * HOLDOVER_FORCE[3], MAN_DAC_EN[2], MAN_DAC[9:8][1:0] */
    {
        int los_to = (r14b >> 6) & 3;
        int los_en = (r14b >> 5) & 1;
        int track_en = (r14b >> 4) & 1;
        int holov_frc = (r14b >> 3) & 1;
        int man_dac_en = (r14b >> 2) & 1;
        int man98 = r14b & 3;
        int man_word = ((man98 << 8) | (r14c & 0xFF)) & 0x3FF;

        (void)xil_printf("[H] 0x14B = 0x%02X  LOS_TIMEOUT=%d LOS_EN=%d TRACK=%d HOLDOV_FRC=%d MAN_DAC_EN=%d  MAN_DAC[9:8]=%d\r\n",
                         r14b, los_to, los_en, track_en, holov_frc, man_dac_en, man98);
        if (man_dac_en)
            (void)xil_printf("    WARNING: MAN_DAC_EN=1 — PLL1 DAC is driven from manual 0x14B[1:0]+0x14C word 0x%03X, not the PLL.\r\n",
                             man_word);
    }

    /* 0x150: bits 7:5 reserved 0; TI SNAS605 */
    (void)xil_printf("[I] 0x150 HOLDOVER cfg = 0x%02X  PLL1_DET=%d LOS_DET=%d VTUNE_DET=%d HITLESS=%d HOLDOVER_EN=%d\r\n",
                     r150,
                     (r150 >> 4) & 1, (r150 >> 3) & 1, (r150 >> 2) & 1,
                     (r150 >> 1) & 1, r150 & 1);
    if (r150 & 1)
        (void)xil_printf("    NOTE: HOLDOVER_EN=1 — check RB_HOLDOVER (0x188) during fault hunt.\r\n");

    (void)xil_printf("[J] 0x188 RB_HOLDOVER byte = 0x%02X  RB_HOLDOVER(bit4)=%d\r\n",
                     rb188, (rb188 >> 4) & 1);

    (void)xil_printf("[K] Readback checklist if PLL1 never locks:\r\n");
    (void)xil_printf("    - Scope CLKin2± / OSCin± after CPLD OSC100_EN+OSC491_EN; verify freq/amplitude.\r\n");
    (void)xil_printf("    - If RB_DAC static and mid/high/low: likely no valid CLKin at PLL1 R-divider.\r\n");
    (void)xil_printf("    - If RB_DAC moves but no lock: wrong CLKin frequency vs N/R (measure CLKin).\r\n");
    (void)xil_printf("    - J sweep all zeros + static DAC: analog path or buffer type (0x146 CLKin2_TYPE).\r\n");
    (void)xil_printf("==========================================================\r\n");
}

//----------------------------------------------------------------
// Force PLL2 frequency calibration (FCAL) and wait for lock.
// Per SNAS605 §9.3.6, *any* write to PLL2_N[7:0] (0x168) re-arms
// FCAL while PLL2_FCAL_DIS = 0.  However, an already-running PLL2
// state machine can sometimes ignore a re-arm if the previous FCAL
// is still considered "in progress" — so before re-triggering we
// briefly set PLL2_FCAL_DIS = 1 (in 0x166), then back to 0, which
// forces the chip to drop any prior FCAL state and start fresh.
//
// Polls RB_PLL2_LD (0x183 bit 1) for up to ~max_ms, sampling every
// 1 ms.  Also tracks the *peak* observed value of bit 1 across the
// poll loop, so the caller can tell the difference between
//   "PLL2 has never locked at all" (peak == 0, hard configuration bug) vs.
//   "PLL2 keeps grabbing then dropping lock"     (peak == 1 but final == 0,
//    points at marginal loop-filter / damping issue).
// Returns 1 if locked at end, 0 if timed out.  *peak_out (if non-NULL)
// receives the highest RB_PLL2_LD value seen during the wait.
//
// Timing floor for lock detection:
//   PLL2_DLD_CNT = 1024 cycles × T_PD2 (6.25 µs at f_PD2 = 160 kHz)
//                = 6.4 ms minimum for RB_PLL2_LD to assert *after*
//   FCAL completes and the loop is steady inside the 3.7 ns DLD
//   window.  FCAL itself adds a few-millisecond band-search.  500 ms
//   per attempt is generous but lets us see slow pull-in.
//----------------------------------------------------------------
static int lmk_force_pll2_fcal_wait_peak(int max_ms, int *peak_out)
{
    int k;
    int loops = (max_ms <= 0) ? 1 : max_ms;
    int peak  = 0;
    int last  = 0;

    /* Drop any prior FCAL state by toggling PLL2_FCAL_DIS = 1 → 0. */
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_FCAL, 0x04);   /* PLL2_FCAL_DIS = 1 */
    usleep(200);
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_FCAL, lmk04828_reg_data(ADR_REG_LMK_PLL2_FCAL));
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_N1,   lmk04828_reg_data(ADR_REG_LMK_PLL2_N1));
    (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_N0,   lmk04828_reg_data(ADR_REG_LMK_PLL2_N0));

    for (k = 0; k < loops; k++) {
        int rb = iic_read_clk_reg(ADR_REG_LMK_PLL2_LD_LOST) & 0xFF;
        last = (rb & LMK_RB_PLL2_LD_BIT) ? 1 : 0;
        if (last) {
            peak = 1;
            if (peak_out) *peak_out = peak;
            return 1;
        }
        usleep(1000);
    }
    if (peak_out) *peak_out = peak;
    (void)last;
    return 0;
}

static int lmk_force_pll2_fcal_wait(int max_ms)
{
    return lmk_force_pll2_fcal_wait_peak(max_ms, NULL);
}

//----------------------------------------------------------------
// PLL2 lock with retry — re-arm FCAL between attempts.  PLL2's
// VCO calibration is a one-shot that latches whichever VCO band
// best matches OSCin at the instant FCAL runs.  If OSCin is still
// recovering from a PLL1 transient, FCAL can latch the wrong band
// and PLL2 never locks even after OSCin stabilises.  Each retry
// fully drops FCAL (DIS=1→0) and re-writes PLL2_N[7:0] (0x168) to
// re-trigger calibration.  Per attempt we also report the peak
// observed RB_PLL2_LD value, which distinguishes "never locked"
// (config bug) from "transiently locked then lost" (loop filter /
// damping issue).
//----------------------------------------------------------------
static int lmk_pll2_lock_with_retry(int attempts, int per_attempt_ms)
{
    int n;
    int locked = 0;

    for (n = 0; n < attempts && !locked; n++) {
        int peak = 0;
        if (n > 0)
            (void)xil_printf("    PLL2 attempt %d/%d: re-arming FCAL (DIS=1→0)\r\n",
                             n + 1, attempts);
        locked = lmk_force_pll2_fcal_wait_peak(per_attempt_ms, &peak);
        if (!locked) {
            int rb = iic_read_clk_reg(ADR_REG_LMK_PLL2_LD_LOST) & 0xFF;
            (void)xil_printf("    PLL2 attempt %d/%d end: RB_PLL2_LD peak=%d, 0x183=0x%02X (LD_LOST sticky=%d)\r\n",
                             n + 1, attempts, peak, rb & 0xFF,
                             (rb >> 2) & 1);
        }
    }

    return locked;
}

//----------------------------------------------------------------
// Wait for PLL1 lock.  RB_PLL1_LD (0x182 bit 1) needs PLL1_DLD_CNT
// consecutive PFD cycles in window.  Our regmap programs
// PLL1_DLD_CNT = 0x400 = 1024; at f_PD1 = 80 kHz that is 12.8 ms.
//----------------------------------------------------------------
static int lmk_wait_pll1_lock(int max_ms)
{
    int k;
    int loops = (max_ms <= 0) ? 1 : max_ms;

    for (k = 0; k < loops; k++) {
        int rb = iic_read_clk_reg(ADR_REG_LMK_PLL1_LD_LOST) & 0xFF;
        if (rb & LMK_RB_PLL1_LD_BIT)
            return 1;
        usleep(1000);
    }
    return 0;
}

//----------------------------------------------------------------
// PLL1 lock with retry — force a CLKin re-acquisition between
// attempts.  The OSCout/CLKin2 shared pin pair on the LMK04828
// gives borderline signal integrity at the CLKin2 receiver on the
// FMC216 board, so PLL1's first lock attempt after a fresh reset
// frequently fails to converge even with a clean reference present.
// Re-writing 0x147 (CLKin_SEL_POL/CLKin_SEL_MODE) restarts the
// PLL1 R-counter and the input clock acquisition state machine,
// giving the loop a fresh shot.  Each attempt waits up to
// per_attempt_ms for RB_PLL1_LD; we try up to attempts times.
// Returns 1 if any attempt locked, 0 if all attempts timed out.
//----------------------------------------------------------------
static int lmk_pll1_lock_with_retry(int attempts, int per_attempt_ms)
{
    int n;
    int locked = 0;

    for (n = 0; n < attempts && !locked; n++) {
        if (n > 0) {
            /* Force a CLKin re-acquisition: temporarily switch to a
             * different CLKinX, then back to the configured source.
             * This resets the LMK's input-clock-mux state machine and
             * the PLL1 R-counter, kicking the loop into a fresh
             * acquisition attempt with the same reference. */
            int polmx = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;
            int src   = s_lmk_pll1_clkin & 0x7;
            /* Pick any CLKinX != src for the "kick" write. */
            int other = (src == 2) ? 1 : 2;
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, (polmx & 0x0F) | ((other & 0x7) << 4));
            usleep(2000);
            (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, (polmx & 0x0F) | ((src   & 0x7) << 4));
            usleep(2000);
            (void)xil_printf("    PLL1 attempt %d/%d: re-armed CLKin acquisition (src=CLKin%d)\r\n",
                             n + 1, attempts, src);
        }
        locked = lmk_wait_pll1_lock(per_attempt_ms);
    }

    return locked;
}

//----------------------------------------------------------------
// Diagnostic: try each LMK CLKin (0/1/2) as PLL1 reference and
// report which (if any) lets PLL1 lock.  Useful when the on-board
// 100 MHz oscillator is suspected dead / mis-routed: a successful
// lock on CLKin1 (with an external 100 MHz fed into the FMC216
// front-panel EXT CLK IN) isolates the fault to the on-board
// CCLD-033-50 path.  Caller must already have unlocked SPI and
// selected the FMC I2C mux.
//----------------------------------------------------------------
void lmk_clksrc_sweep_test(void)
{
    int n;

    (void)xil_printf("\r\n==== LMK CLKin sweep (PLL1 reference fault isolation) ====\r\n");
    (void)xil_printf("Selecting each CLKinX manually for ~250 ms and reading back PLL1 lock.\r\n");

    for (n = 0; n <= 2; n++) {
        int nRdata = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;
        int nWdata = (nRdata & 0x0F) | ((n & 0x7) << 4);
        int locked;
        int rb184;

        (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, nWdata);
        usleep(2000);
        locked = lmk_wait_pll1_lock(250);
        rb184  = iic_read_clk_reg(ADR_REG_LMK_RB_DAC_VALUE1) & 0xFF;

        (void)xil_printf("  CLKin%d manual : 0x147=0x%02X  CLKin%d_SEL=%d  PLL1_LOCK=%d\r\n",
                         n, nWdata,
                         n, (rb184 >> (3 + n)) & 0x1,
                         locked);
        if (locked) {
            (void)xil_printf("    >>> PLL1 LOCKED on CLKin%d.  This is the live reference.\r\n", n);
        }
    }

    {
        int src   = s_lmk_pll1_clkin & 0x7;
        int nRdata = iic_read_clk_reg(ADR_REG_LMK_CLKIN_POL) & 0xFF;
        int nWdata = (nRdata & 0x0F) | (src << 4);
        (void)iic_write_clk_reg(ADR_REG_LMK_CLKIN_POL, nWdata);
        (void)xil_printf("Restored CLKin_SEL_MODE = CLKin%d manual (0x147 = 0x%02X)\r\n",
                         src, nWdata);
    }
    (void)xil_printf("==========================================================\r\n");
}

void debug_clocks_fmc(int nFMC)
{
    int present;
    int nCtrlBefore, nCtrlAfter;
    int nSpi0, nSpi1, nSpi2;

    if ((nFMC != FMC0) && (nFMC != FMC1)) {
        (void)xil_printf("Clock debug: invalid FMC index %d (use 0 or 1)\r\n", nFMC);
        return;
    }

    (void)xil_printf("\r\n================ Clock Debug FMC%d ================\r\n", nFMC);
    (void)xil_printf("Step 1: Detect FMC and select I2C mux\r\n");
    present = is_present_fmc((nFMC == FMC0) ? FMC_BOARD_0 : FMC_BOARD_1);
    (void)xil_printf("  presence = %d\r\n", present);
    if (!present) {
        (void)xil_printf("  Abort: FMC%d not detected\r\n", nFMC);
        return;
    }
    iic_enable_fmc(nFMC);
    iic_set_fmc_spi4();
    iic_read_fmc_mux();

    (void)xil_printf("Step 2: Pre-init ID and control readback\r\n");
    nCtrlBefore = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
    (void)xil_printf("  CPLD CTRL pre = 0x%02X\r\n", nCtrlBefore & 0xFF);
    lmk_report_reg("ID_DEVICE_TYPE", ADR_REG_LMK_ID_DEVICE_TYPE, DEF_LMK_ID_DEVICE_TYPE, 1);
    lmk_report_reg("ID_PROD1",       ADR_REG_LMK_ID_PROD1,       DEF_LMK_ID_PROD1,       1);
    lmk_report_reg("ID_PROD0",       ADR_REG_LMK_ID_PROD0,       DEF_LMK_ID_PROD0,       1);
    lmk_report_reg("ID_MASKREV",     ADR_REG_LMK_ID_MASKREV,     DEF_LMK_ID_MASKREV,     1);
    lmk_report_reg("ID_VNDR1",       ADR_REG_LMK_ID_VNDR1,       DEF_LMK_ID_VNDR1,       1);
    lmk_report_reg("ID_VNDR0",       ADR_REG_LMK_ID_VNDR0,       DEF_LMK_ID_VNDR0,       1);
    lmk_report_reg("SPI_LOCK2 pre",  ADR_REG_LMK_SPI_LOCK2,      0x83,                    0);

    (void)xil_printf("Step 3: Program LMK (fmc216_clks_init)\r\n");
    fmc216_clks_init(nFMC);

    (void)xil_printf("Step 4: Post-init focused clock register report\r\n");
    nCtrlAfter = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
    (void)xil_printf("  CPLD CTRL post = 0x%02X\r\n", nCtrlAfter & 0xFF);
    nSpi0 = iic_read_clk_reg(ADR_REG_LMK_SPI_LOCK0);
    nSpi1 = iic_read_clk_reg(ADR_REG_LMK_SPI_LOCK1);
    nSpi2 = iic_read_clk_reg(ADR_REG_LMK_SPI_LOCK2);
    (void)xil_printf("  LMK SPI lock regs = %02X %02X %02X (expect 01 01 01)\r\n",
        nSpi0 & 0xFF, nSpi1 & 0xFF, nSpi2 & 0xFF);

    lmk_report_reg("CLK0_1_ODL",     ADR_REG_LMK_CLK0_1_ODL,     DEF_LMK_CLK0_1_ODL,     1);
    lmk_report_reg("CLK10_11_ODL",   ADR_REG_LMK_CLK10_11_ODL,   DEF_LMK_CLK10_11_ODL,   1);
    lmk_report_reg("SDCLK1011_PD",   ADR_REG_LMK_SDCLK1011_PD,   DEF_LMK_SDCLK1011_PD,   1);
    lmk_report_reg("SDCLK1011_FMT",  ADR_REG_LMK_SDCLK1011_POLFMT, DEF_LMK_SDCLK1011_POLFMT, 1);
    lmk_report_reg("SYSREF_DIV1",    ADR_REG_LMK_SYSREF_DIV1,    DEF_LMK_SYSREF_DIV1,    1);
    lmk_report_reg("SYSREF_DIV0",    ADR_REG_LMK_SYSREF_DIV0,    DEF_LMK_SYSREF_DIV0,    1);
    lmk_report_reg("CLKIN",          ADR_REG_LMK_CLKIN,          DEF_LMK_CLKIN,          1);
    lmk_report_reg("CLKIN_POL",      ADR_REG_LMK_CLKIN_POL,      0,                      0);
    lmk_report_reg("PLL2_R0",        ADR_REG_LMK_PLL2_R0,        DEF_LMK_PLL2_R0,        1);
    lmk_report_reg("PLL2_N0",        ADR_REG_LMK_PLL2_N0,        DEF_LMK_PLL2_N0,        1);
    lmk_report_reg("PLL2_P",         ADR_REG_LMK_PLL2_P,         DEF_LMK_PLL2_P,         1);
    lmk_report_reg("PLL2_MISC",      ADR_REG_LMK_PLL2_MISC,      DEF_LMK_PLL2_MISC,      1);
    lmk_report_reg("PLL1_LD_LOST",   ADR_REG_LMK_PLL1_LD_LOST,   0,                      0);
    lmk_report_reg("PLL2_LD_LOST",   ADR_REG_LMK_PLL2_LD_LOST,   0,                      0);
    lmk_report_reg("RB_HOLDOVER",    ADR_REG_LMK_RB_HOLDOVER,    0,                      0);
    lmk_report_reg("RB_DAC_VALUE1",  ADR_REG_LMK_RB_DAC_VALUE1,  0,                      0);

    /* Decoded PLL state — the single most useful debug print when SYSREF or refclk are wrong.
     * Reports PLL1/PLL2 lock, CLKin select, dividers, and the implied f_VCO assuming
     * OSCin = LMK_OSCIN_MHZ_X1000.  Flags VCO out-of-band (= unlock cause) explicitly. */
    lmk_dump_pll_state();

    // SYSREF / SYNC enable chain (SNAS605 §9.3.1, §9.3.2.1). Expected post-init values:
    //   0x10C SDCLK3       = 0x20 (SDCLKout3_MUX = 1 → SYSREF on SDCLKout3)
    //   0x10E SDCLK23_PD   = 0x70 (CLKout2_3 pair on, SDCLKout3 buffer on)
    //   0x10F SDCLK23_FMT  = 0x10 (CLKout3_FMT = LVDS)
    //   0x139 SYSREFMUX    = 0x03 (continuous SYSREF)
    //   0x140 PLL1         = 0x01 (SYSREF block on, only pulser PD)
    //   0x143 DDLY_CLR     = 0x11 (SYSREF_DDLY_CLR cleared after SYNC, SYNC_EN=1, SYNC_MODE=01)
    //   0x144 SYNC_DIS     = 0xFF (alignment locked: SYSREF/SYNC events ignored by dividers)
    lmk_report_reg("SDCLK3 [0x10C]", ADR_REG_LMK_SDCLK3,         DEF_LMK_SDCLK3,         1);
    lmk_report_reg("SDCLK23_PD",     ADR_REG_LMK_SDCLK23_PD,     DEF_LMK_SDCLK23_PD,     1);
    lmk_report_reg("SDCLK23_POLFMT", ADR_REG_LMK_SDCLK23_POLFMT, DEF_LMK_SDCLK23_POLFMT, 1);
    lmk_report_reg("SYSREFMUX",      ADR_REG_LMK_SYSREFMUX,      DEF_LMK_SYSREFMUX,      1);
    lmk_report_reg("PLL1 [0x140]",   ADR_REG_LMK_PLL1,           DEF_LMK_PLL1,           1);
    lmk_report_reg("DDLY_CLR post",  ADR_REG_LMK_DDLY_CLR,       0x11,                   1);
    lmk_report_reg("SYNC_DIS post",  ADR_REG_LMK_SYNC_DIS,       0xFF,                   1);

    /* IBUFDS_GTE4 uses REFCLK_HROW_CK_SEL="01" → ODIV2 = refclk/2, so J16 is DCLKout10/2.
     * Dual-Loop and 'B' both put 100 MHz on DCLKout10 → J16 = 50 MHz.
     * J15 SYSREF print uses LMK_TARGET_SYSREF (3.125 MHz Dual-Loop). After 'B' expect 6.25 MHz. */
    (void)xil_printf("Probe expectation (clkdebug top):\r\n");
    (void)xil_printf("  J15 = p_debug_out[4] = fmc0_tx_sysref     = SDCLKout3              → expect %lu.%03lu MHz\r\n",
                     (unsigned long)(LMK_TARGET_SYSREF_MHZ_X1000 / 1000),
                     (unsigned long)(LMK_TARGET_SYSREF_MHZ_X1000 % 1000));
    (void)xil_printf("  J16 = p_debug_out[5] = bufgt_fmc0_tx_refclk = DCLKout10 ÷2 (GTE4)  → expect %lu.%03lu MHz\r\n",
                     (unsigned long)((LMK_TARGET_DCLK_MHZ_X1000 / 2) / 1000),
                     (unsigned long)((LMK_TARGET_DCLK_MHZ_X1000 / 2) % 1000));
    (void)xil_printf("================ End Clock Debug FMC%d ================\r\n\r\n", nFMC);
}


//---------------------------------------------------------
// Program FMC216 clock chip to unlock SPI
//---------------------------------------------------------
void fmc216_clks_spi_unlock()
{
    xil_printf ("fmc216_clks_spi_unlock()\r\n");

    // (Datasheet p101) 0, 0, 83 to allow SPI write access
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK0, 0);
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK1, 0);
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK2, 83);

    xil_printf ("fmc216 PLL chip write unlocked\r\n");
}
//---------------------------------------------------------
// Program FMC216 clock chip to lock SPI (Prevent writes)
// LMK04828 datasheet: registers 0x1FFD, 0x1FFE, 0x1FFF must be
// written in order. 0x1FFF=83 unlocks; any other value (0-82 or
// 84-255) locks. Note: 0x1FFF=0 is also a locked state but 1 is
// used here to be unambiguously non-zero and non-83.
//---------------------------------------------------------
void fmc216_clks_spi_lock()
{
    xil_printf ("fmc216_clks_spi_lock()\r\n");

    // Non-zero values for 0x1FFD and 0x1FFE, and any value != 83 for 0x1FFF
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK0, 1);
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK1, 1);
    iic_write_clk_reg(ADR_REG_LMK_SPI_LOCK2, 1);   // was 0, which also unlocks

    xil_printf ("fmc216 PLL chip write locked\r\n");
}


//---------------------------------------------------------
// Program FMC216 LMK04828 using TI SNAS605 §9.5.1 (LMK04828).
//
// The function honors two module-level selectors:
//   s_lmk_mode       : LMK_MODE_DUAL_LOOP (default) or LMK_MODE_DISTRIBUTION
//   s_lmk_pll1_clkin : which CLKinX (0/1/2) is selected as the active reference
//
// Sequence in DUAL-LOOP mode (TI SNAS605 §9.4.1):
//   1. SPI unlock
//   2. CPLD osc gate ENABLE (OSC100_EN, OSC491_EN = 1) + 100 ms warm-up
//   3. CPLD LMK_RESET pulse (Abaco FMC216 UM)
//   4. Reg 0x000 RESET = 1 (0x80)
//   5. All mapped registers 0x002..0x165 from regmap (sorted)
//   6. Clear 0x000 (soft reset release)  -- needed before PLL1 acquisition
//   7. CLKinX source override (R counters / type / 0x147 select)
//   8. 0x171 / 0x172 / OPT — then wait for PLL1 lock (CLKin -> OSCin)
//   9. After PLL1 settle + CLR LD_LOST bits: program 0x166..0x174 (PLL2 path), then PLL2 FCAL wait
//  10. Status / SPI-lock regs, SYNC sequence, CLKinX select, SPI lock
//
// Sequence in DISTRIBUTION mode (TI SNAS605 §9.4.5, Table 10):
//   1..4. Same as above (SPI unlock, CPLD osc gate DISABLE, CPLD LMK reset, 0x000 RESET=1).
//   5. All mapped registers 0x002..0x165 from regmap (dual-loop defaults — overridden next).
//   6. lmk_apply_distribution_overrides_fin_100m()  [STILL UNDER RESET]:
//        0x140 = 0xF1 (PLL1/VCO_LDO/VCO/OSCin powered down)
//        0x173 = 0x60 (PLL2_PRE/PLL2 powered down)
//        0x138 = 0x40 (VCO_MUX = External, OSCout_FMT = 0)
//        0x147 = 0x10 (CLKin1 manual sel, CLKin1_OUT_MUX = Fin)
//        DCLKout?_MUX = 2 (Bypass) for the six DAC device-clock pairs
//        DCLKout10    = Fin/2 (MUX=0 divider, DIV=2) for the FPGA GT refclk
//        SYSREF_DIV   = 32 (6.25 MHz from 200 MHz Fin)
//   7. Const/OPT writes (harmless when PLLs off; keeps deterministic chip state)
//   8. Clear 0x000 (soft reset release) — chip wakes up directly in Distribution Mode
//      with DACCLK = Fin = 200 MHz, DCLKout10 = 100 MHz, SDCLKout3 = 6.25 MHz
//      from the first clock cycle after release; no dual-loop transient.
//   9. SKIP PLL1/PLL2 lock waits and 0x166..0x174 PLL2 path entirely
//  10. Status / SPI-lock regs, SYNC sequence, CLKin1 select, SPI lock
//---------------------------------------------------------
void fmc216_clks_init(int nFMC)
{
    int nCtrl = 0;
    int buf[NUM_REGS_LMK04828];
    int na;
    unsigned a;
    int pll1_ok;

    (void)nFMC;

    xil_printf ("fmc216_clks_init() TI 9.5.1 (regmap-based)\r\n");

    s_lmk_dbg_seq = 0U;
    s_lmk_dbg_on  = 1;
    xil_printf ("LMK04828 SPI write trace ON (sequence = order of CPLD SPI writes to LMK)\r\n");

    lmk_dbg_set_phase("spi_unlock");
    fmc216_clks_spi_unlock();

    /* FMC216 UM061 §3.7: CPLD register 1 (IIC_CPLD_REG_CTRL) gates the two on-board
     * oscillators that feed the LMK04828:
     *   bit 0 = OSC100_EN  → 100 MHz CCLD-033-50 → CLKin2 (PLL1 reference)
     *   bit 1 = OSC491_EN  → 491.52 MHz VS-705 VCXO → OSCin (PLL2 reference)
     *
     * In Dual-Loop mode both must be high or PLL1/PLL2 can't lock.  In Distribution
     * Mode UM061 §3.7 ("External clock") explicitly states both must be POWERED DOWN
     * "to reduce possible noise and interference" since neither internal PLL is used.
     * Either way it's a read-modify-write so we don't disturb other bits. */
    if (s_lmk_mode == LMK_MODE_DISTRIBUTION) {
        lmk_dbg_set_phase("cpld_disable_oscillators");
        nCtrl = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl & ~0x03));  /* clear OSC100_EN | OSC491_EN */
        xil_printf("  CPLD reg1: OSC100_EN=0, OSC491_EN=0 (both on-board oscillators OFF� UM061 3.7)\r\n");
        /* No warm-up needed when powering down.  Small settle so the I2C side completes. */
        usleep(2000);
    } else {
        lmk_dbg_set_phase("cpld_enable_oscillators");
        nCtrl = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
        iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl | 0x03));   /* OSC100_EN | OSC491_EN */
        xil_printf("  CPLD reg1: OSC100_EN=1, OSC491_EN=1 (on-board 100 MHz + 491.52 MHz VCXO ON)\r\n");
        /* CCLD-033-50 (100 MHz) and VS-705 (491.52 MHz) both need warm-up after enable.
         * FMC216 UM only says "enable oscillators"; datasheet specs are typically ms–100 ms
         * to rated amplitude.  2 ms was empirically marginal — PLL1 intermittently never
         * acquired.  100 ms is conservative and purely startup delay (no LMK registers yet). */
        usleep(100 * 1000);
    }

    lmk_dbg_set_phase("cpld_lmk_reset_pulse");
    nCtrl = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
    iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl & ~0x08));
    iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl |  0x08));
    usleep(2000);
    iic_write_cpld_reg(IIC_CPLD_REG_CTRL, (u8)(nCtrl & ~0x08));

    lmk_dbg_set_phase("lmk_soft_reset_assert");
    (void)iic_write_clk_reg(ADR_REG_LMK_RESET, 0x80);

    lmk_dbg_set_phase("regmap_0x002_0x165_sorted");
    na = lmk04828_fill_addrs_from_table(0x002, 0x165, buf, NUM_REGS_LMK04828);
    lmk04828_write_addrs_sorted_unique(buf, na);

    /* Branch on clock topology.  Distribution Mode bypasses both PLLs and routes
     * external CLKin1/Fin straight through the output dividers, so PLL waits and
     * the 0x166..0x174 PLL2 path are skipped (TI SNAS605 §9.4.5, Table 10).
     *
     * Ordering note: In Distribution Mode we apply the mode-specific overrides
     * (0x140 power-downs, VCO_MUX, DCLKoutX_MUX bypass, SYSREF_DIV) BEFORE
     * releasing 0x000 RESET, so the chip wakes up directly in its final state
     * and never spends a transient period operating in dual-loop config with
     * dead OSCin/CLKin2.  In Dual-Loop mode reset is released first because
     * PLL1 acquisition and PLL2 FCAL must run with the chip out of reset. */
    xil_printf("fmc216 LMK mode: %s\r\n", lmk_mode_str(s_lmk_mode));

    if (s_lmk_mode == LMK_MODE_DISTRIBUTION) {
        /* All Distribution-mode overrides are loaded WHILE 0x000.RESET is still
         * asserted.  Per SNAS605 §9.7.1 the SPI port is writable during reset and
         * the register image is latched when RESET is released — so the chip exits
         * reset already configured for Distribution Mode (no dual-loop transient). */
        lmk_dbg_set_phase("distribution_mode_overrides");
        lmk_apply_distribution_overrides_fin_100m();

        /* Const/OPT writes are harmless when PLLs are off; preserve them for
         * deterministic chip state across mode changes (TI SNAS605 §9.5.1). */
        lmk_dbg_set_phase("const_opt_regs");
        (void)iic_write_clk_reg(ADR_REG_LMK_CONST1, 0xAA);
        (void)iic_write_clk_reg(ADR_REG_LMK_CONST2, 0x02);
        (void)iic_write_clk_reg(ADR_REG_LMK_OPT_REG1, DEF_LMK_OPT_REG1);
        (void)iic_write_clk_reg(ADR_REG_LMK_OPT_REG2, DEF_LMK_OPT_REG2);

        lmk_dbg_set_phase("lmk_soft_reset_release");
        (void)iic_write_clk_reg(ADR_REG_LMK_RESET, lmk04828_reg_data(ADR_REG_LMK_RESET));
        usleep(10 * 1000);   /* Let digital exit reset; outputs come up at Fin */

        pll1_ok = 0;  /* Not applicable in Distribution Mode */
        xil_printf("  Distribution Mode active — PLL1/PLL2 waits SKIPPED (both powered down).\r\n");
        xil_printf("  Verify on scope: DACCLK = Fin (200 MHz), DCLKout10 = 100 MHz, SDCLKout3 = 6.25 MHz.\r\n");
    } else {
        /* Dual-Loop: release reset first so PLL1 can start acquiring CLKin during
         * the subsequent CLKin source override + PLL1 lock-wait sequence. */
        lmk_dbg_set_phase("lmk_soft_reset_release");
        (void)iic_write_clk_reg(ADR_REG_LMK_RESET, lmk04828_reg_data(ADR_REG_LMK_RESET));
        usleep(10 * 1000);   /* Let digital exit reset before OPT writes + PLL1 acquisition */

        /* Patch CLKin?_R / CLKin?_TYPE / 0x147 for whichever CLKinX is the active PLL1
         * reference (see s_lmk_pll1_clkin).  Must happen AFTER the sorted regmap write
         * (which programs the default-source values) but BEFORE PLL1 acquisition. */
        lmk_dbg_set_phase("clkin_source_override");
        lmk_apply_clkin_source_overrides();

        lmk_dbg_set_phase("const_opt_regs");
        (void)iic_write_clk_reg(ADR_REG_LMK_CONST1, 0xAA);
        (void)iic_write_clk_reg(ADR_REG_LMK_CONST2, 0x02);
        (void)iic_write_clk_reg(ADR_REG_LMK_OPT_REG1, DEF_LMK_OPT_REG1);
        (void)iic_write_clk_reg(ADR_REG_LMK_OPT_REG2, DEF_LMK_OPT_REG2);

        /* PLL1 lock with retry.  The OSCout/CLKin2 shared pin pair on the FMC216 has marginal
         * signal integrity at the CLKin2 receiver: PLL1's first lock attempt after a fresh
         * reset frequently fails to converge even with a clean 100 MHz reference present.
         * Forcing a CLKin re-acquisition (toggling CLKin_SEL_MODE between CLKin1 and CLKin2
         * manual) restarts PLL1's R-counter and gives the loop a fresh shot.  Empirically up
         * to 3 attempts of 500 ms each is enough; the loop usually catches on attempt 2 or 3.
         * At f_PD1 = 80 kHz with PLL1_DLD_CNT = 1024 the per-attempt detect floor is 12.8 ms. */
        lmk_dbg_set_phase("pll1_wait_lock");
        pll1_ok = lmk_pll1_lock_with_retry(4, 500);
        if (pll1_ok) {
            xil_printf("  PLL1 LOCKED (RB_PLL1_LD asserted)\r\n");
        } else {
            xil_printf("  PLL1 NOT LOCKED after 4 retries x 500 ms.\r\n");
            xil_printf("    If J sweep also fails all CLKin: common path is OSCin/VCXO or PLL1, not one CLKin.\r\n");
            xil_printf("    Still verify CPLD bit0 OSC100_EN, scope CLKin2 + OSCin after FMC enables oscillators.\r\n");
            xil_printf("    (Full LMK dump deferred until after pll2_path avoids POR garbage on 0x166..168.)\r\n");
            xil_printf("    >>> Try Distribution Mode (UART 'B') as an alternative� bypasses PLLs entirely.\r\n");
        }

        /* OSCin settling barrier before PLL2 FCAL.  PLL2's VCO band-calibration is a one-shot
         * that latches whichever band matches OSCin at the instant FCAL runs.  After the PLL1
         * re-acquisition above (which briefly switched to CLKin1, pulling OSCin off-frequency
         * during the loop transient before re-locking on CLKin2), OSCin needs the VCXO loop to
         * fully settle back to 491.52 MHz before PLL2 FCAL can pick the right band.  PLL1 loop
         * filter (C2 = 4700 nF, R2 = 10 kΩ at PFD = 80 kHz) gives a natural frequency of only
         * ~2 Hz, so the VCXO mechanical/thermal transients can take 200-300 ms to flatten.
         * Verify PLL1 didn't drop lock during this barrier.  Also clear LD_LOST sticky bits so
         * subsequent loss-of-lock events are observable. */
        usleep(250 * 1000);                                     /* 250 ms VCXO settle */
        {
            int pll1_status = iic_read_clk_reg(ADR_REG_LMK_PLL1_LD_LOST) & 0xFF;
            (void)xil_printf("  Post-settle PLL1 status: 0x182=0x%02X (RB_PLL1_LD=%d, LD_LOST sticky=%d)\r\n",
                             pll1_status, (pll1_status >> 1) & 1, (pll1_status >> 2) & 1);
        }
        (void)iic_write_clk_reg(ADR_REG_LMK_PLL1_LD_LOST, 0x01); /* CLR_PLL1_LD_LOST = 1 */
        (void)iic_write_clk_reg(ADR_REG_LMK_PLL2_LD_LOST, 0x01); /* CLR_PLL2_LD_LOST = 1 */

        /* Program PLL2 tail (0x166..0x174) only after PLL1 has had time to steer OSCin.
         * Writes to 0x168 start PLL2 FCAL — doing that earlier (before PLL1 lock) correlated
         * with runs where RB_PLL1_LD never went high across all CLKin sources. */
        lmk_dbg_set_phase("pll2_path_0x166_0x174");
        for (a = 0x166u; a <= 0x174u; a++)
            (void)iic_write_clk_reg((int)a, lmk04828_reg_data((int)a));

        /* SNAS605 §9.3.6: writing PLL2_N[7:0] (0x168) re-arms VCO frequency calibration with
         * PLL2_FCAL_DIS=0.  Like PLL1, the first FCAL after a transient can latch a wrong
         * band; up to 3 retries lets the loop recalibrate against the now-stable OSCin.
         * Each per-attempt timeout of 500 ms is well above the 6.4 ms DLD_CNT floor at
         * f_PD2 = 160 kHz plus the 5-50 ms FCAL band-search time. */
        lmk_dbg_set_phase("pll2_fcal_and_wait_lock");
        if (!lmk_pll2_lock_with_retry(4, 500)) {
            xil_printf("  PLL2 NOT LOCKED after 4 retries x 500 ms — DACCLK / GT refclk / SYSREF will be wrong.\r\n");
            lmk_dump_pll_state();
        } else {
            xil_printf("  PLL2 LOCKED (RB_PLL2_LD asserted)\r\n");
            if (!pll1_ok) {
                xil_printf("  PLL2 locked but PLL1 did not� unusual; full LMK snapshot:\r\n");
                lmk_dump_pll_state();
            }
        }
    }  /* end of mode branch */

    lmk_dbg_set_phase("regmap_0x182_0x188_sorted");
    na = lmk04828_fill_addrs_from_table(0x182, 0x188, buf, NUM_REGS_LMK04828);
    lmk04828_write_addrs_sorted_unique(buf, na);

    // SNAS605 §9.3.2.1 Table 2 + §9.3.2.1.1 "Setup of SYSREF Example".
    // The 0x002..0x165 phase already wrote 0x143 = 0x91 (SYSREF_DDLY_CLR=1, SYNC_EN=1, SYNC_MODE=01).
    // Datasheet requires SYSREF_DDLY_CLR to be held for ≥15 distribution-clock cycles (~6 ns @ 2.4 GHz);
    // the dozens of intervening I²C writes have already exceeded that. Now release CLR, perform a one-shot
    // SYNC via SPI to align the divider chain (DCLKoutX + SYSREF), then disable further SYNC events so
    // continuous SYSREF cannot re-reset dividers during normal operation.
    lmk_dbg_set_phase("sysref_release_and_sync");
    usleep(10);
    (void)iic_write_clk_reg(ADR_REG_LMK_DDLY_CLR, 0x11);   // SYSREF_DDLY_CLR=0, SYNC_EN=1, SYNC_MODE=01
    usleep(10);
    (void)iic_write_clk_reg(ADR_REG_LMK_DDLY_CLR, 0x31);   // SYNC_POL=1 → arm SYNC pulse
    usleep(10);
    (void)iic_write_clk_reg(ADR_REG_LMK_DDLY_CLR, 0x11);   // SYNC_POL=0 → SPI-driven SYNC event on this falling edge
    usleep(10);
    (void)iic_write_clk_reg(ADR_REG_LMK_SYNC_DIS, 0xFF);   // SNAS605 §9.3.2.1.1 step 3a: lock alignment, ignore stray SYNC/SYSREF resets

    lmk_dbg_set_phase("regmap_spi_lock_0x1FFD_0x1FFF_sorted");
    na = lmk04828_fill_addrs_from_table(0x1FFD, 0x1FFF, buf, NUM_REGS_LMK04828);
    lmk04828_write_addrs_sorted_unique(buf, na);

    lmk_dbg_set_phase("pll1_clkin_select");
    set_lmk_clk_src();

    lmk_dbg_set_phase("spi_lock");
    fmc216_clks_spi_lock();

    s_lmk_dbg_on = 0;
    xil_printf ("LMK04828 SPI write trace OFF (last seq was %u)\r\n", s_lmk_dbg_seq);

    xil_printf ("fmc216_clks_init() done\r\n");
}

//---------------------------------------------------------
// Same as fmc216_boards_init() but with a one-shot PLL1 reference
// override.  Restores the default (CLKin2 on-board) when done so that
// a subsequent 'F' (fmc216_boards_init) reverts to native behavior.
//
// src = 1 : program LMK to use the external 100 MHz on CLKin1 (FMC216
//           front-panel SMA), produce DACCLK = 100 MHz and SYSREF = 3.125 MHz
//           identically to the on-board source.
// src = 0 : CLKin0 (trigger MUX path; not normally a clock source debug only).
// src = 2 : CLKin2 (on-board CCLD-033-50 100 MHz; same as plain 'F').
//---------------------------------------------------------
void fmc216_boards_init_with_clkin_src(int src)
{
    int prev = s_lmk_pll1_clkin;

    if (src != LMK_PLL1_CLKIN_ONBOARD &&
        src != LMK_PLL1_CLKIN_EXTERNAL &&
        src != LMK_PLL1_CLKIN_TRIG) {
        xil_printf("fmc216_boards_init_with_clkin_src: invalid src=%d (use 0/1/2)\r\n", src);
        return;
    }

    xil_printf("fmc216_boards_init_with_clkin_src(%d) -> PLL1 ref will be %s\r\n",
               src, lmk_pll1_clkin_str(src));

    s_lmk_pll1_clkin = src;
    fmc216_boards_init();
    s_lmk_pll1_clkin = prev;
}

//---------------------------------------------------------
// Init FMCs in LMK04828 Distribution Mode (TI SNAS605 §9.4.5) using the external
// 200 MHz reference on CLKin1/Fin (FMC216 front-panel SMA).  Both PLLs are
// powered down. No PLL lock waits.  Outputs:
//     DCLKout0/2/4/6/8/12 = 200 MHz  (DCLKoutX_MUX = 2 Bypass)
//     DCLKout10           = 100 MHz  (DIV=2, FPGA GT refclk)
//     SDCLKout3           = 6.25 MHz (SYSREF_DIV = 32)
//
// Use this when the on-board CCLD-033-50 / VCXO / PLL1 path is unavailable
// (failing to lock, oscillator gating broken, etc.), or when the application
// needs a phase-deterministic relationship to an external master clock.
//
// Restores s_lmk_mode and s_lmk_pll1_clkin defaults when done so that a
// subsequent 'F' or 'X' invocation reverts to the dual-loop configuration.
//---------------------------------------------------------
void fmc216_boards_init_distribution_extref(void)
{
    int prev_mode = s_lmk_mode;
    int prev_src  = s_lmk_pll1_clkin;

    xil_printf("fmc216_boards_init_distribution_extref(): Distribution Mode, Fin = CLKin1 SMA, 200 MHz\r\n");

    s_lmk_mode       = LMK_MODE_DISTRIBUTION;
    s_lmk_pll1_clkin = LMK_PLL1_CLKIN_EXTERNAL;  /* selects 0x147[6:4] for the manual mux */
    fmc216_boards_init();
    s_lmk_mode       = prev_mode;
    s_lmk_pll1_clkin = prev_src;
}

//---------------------------------------------------------
// Read default values from all FMC216 Clock chip registers
// and compare with expected value
//---------------------------------------------------------
void test_regs_default_clk()
{
    int nReg    = 0;
    int nRdata  = 0xCC;
    int nAddr   = 0xFF;

    (void)xil_printf("test_regs_default_clk()\r\n");

    // Compare register values with defaults
    for (nReg = 0; nReg < NUM_REGS_LMK04828 ; nReg++)
    {
        nAddr  = arr_reg_addr_clk[nReg];
        nRdata = iic_read_clk_reg(nAddr);

        (void)xil_printf("PLL[0x%03X] :  0x%02X", nAddr, nRdata);
        if (nRdata == arr_reg_default_clk[nReg])
            (void)xil_printf(" PASS\r\n");
        else
            (void)xil_printf(" FAIL ****\r\n");
    }
}
