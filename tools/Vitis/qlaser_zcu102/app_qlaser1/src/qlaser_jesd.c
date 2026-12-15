//----------------------------------------------------------------------
// qlaser_jesd.c
// Xilinx JESD204C IP (8b10b TX) configuration, PHY reset and link status
// Split out of app_qlaser1.c (v1.0.o). Function bodies unchanged.
//----------------------------------------------------------------------

#include "qlaser_common.h"
#include "qlaser_iic.h"
#include "qlaser_logic.h"
#include "qlaser_jesd.h"
#include "lmk04828.h"
#include "dac39j84.h"
#include "fmc216_board.h"



//---------------------------------------------------------
//
//---------------------------------------------------------
void set_jesd_ip_subclass(int nFMC, int nSubClass)
{
    xil_printf ("    set_jesd_ip_subclass(%d, %d) done\r\n", nFMC, nSubClass);

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_SUB_CLASS);
    xil_printf ("    nAddr = 0x%08X\r\n", nAddr);
    Xil_Out32(nAddr, nSubClass);
}

//---------------------------------------------------------
// CTRL_8B10B_CFG
// FMC216 JESD204B link parameters aligned with DAC39J84 (SLASE48A Table 11) and the LMK
// Distribution 'B' plan: DACCLK=200 MHz, SYSREF=6.25 MHz. FMC216 wires 2 lanes per DAC
// (4 independent L=2 links across the 8 GT lanes). DAC runs interp=2x, so f_DATA=100 MSPS:
//   per link: L=2, M=4, F=4, S=1, K=16 => LMFC = 100M/(S*K) = 6.25 MHz = SYSREF; 4.0 Gbps/lane.
// F/K are per-link scalars (same for all 4 links). These fields are encoded as (value-1).
//---------------------------------------------------------
void set_jesd_ip_8B10B_cfg(int nFMC)
{
    int ILA_Multiframes         = 4;   // 4 ILA multiframes (register value = ILA_Multiframes-1 = 3)
    int En_LinkErrCnts          = 1;   // Enable link error counters
    int Err_Rpt_Sync            = 0;   // Report errors via SYNC~ (not used in TX-only)
    int En_ILA                  = 1;   // Enable ILA sequence (required for JESD204B link establishment)
    int En_Scrambling           = 0;   // No scrambling (DAC39J84 default)
    int Frames_Per_MultiFrame   = 16;  // K=16 (register value = K-1 = 15); LMFC=100M/16=6.25 MHz = SYSREF
    int Octets_Per_Frame        = 4;   // F=4 (register value = F-1 = 3); L=2,M=4,S=1,N'=16 => F = M*S*N'/8/L = 4

    int nWdata = (
            (((ILA_Multiframes-1)       & 0xFF) << 24)
        +   ((En_LinkErrCnts            & 0x01) << 19)
        +   ((Err_Rpt_Sync              & 0x01) << 18)
        +   ((En_ILA                    & 0x01) << 17)
        +   ((En_Scrambling             & 0x01) << 16)
        +   (((Frames_Per_MultiFrame-1) & 0x1F) <<  8)
        +   (((Octets_Per_Frame-1)      & 0xFF)      )
    );

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_8B10B_CFG);
    Xil_Out32(nAddr, nWdata);
}

//---------------------------------------------------------
// REG_JESD_CTRL_LANE_ENA
//---------------------------------------------------------
void set_jesd_ip_lane_en     (int nFMC, int nEnables)
{
    int nWdata = nEnables;
    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_LANE_ENA);
 
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TEST_MODE`
//----------------------------------------------------------------
// Test mode. Only bits 2:0 are used in TX 8B10B mode
//----------------------------------------------------------------
// Test mode select (8B10B mode):
// 000 = Normal operation
// 001 = Transmit receive /K28.5/ indefinitely
// 010 = Synchronize as normal then transmit/receive repeated ILA sequences.
// 101 = Transmit Modified Random Pattern RPAT (TX only)
// 111 = Transmit Scrambled Jitter Pattern JSPAT (TX only)
//---------------------------------------------------------
void set_jesd_ip_test_mode   (int nFMC)  
{
    int nWdata =  0x0;  // Normal operation
    int nAddr  =  ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TEST_MODE;

    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_SYSREF
// #define     REG_JESD_CTRL_SYSREF  0x050    //    RW      RW      RW      RW
//
// LMK SYSREF is fanned out on FMC216 to DAC39J84 and to the FPGA (p_fmc0_tx_sysref_*).
// Non-zero tolerance (core_clk cycles) absorbs small trace skew so FPGA LMFC stays
// coherent with the same SYSREF epoch as the DACs (subclass 1, same LMK source).
//---------------------------------------------------------
void set_jesd_ip_sysref      (int nFMC)  
{
    int nSysrefDly      = 0;
    int nSysrefToler    = 3;
    int nSysrefReqd     = 1;
    int nSysrefAlways   = 0;

    int nWdata = (  ((nSysrefDly    & 0xF) << 16)
    		      + ((nSysrefToler  & 0x7) <<  8)
                  + ((nSysrefReqd   & 0x1) <<  1)
                  + ((nSysrefAlways & 0x1)      )
    );
    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_SYSREF);

    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_IRQ 
// #define     REG_JESD_CTRL_IRQ           0x064    //    RW      RW      RW      RW
//---------------------------------------------------------
void set_jesd_ip_ctrl_irq (int nFMC)  
{
    int nWdata = 0x00000000;

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_IRQ);
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_CFG0   0x070    //    N/A     N/A     RW      N/A
//      [11:8]  Bank ID   
//      [ 7:0]  Device ID  
//---------------------------------------------------------
void set_jesd_ip_tx_ila_cfg0 (int nFMC)  
{
    int nBankID     = 0;
    int nDeviceID   = 0;
    int nWdata      = ( (nBankID & 0xF) << 8) + (nDeviceID & 0xFF);

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TX_ILA_CFG0);
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_CFG1 
// #define     REG_JESD_CTRL_TX_ILA_CFG1   0x074    // 
// 31:26 –   Reserved
// 25:24 0x0 CS (Control bits per Sample). Binary value.
// 23:21 –   Reserved
// 20:16 0x0 N' (Totals bits per Sample). Binary value minus 1.  [5-bit field]
// 15:13 –   Reserved
// 12:8 0x0  N (Converter Resolution). Binary value minus 1.     [5-bit field]
//  7:0 0x0  M (Converters per Device). Binary value minus 1.
//
// FMC216 default JESD204B parameters (UM s3.7.6):
//   M=4  converters per device (4 DAC channels per DAC39J84)
//   N=16 converter resolution (16-bit DAC)
//   N'=16 total bits per sample
//   CS=0 no control bits
//---------------------------------------------------------
void set_jesd_ip_tx_ila_cfg1 (int nFMC)  
{
    int nCSbitsPerSample        =  0;  // CS=0
    int nTotalBitsPerSample     = 16;  // N'=16 (register = N'-1 = 15)
    int nConverterResolution    = 16;  // N=16  (register = N-1  = 15)
    int nConvertersPerDevice    =  4;  // M=4   (register = M-1  = 3)

    int nWdata      = ( ((nCSbitsPerSample         & 0x03) << 24)
                    +   (((nTotalBitsPerSample-1)  & 0x1F) << 16)  // 5-bit field [20:16]
                    +   (((nConverterResolution-1) & 0x1F) <<  8)  // 5-bit field [12:8]
                    +   (((nConvertersPerDevice-1) & 0xFF)      )
    );
    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TX_ILA_CFG1);

    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_CFG2
// #define     REG_JESD_CTRL_TX_ILA_CFG2   0x078    //
// 28:24 0x0 CF (Control Words per Frame). Binary value.
// 16      0 HD (High Density format)
// 12:8  0x0  S (Samples per Converter per Frame). Binary value minus 1.
//
// FMC216 default JESD204B parameters (UM s3.7.6):
//   S=1 sample per converter per frame (register = S-1 = 0)
//   CF=0, HD=0
//---------------------------------------------------------
void set_jesd_ip_tx_ila_cfg2 (int nFMC)  
{
    int nCF     = 0;  // CF=0 control words per frame
    int nHD     = 0;  // HD=0 normal (not high density) format
    int nS      = 1;  // S=1  samples per converter per frame (register = S-1 = 0)

    int nWdata  = ( ((nCF    & 0x1F) << 24)
                +   ((nHD    & 0x01) << 16)
                +   (((nS-1) & 0x1F) <<  8)
    );

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TX_ILA_CFG2);
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_CFG3
// #define     REG_JESD_CTRL_TX_ILA_CFG3   0x07C    //  
//
// ADJDIR, PHADJ and ADJCNT are only valid for Subclass 2
//---------------------------------------------------------
void set_jesd_ip_tx_ila_cfg3 (int nFMC)  
{
    int nAdjDir = 0;
    int nPhAdj  = 0;
    int nAdjCnt = 0;
    int nWdata  = ( ((nAdjDir & 0x01) << 16)
                +   ((nPhAdj  & 0x0F) <<  4)
                +   ((nAdjCnt & 0x0F)      )
    );

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TX_ILA_CFG3);
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_CFG4 
// #define     REG_JESD_CTRL_TX_ILA_CFG4   0x080    //
// RES1 and RES2 reserved. Must be zero.
//---------------------------------------------------------
void set_jesd_ip_tx_ila_cfg4 (int nFMC)  
{
    int nRES2   = 0;
    int nRES1   = 0;
    int nWdata  = ( ((nRES2 & 0xFF) << 8)
                +   ((nRES1 & 0xFF)     )
    );

    int nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + REG_JESD_CTRL_TX_ILA_CFG4);
    Xil_Out32(nAddr, nWdata);
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_ILA_LID 
// Per-lane register. Programs:
//   [20:16] L: total lanes per LINK, encoded as L-1. FMC216 = 2 lanes/DAC => L=2.
//   [ 4: 0] Lane ID: this lane's ID within its link (0..L-1, i.e. 0 or 1).
//
// Lane ID follows the FMC216 physical routing (UM061 p.44), where a DAC's two lanes are
// four apart rather than adjacent:
//     GT lane 0..3 = DAC0..DAC3 LANE0 -> lane ID 0
//     GT lane 4..7 = DAC0..DAC3 LANE1 -> lane ID 1
// so lane ID = nLane / 4.  The DAC expects exactly this (config70 lid0=0, lid1=1 with
// lane_ena=0x03).  This must stay consistent with the g_jesd_tp_fmc0/g_jesd_tp_fmc1
// generate blocks in the top level and with the transceiver assignment in the block design.
//---------------------------------------------------------
void set_jesd_ip_tx_ila_lid  (int nFMC)   
{
    int nLanesPerLink   = 2;  // L=2 per link (matches DAC config76 l_m1=1)
    int nLaneId         = 0;
    int nAddr           = 0;
    int nWdata          = 0;

    // Write the LID register for all 8 physical lanes (2 per link x 4 links).
    for (int nLane = 0 ; nLane < 8 ; nLane++)
    {
        nLaneId = nLane / 4;   // 0 for the DACs' LANE0 group, 1 for the LANE1 group

        nAddr   = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + (nLane * ADR_LANE_STEP) + REG_JESD_CTRL_TX_ILA_LID);

        nWdata  = ( (((nLanesPerLink-1) & 0x1F) << 16)  // L-1 = 1
                  + (( nLaneId          & 0x1F)      )   // lane ID 0/1 within link
        );

        Xil_Out32(nAddr, nWdata);
    }
}


//---------------------------------------------------------
// REG_JESD_CTRL_TX_GT 
//   4  0   TXINHIBIT   Set High to inhibit transmission of TX data
//   3  0   TXELECIDLE  Set High to force idle signal on transmitter output
// 2:1  0x0 TXPD        TX power down
//   0  0   TXPOLARITY  Set High to invert the polarity of the outgoing TX data
//---------------------------------------------------------
void set_jesd_ip_tx_gt       (int nFMC)  
{
    int nTxInhibit      = 0;
    int nTxElecIdle     = 0;
    int nTxPowerDown    = 0;    // Versal only?
    int nTxPolarity     = 0;

    int nAddr           = 0;
    int nWdata = (  ((nTxInhibit   & 0x1) << 4)
                  + ((nTxElecIdle  & 0x1) << 3)
                  + ((nTxPowerDown & 0x3) << 1)
                  + ((nTxPolarity  & 0x1)     )
    );

    for (int nLane = 0 ; nLane < 8 ; nLane++)   /* all 8 GT lanes active (2 per DAC link) */
    {
        nAddr = (ADR_BASE_JESD + (nFMC * ADR_FMC_STEP) + (nLane * ADR_LANE_STEP) + REG_JESD_CTRL_TX_GT);
        Xil_Out32(nAddr, nWdata);
    }
}



//---------------------------------------------------------
// Program Xilinx JESD IP block for Abaco FMC216 links.
// FMC216 + LMK Distribution 'B': DACCLK=200 MHz, interp=2x => f_DATA=100 MSPS,
// LMFC = f_DATA/(S*K) = 100M/(1*16) = 6.25 MHz = SYSREF; GT refclk = 100 MHz on
// p_fmc*_tx_refclk_* (DCLKout10 = Fin/2). Per-link JESD params (L=2, M=4, F=4, S=1,
// K=16, N=16, N'=16, HD=0, subclass 1, scrambling off) must stay aligned with the DAC regs.
// IMPORTANT: the GT line rate (4.0 Gbps) and the 4-link x 2-lane grouping are set in the
// Vivado block-design JESD204 IP, not here — regenerate the IP to match.
//---------------------------------------------------------
void xil_jesd_ip_init(int nFMC)
{
    xil_printf ("xil_jesd_ip_init(nFMC = %d)\r\n", nFMC);

    set_jesd_ip_subclass    (nFMC, SUBCLASS1);
    xil_printf ("    set_jesd_ip_subclass(%d, %d) done\r\n", nFMC,SUBCLASS1);
    set_jesd_ip_8B10B_cfg   (nFMC);
    xil_printf ("    set_jesd_ip_8B10B_cfg(%d) done\r\n", nFMC);
    set_jesd_ip_lane_en     (nFMC, 0xFF);   // All 8 GT lanes active (2 lanes x 4 DAC links)
    set_jesd_ip_test_mode   (nFMC);         // Normal
    xil_printf ("    set_jesd_ip_test_mode(%d) done\r\n", nFMC);
    set_jesd_ip_sysref      (nFMC);         // 
    xil_printf ("    set_jesd_ip_sysref(%d) done\r\n", nFMC);

    set_jesd_ip_tx_ila_cfg0 (nFMC);         // 
    xil_printf ("    set_jesd_ip_tx_ila_cfg0(%d) done\r\n", nFMC);
    set_jesd_ip_tx_ila_cfg1 (nFMC);         // 
    xil_printf ("    set_jesd_ip_tx_ila_cfg1(%d) done\r\n", nFMC);
    set_jesd_ip_tx_ila_cfg2 (nFMC);         // 
    xil_printf ("    set_jesd_ip_tx_ila_cfg2(%d) done\r\n", nFMC);
    set_jesd_ip_tx_ila_cfg3 (nFMC);         // 
    xil_printf ("    set_jesd_ip_tx_ila_cfg3(%d) done\r\n", nFMC);
    set_jesd_ip_tx_ila_cfg4 (nFMC);         // 
    xil_printf ("    set_jesd_ip_tx_ila_cfg4(%d) done\r\n", nFMC);
    set_jesd_ip_tx_ila_lid  (nFMC);         // 8 GT lanes; LID = nLane/4 (0 or 1)
    xil_printf ("    set_jesd_ip_tx_ila_lid(%d) done\r\n", nFMC);
    set_jesd_ip_tx_gt       (nFMC);         // all 8 GT lanes
    xil_printf ("    set_jesd_ip_tx_gt(%d) done\r\n", nFMC);
    xil_printf ("xil_jesd_ip_init(nFMC = %d) done\r\n", nFMC);
}


//---------------------------------------------------------
// Report the JESD204B TX link state.
//
// STAT_STATUS (0x060) in 8B10B TX mode:
//   bit  1  sysr_cap   SYSREF edge captured — must be 1 for subclass 1
//   bit  2  sysr_err   SYSREF arrived at the wrong LMFC phase
//   bit 12  sync       SYNC~ from the DACs (1 = DACs are happy, link up)
//
// The pulse block sees the same SYNC~ lines: REG_STATUS bit 4 is set while any
// enabled channel is out of sync, and REG_STATUS_JESD gives it per channel.
//---------------------------------------------------------
void jesd_link_status(int nFMC)
{
    int nStatus = Xil_In32(ADR_JESD(nFMC, REG_JESD_STAT_STATUS));
    int nGStat  = Xil_In32(ADR_PULSE_REG_GSTATUS);
    int nChStat = Xil_In32(ADR_PULSE_REG_CHSTATUS);

    xil_printf ("JESD FMC%d STAT_STATUS = 0x%08X : sysref_captured=%d sysref_err=%d sync=%d\r\n",
                nFMC, nStatus,
                (nStatus >> 1) & 1, (nStatus >> 2) & 1, (nStatus >> 12) & 1);

    xil_printf ("  pulse block: busy=%d jesd_error=%d  per-channel not-synced mask = 0x%08X\r\n",
                nGStat & 1, (nGStat >> 4) & 1, nChStat);

    for (int nLane = 0 ; nLane < 8 ; nLane++)
        xil_printf ("  lane %d: ILA_LID = 0x%08X\r\n", nLane,
                    Xil_In32(ADR_JESD_LANE(nFMC, nLane, REG_JESD_CTRL_TX_ILA_LID)));
}

/* ps_gpout(4) -> fmc0_tx_core_reset and fmc1_tx_core_reset (qlaser_top_zcu102_fmc0_clkdebug) */
void jesd_tx_phy_reset_pulse(void)
{
    (void)xil_printf ("jesd: PS GPIO bit4 JESD TX PHY core_reset pulse (FMC0+FMC1)\r\n");
    ps_gpio_bit_set(BIT_GPIO_FMC0_TX_CORE_RESET);
    usleep(2000);
    ps_gpio_bit_clr(BIT_GPIO_FMC0_TX_CORE_RESET);
}

//---------------------------------------------------------
// Wait for the JESD204 PHY tx_reset_done bits (PS GPIO inputs).
// Returns 0 when every bit in wait_mask is set, -1 on timeout.
// While tx_reset_done is low the JESD204C core is held in reset
// (PG242, UltraScale+), so its config registers must not be written.
//---------------------------------------------------------
int jesd_tx_wait_reset_done(unsigned wait_mask, int max_ms)
{
    int k, loops = (max_ms + 1) / 2;

    for (k = 0; k < loops; k++) {
        unsigned g = (unsigned)Xil_In32(ADR_GPIO_IN);
        if ((g & wait_mask) == wait_mask)
            break;
        usleep(2000);
    }
    if (k >= loops) {
        (void)xil_printf ("jesd: timeout waiting tx_reset_done mask=0x%08X (GPI=0x%08X)\r\n",
            wait_mask, (unsigned)Xil_In32(ADR_GPIO_IN));
        return -1;
    }
    (void)xil_printf ("jesd: tx_reset_done OK (mask=0x%08X)\r\n", wait_mask);
    return 0;
}
