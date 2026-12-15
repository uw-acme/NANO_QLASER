//----------------------------------------------------------------------
// qlaser_logic.c
// FPGA logic: PS GPIO, pulse generator channels, JESD AXIS switch, register dump
// Split out of app_qlaser1.c (v1.0.o). Function bodies unchanged.
//----------------------------------------------------------------------

#include "qlaser_common.h"
#include "qlaser_iic.h"
#include "qlaser_logic.h"
#include "qlaser_jesd.h"
#include "lmk04828.h"
#include "dac39j84.h"
#include "fmc216_board.h"

int     g_nStateGpioOut         = 0;  // Global var since the GPIO output regs cannot be read


//----------------------------------------------------------------
// Set a bit in a 32-bit value.
//----------------------------------------------------------------
int set_bit(int nData, u8 nBit)
{
    int nResult = 0;

    nResult = nData | (0x1 << nBit);
    return(nResult);
}

//----------------------------------------------------------------
// Clear a bit in a 32-bit value.
//----------------------------------------------------------------
int clr_bit(int nData, u8 nBit)
{
    int nResult = 0;

    nResult = nData & ~(0x1 << nBit);
    return(nResult);
}

//----------------------------------------------------------------
// Set a bit in the PS GPIO output.
//----------------------------------------------------------------
void ps_gpio_bit_set(int nBit)
{
	g_nStateGpioOut  = set_bit(g_nStateGpioOut, nBit);
	Xil_Out32(ADR_GPIO_OUT, g_nStateGpioOut);
}

//----------------------------------------------------------------
// Set a bit in the PS GPIO output.
//----------------------------------------------------------------
void ps_gpio_bit_clr(int nBit)
{
	g_nStateGpioOut  = clr_bit(g_nStateGpioOut, nBit);
	Xil_Out32(ADR_GPIO_OUT, g_nStateGpioOut);
}

//----------------------------------------------------------------
// Toggle a bit in a 32-bit value.
//----------------------------------------------------------------
int toggle_bit(int nData, u8 nBit)
{
    int nResult = 0;
    int nState  = get_bit(nData, nBit);

    if (nState == 0)
        nResult = nData | (0x1 << nBit);        // Set
    else
        nResult = nData & ~(0x1 << nBit);       // Clear

    return(nResult);
}

//----------------------------------------------------------------
// Return the value of a bit.
//----------------------------------------------------------------
u8 get_bit(int nData, u8 nBit)
{
    u8  nResult = 0;
    nResult = (u8)(nData >> nBit) & 0x1;
    return nResult;
}

//----------------------------------------------------------------
// Toggle a GPIO bit
//----------------------------------------------------------------
void gpo_toggle(int nBit, int nAddr)
{
    int nRdata =  0;
    nRdata = Xil_In32(nAddr);
    nRdata = toggle_bit(nRdata, nBit);
    Xil_Out32(nAddr, nRdata);
}

//----------------------------------------------------------------
// Set a GPIO bit
//----------------------------------------------------------------
void gpo_set(int nBit, int nAddr)
{
    int nRdata =  Xil_In32(nAddr);

    nRdata =  nRdata | (0x1 << nBit);
    Xil_Out32(nAddr, nRdata);
}

//----------------------------------------------------------------
// Clear a GPIO bit
//----------------------------------------------------------------
void gpo_clr(int nBit, int nAddr)
{
    int nRdata =  Xil_In32(nAddr);
    nRdata = nRdata & ~(0x1 << nBit);       // Clear
    Xil_Out32(nAddr, nRdata);
}


//----------------------------------------------------------------
// Print a set of registers
//----------------------------------------------------------------
void print_regs(int nValue) // 0=jesd0, 1=jesd1, 2=pulse gen and misc, 3 = Ramps, 4= JESD switch
{
    int nRdata=0;
    int nChannel = 0;

    if (nValue == 2) 
    {
        (void)xil_printf ("Pulse generator registers\r\n");
        (void)xil_printf ("ADR_PULSE_REG_SEQ_LEN              = %08X\r\n", Xil_In32(ADR_PULSE_REG_SEQ_LEN));
        (void)xil_printf ("ADR_PULSE_REG_CHSEL                = %08X\r\n", Xil_In32(ADR_PULSE_REG_CHSEL  ));
        (void)xil_printf ("ADR_PULSE_REG_GSTATUS              = %08X\r\n", Xil_In32(ADR_PULSE_REG_GSTATUS));
        (void)xil_printf ("ADR_PULSE_REG_CHSTATUS             = %08X\r\n", Xil_In32(ADR_PULSE_REG_CHSTATUS));
        (void)xil_printf ("ADR_PULSE_REG_TIMER                = %08X\r\n", Xil_In32(ADR_PULSE_REG_TIMER  ));
        (void)xil_printf("\r\n");


        (void)xil_printf ("Misc registers\r\n");
        (void)xil_printf ("ADR_MISC_VERSION                   = %08X\r\n", Xil_In32(ADR_MISC_VERSION     ));
        (void)xil_printf ("ADR_MISC_LEDS                      = %08X\r\n", Xil_In32(ADR_MISC_LEDS        ));
        (void)xil_printf ("ADR_MISC_LEDS_EN                   = %08X\r\n", Xil_In32(ADR_MISC_LEDS_EN     ));
        (void)xil_printf ("ADR_MISC_DEBUG_CTRL                = %08X\r\n", Xil_In32(ADR_MISC_DEBUG_CTRL  ));
        (void)xil_printf ("ADR_MISC_TRIGGER                   = %08X\r\n", Xil_In32(ADR_MISC_TRIGGER     ));
        (void)xil_printf("\r\n");
    }
    else if (nValue == 3) 
    {

        (void)xil_printf ("ADR_PULSE_REG_CHSEL                = %08X\r\n", Xil_In32(ADR_PULSE_REG_CHSEL  ));
        nRdata = Xil_In32(ADR_PULSE_REG_CHSEL);
        for (nChannel=0 ; nChannel < 32 ; nChannel++)
        {
            Xil_Out32(ADR_PULSE_REG_CHSEL, (0x1 << nChannel)); // Set channel select reg

        	(void)xil_printf ("ADR_PULSE_RAMP_RATE                = %08X\r\n", Xil_In32(ADR_PULSE_RAMP_RATE  ));
        	//(void)xil_printf ("ADR_PULSE_RAMP_1234                = %08X\r\n", Xil_In32(ADR_PULSE_RAMP_1234  ));
        	//(void)xil_printf ("ADR_PULSE_RAMP_UNDEF               = %08X\r\n", Xil_In32(ADR_PULSE_RAMP_UNDEF ));
        }
        // Restore CHSEL
        Xil_Out32(ADR_PULSE_REG_CHSEL, nRdata);
        (void)xil_printf("\r\n");
    }
    else if (nValue == 4)
    {
        (void)xil_printf ("Switch registers (%d)\r\n", nValue);
        (void)xil_printf ("ADR_SW_MUX7_0               = %08X\r\n", Xil_In32(ADR_SW_MUX7_0  ));
        (void)xil_printf ("ADR_SW_MUX15_8              = %08X\r\n", Xil_In32(ADR_SW_MUX15_8 ));
        (void)xil_printf ("ADR_SW_MUX23_16             = %08X\r\n", Xil_In32(ADR_SW_MUX23_16));
        (void)xil_printf ("ADR_SW_MUX31_24             = %08X\r\n", Xil_In32(ADR_SW_MUX31_24));
        (void)xil_printf ("ADR_SW_INV                  = %08X\r\n", Xil_In32(ADR_SW_INV     ));
        (void)xil_printf ("ADR_SW_ZERO                 = %08X\r\n", Xil_In32(ADR_SW_ZERO    ));
        (void)xil_printf("\r\n");
    }
    else if (nValue == 0) 
    {
        (void)xil_printf ("Xilinx JESD_0 block (%d)\r\n", nValue);
        (void)xil_printf ("ADR_JESD_FMC0_JESD_IP_VERSION                = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_IP_VERSION) ));

        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_IP_CONFIG));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_IP_CONFIG                 = %08X\r\n", nRdata);
        (void)xil_printf ("                      18   FEC=1              = %d\r\n", (nRdata & 0x40000)>>18);
        (void)xil_printf ("                      17   64B66B=1/8B10B=0   = %d\r\n", (nRdata & 0x20000)>>17);
        (void)xil_printf ("                      16   TX=1/RX=0             = %d\r\n", (nRdata & 0x10000)>>16);
        (void)xil_printf ("                    [3:0]  LANES                 = %d\r\n", (nRdata & 0xF));

        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_RESET));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_RESET                 = %08X\r\n", nRdata);
        (void)xil_printf ("                       7   GTs are still reset= %d\r\n", (nRdata & 0x80)>>7);
        (void)xil_printf ("                       5   tx/rx_reset        = %d\r\n", (nRdata & 0x20)>>5);
        (void)xil_printf ("                       4   tx/rx_core_reset   = %d\r\n", (nRdata & 0x10)>>4);
        (void)xil_printf ("                       0   RESET             = %d\r\n", (nRdata & 0x1));

        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_SYNC          = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_SYNC     ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_SUB_CLASS        = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_SUB_CLASS   ) ));

        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_8B10B_CFG));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_8B10B_CFG        = %08X\r\n", nRdata);
        (void)xil_printf ("                   [31:24] ILA multiframes    = %d\r\n",((nRdata & 0xFF000000)>>24)+1);
        (void)xil_printf ("                   [21:20] Reserved 00        = %d\r\n", (nRdata & 0x00300000)>>20);
        (void)xil_printf ("                      19   Enable LinkErrCnts = %d\r\n", (nRdata & 0x00080000)>>19);
        (void)xil_printf ("                      18   Err rpt using SYNC = %d\r\n", (nRdata & 0x00040000)>>18);
        (void)xil_printf ("                      17   Enable ILA Support = %d\r\n", (nRdata & 0x00020000)>>17);
        (void)xil_printf ("                      16   Enable Scrambling  = %d\r\n", (nRdata & 0x00010000)>>16);
        (void)xil_printf ("                   [12:8]  Frames per Multifr (K) = %d\r\n",((nRdata & 0x00001F00)>> 8)+1);
        (void)xil_printf ("                   [ 7:0]  Octets per Frame   = %d\r\n", (nRdata & 0x000000FF)+1  );

        // Enable all lanes
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_LANE_ENA (0xFF)  = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_LANE_ENA    ) ));

        //----------------------------------------------------------------
        // Test mode. Only bits 2:0 are used in TX 8B10B mode
        //----------------------------------------------------------------
        // Test mode select (8B10B mode):
        // 000 = Normal operation
        // 001 = Transmit receive /K28.5/ indefinitely2
        // 010 = Synchronize as normal then transmit/receive repeated ILA sequences.2
        // 101 = Transmit Modified Random Pattern RPAT (TX only)1
        // 111 = Transmit Scrambled Jitter Pattern JSPAT (TX only)1
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TEST_MODE        = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TEST_MODE   ) ));


        //----------------------------------------------------------------
        // 23:16 0x0 (For 64b66b cores only) SYSREF Delay: Add additional delay to SYSREF alignment LEMC. 
        // 0xFF = 255 core_clk cycles delay  ....  0x00 = 0 core_clk cycles delay
        // This register field is used to retard the phase of the LEMC.
        //----------------------------------------------------------------
        // 19:16 0x0 SYSREF Delay:  Add additional delay to SYSREF alignment of LMFC.
        // 1111 = 15 core_clk cycles delay  ....  0000 = 0 core_clk cycles delay
        // This register is used to retard the phase of the LMFC.
        //----------------------------------------------------------------
        // 10:8 0x0 SYSREF Tolerance:
        // Specify a tolerance value in core_clk cycles for SYSREF detection when in
        // SYSREF Always mode. If a SYSREF event is detected within +/- tolerance
        // core_clk cycles from its expected position, no error signal will be issued.
        //----------------------------------------------------------------
        // bit-1 SYSREF Required on Re-Sync. Default 0
        // 1 = Following a Link Re-Sync event, a SYSREF event is required to re-align
        // the local LMFC/LEMC before the link will operate.
        // 0 = No SYSREF is required to restart a link after a Re-sync event.
        //----------------------------------------------------------------
        // bit-0 SYSREF Always. Default 0
        // 1 = The core will align the LMFC/LEMC counter on all SYSREF events.
        // 0 = The core will only align the LMFC/LEMC counter on the first SYSREF
        // event following a reset, all subsequent SYSREF events will be ignored.
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_SYSREF           = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_SYSREF      ) ));
        (void)xil_printf ("                  [19:16]  Sysref dly        = 0x%02X\r\n", (nRdata & 0x000F0000) >> 16);
        (void)xil_printf ("                  [10: 8]  Sysref toler.     = 0x%01X\r\n", (nRdata & 0x00000700) >>  8);
        (void)xil_printf ("                      [1]  Sysref reqd       = %d\r\n",     (nRdata & 0x00000002) >>  1);
        (void)xil_printf ("                      [0]  Sysref always     = %d\r\n",     (nRdata & 0x00000001)      );

        (void)xil_printf ("ADR_JESD_FMC0_JESD_STAT_STATUS           = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_STAT_STATUS      ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_IRQ              = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_IRQ         ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_STAT_IRQ              = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_STAT_IRQ         ) ));


        //----------------------------------------------------------------
        // Config0
        //----------------------------------------------------------------
        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_ILA_CFG0));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_CFG0      = %08X\r\n", nRdata);
        (void)xil_printf ("                   [11:8]  Bank ID           = 0x%01X\r\n", (nRdata & 0x00000F00) >>  8);
        (void)xil_printf ("                   [ 7:0]  Device ID         = 0x%02X\r\n", (nRdata & 0x000000FF)      );

        //----------------------------------------------------------------
        // Config1
        //----------------------------------------------------------------
        // 31:26 –   Reserved
        // 25:24 0x0 CS (Control bits per Sample). Binary value.
        // 23:21 –   Reserved
        // 20:16 0x0 N' (Totals bits per Sample). Binary value minus 1.
        // 15:13 –   Reserved
        // 12:8 0x0  N (Converter Resolution). Binary value minus 1.
        //  7:0 0x0  M (Converters per Device). Binary value minus 1.
        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_ILA_CFG1));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_CFG1      = %08X\r\n", nRdata);
        (void)xil_printf ("                   [25:24]  CS Bits/sample     = %d\r\n", ((nRdata & 0x03000000)>>24)    );
        (void)xil_printf ("                   [20:16]  Bits/sample N'     = %d\r\n", ((nRdata & 0x001F0000)>>16)+1  );
        (void)xil_printf ("                   [12: 8]  Conv resolution    = %d\r\n", ((nRdata & 0x0001FF00)>> 8)+1  );
        (void)xil_printf ("                   [ 7: 0]  Conv per dev (M)   = %d\r\n", ((nRdata & 0x000000FF)    )+1  );

        //----------------------------------------------------------------
        // Config2
        //----------------------------------------------------------------
        // 28:24 0x0 CF (Control Words per Frame). Binary value.
        // 16      0 HD (High Density format)
        // 12:8  0x0  S (Samples per Converter per Frame). Binary value minus 1.
        nRdata = Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_ILA_CFG2));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_CFG2      = %08X\r\n", nRdata);
        (void)xil_printf ("                   [28:24] Ctrl Words/Frame  (S) = %d\r\n", ((nRdata & 0x1F000000)>>24)    );
        (void)xil_printf ("                       16  HD format             = %d\r\n", ((nRdata & 0x00010000)>>16)    );
        (void)xil_printf ("                   [12: 8] Sample/Conv/Frame (S) = %d\r\n", ((nRdata & 0x00001F00)>> 8)+1  );

        //----------------------------------------------------------------
        // Config3
        // Only used in Subclass 2
        //----------------------------------------------------------------
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_CFG3      = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_ILA_CFG3 ) ));

        //----------------------------------------------------------------
        // Config4
        // RES2, RES1 are always zero
        //----------------------------------------------------------------
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_CFG4      = %08X\r\n", Xil_In32(ADR_JESD(FMC0, REG_JESD_CTRL_TX_ILA_CFG4 ) ));
        (void)xil_printf("\r\n");

        //----------------------------------------------------------------
        // REG_JESD_CTRL_TX_ILA_LID (per lane)
        //----------------------------------------------------------------
        // 31:21 – Reserved
        // 20:16 L Number of lanes per link (binary value minus 1). The default value for all lanes is L (total number of lanes minus 1).
        // These values should be programmed when:
        // • Not all lanes in the generated IP core are enabled.
        // • A single TX core is used to drive multiple DAC devices.
        // • Multiple TX cores are combined to create links with more than eight lanes.
        // 15:5 – Reserved
        // 4:0 N ID of lane N. Value can be anywhere between 0 and 31. The default value N is set to the lane number.
        // For interfaces using more than 8 lanes and hence multiple JESD204C cores, this register should be programmed to
        // ensure each lane has the correct identifier.
        nRdata = Xil_In32(ADR_JESD_LANE(FMC0, LANE0, REG_JESD_CTRL_TX_ILA_LID) );
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   0   = %08X\r\n", nRdata);
        (void)xil_printf ("                   [20:16] L Number of lanes per link L-1 = %d\r\n", ((nRdata & 0x001F0000)>>20)+1    );
        (void)xil_printf ("                   [ 4:0 ] ID for Lane                    = %d\r\n", ((nRdata & 0x0000001F))    );

        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   1   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE1, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   2   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE2, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   3   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE3, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   4   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE4, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   5   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE5, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   6   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE6, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_ILA_LID   7   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE7, REG_JESD_CTRL_TX_ILA_LID) ));

        //----------------------------------------------------------------
        // REG_JESD_CTRL_TX_GT (per lane)
        //----------------------------------------------------------------
        //   4  0   TXINHIBIT   Set High to inhibit transmission of TX data
        //   3  0   TXELECIDLE  Set High to force idle signal on transmitter output
        // 2:1  0x0 TXPD        TX power down
        //   0  0   TXPOLARITY  Set High to invert the polarity of the outgoing TX data
        nRdata = Xil_In32(ADR_JESD_LANE(FMC0, LANE0, REG_JESD_CTRL_TX_GT ) );
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        0   = %08X\r\n", nRdata);
        (void)xil_printf ("                   [4] TXINHIBIT             = %d\r\n", ((nRdata & 0x00000010)>>4)    );
        (void)xil_printf ("                   [3] TXELECIDLE            = %d\r\n", ((nRdata & 0x00000008)>>3)    );
        (void)xil_printf ("                 [2:1] TXPD                  = %d\r\n", ((nRdata & 0x00000006)>>1)    );
        (void)xil_printf ("                   [0] TXPOLARITY            = %d\r\n", ((nRdata & 0x00000001))       );
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        1   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE1, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        2   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE2, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        3   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE3, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        4   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE4, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        5   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE5, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        6   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE6, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC0_JESD_CTRL_TX_GT        7   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC0, LANE7, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf("\r\n");
    }
    else if (nValue == 1)
    {
#if !JESD_HAS_FMC1
        (void)xil_printf ("JESD FMC1 not in this bitstream (JESD_HAS_FMC1=0)\r\n");
#else
        (void)xil_printf ("Xilinx JESD_1 block (%d)\r\n", nValue);
        (void)xil_printf ("ADR_JESD_FMC1_JESD_IP_VERSION      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_IP_VERSION) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_IP_CONFIG             = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_IP_CONFIG        ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_RESET                 = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_RESET            ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_SYNC          = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_SYNC     ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_SUB_CLASS        = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_SUB_CLASS   ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_8B10B_CFG        = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_8B10B_CFG   ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_LANE_ENA         = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_LANE_ENA    ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TEST_MODE        = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TEST_MODE   ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_SYSREF           = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_SYSREF      ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_STAT_STATUS           = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_STAT_STATUS      ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_IRQ              = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_IRQ         ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_STAT_IRQ              = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_STAT_IRQ         ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_CFG0      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_ILA_CFG0 ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_CFG1      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_ILA_CFG1 ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_CFG2      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_ILA_CFG2 ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_CFG3      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_ILA_CFG3 ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_CFG4      = %08X\r\n", Xil_In32(ADR_JESD(FMC1, REG_JESD_CTRL_TX_ILA_CFG4 ) ));
        (void)xil_printf("\r\n");

        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   0   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE0, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        0   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE0, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   1   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE1, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        1   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE1, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   2   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE2, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        2   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE2, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   3   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE3, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        3   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE3, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   4   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE4, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        4   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE4, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   5   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE5, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        5   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE5, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   6   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE6, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        6   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE6, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_ILA_LID   7   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE7, REG_JESD_CTRL_TX_ILA_LID) ));
        (void)xil_printf ("ADR_JESD_FMC1_JESD_CTRL_TX_GT        7   = %08X\r\n", Xil_In32(ADR_JESD_LANE(FMC1, LANE7, REG_JESD_CTRL_TX_GT ) ));
        (void)xil_printf("\r\n");
#endif
    }
}


//---------------------------------------------------------
// Load 16-bit pulse waveform table with a data value 
// that ramps up from 0.
//---------------------------------------------------------
void pulse_wave_load(int nChannel, int nAddrStart, int nSize)
{
    xil_printf ("pulse_wave_load(nChannel = %d, nAddrStart = 0x%04X, nSize = %d)\r\n", nChannel, nAddrStart, nSize);

    // Enable access to one selected channel
    pulse_chsel_set(1 << nChannel); 
    
    // A loop to load a ramp
    int nWaddr;
    int nWdata;
    for (int nLoop = 0 ; nLoop < nSize ; nLoop++) {
        nWaddr = nAddrStart + nLoop;
        nWdata = 16 * nLoop;
        xil_printf ("   nAddr = 0x%04X, nValue = 0x%04X)\r\n", nWaddr, nWdata);
        Xil_Out32(nWaddr, nWdata);
    }
}

//---------------------------------------------------------
// Make a pulse definition entry from the set of data fields
//---------------------------------------------------------
// PDEF RAM entry description.
//---------------------------------------------------------
// Entry word 0 :   doutb[23: 0]  : pulse start time 
// Entry word 1 :   doutb[11: 0]  : waveform start address 
//                  doutb[27:16]  : waveform length 
// Entry word 2 :   doutb[15: 0]  : gain scale factor 
//                  doutb[31:16]  : address scale factor 
// Entry word 3 :   doutb[16: 0]  : pulse flat top length in clock cycles 
//---------------------------------------------------------
void pulse_defn_entry_set(int nEntry, int nStartTime, int nWaveAddr, int nWaveLen, int nScaleGain, int nScaleAddr, int nFlattop)
{
    int nWdata;
    int nWaddr;

    xil_printf ("pulse_defn_entry_set(%d)\r\n", nEntry);

    // Check parameter range
    if (nStartTime > 0x00FFFFFF)
        xil_printf ("pulse_defn_entry_set(%d): Start time 0x%06X > 0x00FFFFFF\r\n", nEntry, nStartTime);

    if (nWaveAddr > 0x0FFF)
        xil_printf ("pulse_defn_entry_set(%d): Wave addr 0x%04X > 0x0FFF\r\n", nEntry, nWaveAddr);

    if (nWaveLen > 0x0FFF)
        xil_printf ("pulse_defn_entry_set(%d): Wave len 0x%04X > 0x0FFF\r\n", nEntry, nWaveLen);

    if (nScaleGain > 0xFFFF)
        xil_printf ("pulse_defn_entry_set(%d): Scale Gain 0x%04X > 0xFFFF\r\n", nEntry, nScaleGain);

    if (nScaleAddr > 0xFFFF)
        xil_printf ("pulse_defn_entry_set(%d): Scale addr 0x%04X > 0xFFFF\r\n", nEntry, nScaleAddr);

    if (nFlattop > 0x0001FFFF)
        xil_printf ("pulse_defn_entry_set(%d): Scale addr 0x%08X > 0x0001FFFF\r\n", nEntry, nFlattop);

    nWdata = nStartTime & 0x00FFFFFF;
    nWaddr = ADR_BASE_PULSE_DEFN + 4*nEntry;
    Xil_Out32(nWaddr, nWdata);

    nWdata = ((nWaveLen & 0x0FFF) << 16) + (nWaveAddr & 0x0FFF);
    nWaddr = nWaddr + 1;
    Xil_Out32(nWaddr, nWdata);

    nWdata = ((nScaleAddr & 0xFFFF) << 16) + (nScaleGain & 0xFFFF);
    nWaddr = nWaddr + 1;
    Xil_Out32(nWaddr, nWdata);

    nWdata = nFlattop & 0x0001FFFF;
    nWaddr = nWaddr + 1;
    Xil_Out32(nWaddr, nWdata);
}


//--------------------------------------------------------------
// Load pulse definition table in one channel.
//--------------------------------------------------------------
// Each table entry will require four 32-bit writes
// The table Block RAM holds 256 4-word, 32-bit Pulse Definition entries.
// Port A is for CPU read/write. 1Kx32-bit
// Port B is for pulse definition data output. 1Kx32-bit
//--------------------------------------------------------------
// PDEF RAM entry description.
//--------------------------------------------------------------
// Entry word 0 :   doutb[23: 0]  : pulse start time 
// Entry word 1 :   doutb[11: 0]  : waveform start address 
//                  doutb[27:16]  : waveform length 
// Entry word 2 :   doutb[15: 0]  : gain scale factor 
//                  doutb[31:16]  : address scale factor 
// Entry word 3 :   doutb[16: 0]  : pulse flat top length in clock cycles 
//--------------------------------------------------------------
void pulse_defn_load(int nChannel)
{
    int nStartTime      = 200 + (10*nChannel);
  //int nStartTimeIncr  = 200;
    int nWaveAddr       = 0;
    int nWaveLen        = 4096/256; // 16
    int nScaleGain      = 0x0100;   // 1.0
    int nScaleAddr      = 0x0100;   // 1.0
    int nFlattop        = 8;
    int nFlattopIncr    = 4;

    int nEntry;

    xil_printf ("pulse_defn_load(nChannel = %d)\r\n", nChannel);

    // Enable access to one selected channel
    pulse_chsel_set(1 << nChannel); 

    // Write all entries in RAM
    for (nEntry = 0 ; nEntry < PDEF_NUM_ENTRY ; nEntry++)
    {
        pulse_defn_entry_set(nEntry, nStartTime, nWaveAddr, nWaveLen, nScaleGain, nScaleAddr, nFlattop);

        // Make next start time after end of current pulse
        nStartTime = nStartTime + (nWaveLen + nFlattop + nWaveLen);

        // Increase waveform table pointer and increase flattop length 
        nWaveAddr   = nWaveAddr + nWaveLen;
        nFlattop    = nFlattop + nFlattopIncr;
    }
}


//---------------------------------------------------------
// Set channel select reg
//---------------------------------------------------------
void pulse_chsel_set(int nValue)
{
    xil_printf ("Set channel select reg to 0x%08X\r\n", nValue);
    Xil_Out32(ADR_PULSE_REG_CHSEL, nValue);
}


//---------------------------------------------------------
// Read channel select reg
//---------------------------------------------------------
int pulse_chsel_get()
{
    int nRdata = 0;

    //xil_printf ("Read channel select reg : ");
    nRdata = Xil_In32(ADR_PULSE_REG_CHSEL);
    //xil_printf ("0x%08X\r\n", nRdata);
    return (nRdata);
}

//---------------------------------------------------------
// Set the ramp rate for a single channel in the test (ramp)
// version of the pulse generator
//---------------------------------------------------------
void pulse_ramp_set(int nChannel, int nRampRate)
{
    int nWdata = 0x1 << nChannel;

    xil_printf ("Set channel select reg to 0x%08X\r\n", nWdata);
    Xil_Out32(ADR_PULSE_REG_CHSEL, nWdata);

    xil_printf ("Set channel %d ramp rate to %d\r\n", nChannel, (nRampRate & 0xFFFF));
    Xil_Out32(ADR_PULSE_RAMP_RATE, (nRampRate & 0xFFFF));
}

//---------------------------------------------------------
// Set a different ramp rate for each channel in the test (ramp)
// version of the pulse generator
//---------------------------------------------------------
void pulse_ramp_all_set()   
{
    int nChannel    = 0;
    int nRampRate   = 0;

    xil_printf ("set_pulse_ramp_all()\r\n");
    for (nChannel = 0 ; nChannel < 32 ; nChannel++)
    {
        nRampRate = 16 * (nChannel + 1);
        pulse_ramp_set(nChannel, nRampRate);
    }
}

//---------------------------------------------------------
// Select the pulse channel 0-31 source for a DAC 0-31 
// and set the invert and zero flags.
// ADR_SW_MUX7_0         8, 4-bit mux selects channels 0 to 7 to FMC0 0-15 
// ADR_SW_MUX15_8       
// ADR_SW_MUX23_16      
// ADR_SW_MUX31_24      
// ADR_SW_INV            Invert chN if bit N is set
// ADR_SW_ZERO           Zero chN if bit N is set
//---------------------------------------------------------
void switch_jesd_set(int nDac, int nPulseChannel, int nInvert, int nZero)
{
    int nWdata  = 0;
    int nRdata  = 0;
    int nMask   = 0;
    int nMuxInput = (nPulseChannel & 0x0F); // DACs 16-31 only use pulse channels 16-31 so the mux values are 0-15
    int nDacField = (nDac & 0x07);          // 8 DACfields per register

    xil_printf ("switch_jesd_set : Pulse Channel %2d -> DAC %2d,  invert=%d, zero=%d\r\n", nPulseChannel, nDac, nInvert, nZero);

    if ((nDac < 16) && (nPulseChannel > 16))
    {
        xil_printf ("*** DACs 0-15 use Pulse Channels 0-15 only ***\r\n");
        return;
    }
    else if ((nDac > 15) && (nPulseChannel < 16))
    {
        xil_printf ("*** DACs 16-31 use Pulse Channels 16-31 only ***\r\n");
        return;
    }


    // If DAC is 0-7 then set mux in ADR_SW_MUX7_0
    if (nDac < 8)
    {
        nRdata  = Xil_In32(ADR_SW_MUX7_0);
        nMask   = 0xF << (4 * nDacField);
        nWdata  = nRdata & ~nMask;              		    	// Clear the DAC field
        nWdata  = nWdata | (nMuxInput << (4 * nDacField));      // Set the mux field for a DAC to the pulse channel number
        Xil_Out32(ADR_SW_MUX7_0, nWdata);
        xil_printf ("ADR_SW_MUX7_0   (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
    }
    // If DAC is 8-15 then set mux in ADR_SW_MUX15_8
    else if (nDac < 16)
    {
        nRdata  = Xil_In32(ADR_SW_MUX15_8);
        nMask   = 0xF << (4 * nDacField);
        nWdata  = nRdata & ~nMask;
        nWdata  = nWdata | (nMuxInput << (4 * nDacField));
        Xil_Out32(ADR_SW_MUX15_8, nWdata);
        xil_printf ("ADR_SW_MUX15_8  (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
    }
    // If DAC is 16-23 then set mux in ADR_SW_MUX23_16
    else if (nDac < 24)
    {
        nRdata  = Xil_In32(ADR_SW_MUX23_16);
        nMask   = 0xF << (4 * nDacField);
        nWdata  = nRdata & ~nMask;
        nWdata  = nWdata | (nMuxInput << (4 * nDacField));
        Xil_Out32(ADR_SW_MUX23_16, nWdata);
        xil_printf ("ADR_SW_MUX23_16 (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
    }
    // If DAC is 24-31 then set mux in ADR_SW_MUX31_24
    else if (nDac < 32)
    {
        nRdata  = Xil_In32(ADR_SW_MUX31_24);
        nMask   = 0xF << (4 * nDacField);
        nWdata  = nRdata & ~nMask;              // Clear the mux field
        nWdata  = nWdata | (nMuxInput << (4 * nDacField));  // Set the mux field to the pulse channel number
        Xil_Out32(ADR_SW_MUX31_24, nWdata);
        xil_printf ("ADR_SW_MUX31_24 (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
    }

    //--------------------------------------------------------
    // Set or clear the appropriate invert bit
    //--------------------------------------------------------
    nRdata  = Xil_In32(ADR_SW_INV);
    nMask   = (0x1 << nDac);        // Set one bit

    if (nInvert == 0) {             // Clear the bit
        nWdata  = nRdata & ~nMask;  // ~nMask has one bit cleared  
      //xil_printf ("Invert bit clearing (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
        Xil_Out32(ADR_SW_INV, nWdata);
    }
    else if (nInvert == 1) {        // Set the bit
        nWdata  = nRdata | nMask;    
      //xil_printf ("Invert bit setting (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
        Xil_Out32(ADR_SW_INV, nWdata);
    }
    else
        xil_printf ("Invalid invert bit setting (%d)\r\n", nInvert);


    //--------------------------------------------------------
    // Set or clear the appropriate zero bit
    //--------------------------------------------------------
    nMask   = (0x1 << nDac);        // Set one bit
    nRdata  = Xil_In32(ADR_SW_ZERO);

    if (nZero == 0) {               // Clear the bit
        nWdata  = nRdata & ~nMask;  // ~nMask has one bit cleared  
      //xil_printf ("Zero bit clearing (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
        Xil_Out32(ADR_SW_ZERO, nWdata);
    }
    else if (nZero == 1) {         // Set the bit
        nWdata  = nRdata | nMask;    
      //xil_printf ("Zero bit setting (0x%08X -> 0x%08X)\r\n", nRdata, nWdata);
        Xil_Out32(ADR_SW_ZERO, nWdata);
    }
    else
        xil_printf ("Invalid zero bit setting (%d)\r\n", nInvert);
}


//---------------------------------------------------------------------
// Set a switch pattern
//---------------------------------------------------------------------
void switch_jesd_clear()
{
	for (int nDac = 0 ; nDac < 16 ; nDac++)
	{
		switch_jesd_set(nDac, 0, 0, 0);
	}
	for (int nDac = 16 ; nDac < 32 ; nDac++)
	{
		switch_jesd_set(nDac, 16, 0, 0);
	}
}


//---------------------------------------------------------------------
// Set a switch pattern
// DAC N gets data from pulse channel N.
// DACs 16-23 are inverted, DACs 24-31 are Zero'ed
//---------------------------------------------------------------------
void switch_jesd_init()
{
	switch_jesd_set( 0,  0, 0, 0);
	switch_jesd_set( 1,  1, 0, 0);
	switch_jesd_set( 2,  2, 0, 0);
	switch_jesd_set( 3,  3, 0, 0);
	switch_jesd_set( 4,  4, 0, 0);
	switch_jesd_set( 5,  5, 0, 0);
	switch_jesd_set( 6,  6, 0, 0);
	switch_jesd_set( 7,  7, 0, 0);
	switch_jesd_set( 8,  8, 0, 0);
	switch_jesd_set( 9,  9, 0, 0);
	switch_jesd_set(10, 10, 0, 0);
	switch_jesd_set(11, 11, 0, 0);
	switch_jesd_set(12, 12, 0, 0);
	switch_jesd_set(13, 13, 0, 0);
	switch_jesd_set(14, 14, 0, 0);
	switch_jesd_set(15, 15, 0, 0);
	switch_jesd_set(16, 16, 1, 0);
	switch_jesd_set(17, 17, 1, 0);
	switch_jesd_set(18, 18, 1, 0);
	switch_jesd_set(19, 19, 1, 0);
	switch_jesd_set(20, 20, 1, 0);
	switch_jesd_set(21, 21, 1, 0);
	switch_jesd_set(22, 22, 1, 0);
	switch_jesd_set(23, 23, 1, 0);
	switch_jesd_set(24, 24, 0, 1);
	switch_jesd_set(25, 25, 0, 1);
	switch_jesd_set(26, 26, 0, 1);
	switch_jesd_set(27, 27, 0, 1);
	switch_jesd_set(28, 28, 0, 1);
	switch_jesd_set(29, 29, 0, 1);
	switch_jesd_set(30, 30, 0, 1);
	switch_jesd_set(31, 31, 0, 1);

}

//---------------------------------------------------------------------
// One-hot output test — the quickest way to confirm the channel ordering
// through the transport layer and the FMC216 routing.
//
// Leaves pulse channel nChannel running its ramp and forces the other 15
// lanes of the same FMC to a constant, so exactly one SMA is moving.  Step
// nChannel through 0..15 and note which connector wakes up each time.
//
// Note this is one-hot *activity*, not one-hot level: the DAC is programmed
// for twos-complement input (config2 bit 1), where the switch's two constants
// 0x0000 and 0xFFFF both land at midscale.  To get a static one-hot *level*
// instead, clear config2 bit 1 on all four DACs first (0x2082 -> 0x2080,
// offset binary); then zero alone is negative full scale and zero+invert is
// positive full scale.  Put it back to 0x2082 afterwards.
//
// nChannel 0-15 selects on FMC0, 16-31 on FMC1.  99 restores all 32 channels.
//---------------------------------------------------------------------
void switch_one_hot(int nChannel)
{
    int nBase;
    int n;

    if (nChannel == 99) {
        for (n = 0 ; n < 32 ; n++)
            switch_jesd_set(n, n, 0, 0);
        xil_printf ("switch_one_hot: restored all 32 channels\r\n");
        return;
    }

    if ((nChannel < 0) || (nChannel > 31)) {
        xil_printf ("switch_one_hot(%d): channel must be 0-31, or 99 to restore\r\n", nChannel);
        return;
    }

    nBase = (nChannel < 16) ? 0 : 16;

    for (n = nBase ; n < (nBase + 16) ; n++)
        switch_jesd_set(n, n, 0, (n == nChannel) ? 0 : 1);

    xil_printf ("switch_one_hot: only channel %d is active on FMC%d (expect the ramp on CH%d)\r\n",
                nChannel, (nBase == 0) ? 0 : 1, nChannel - nBase);
}


//---------------------------------------------------------------------
// Turn on access to all channels and write zeros to clear all RAMs
// Verify all channels are zero
//---------------------------------------------------------------------
int pulse_rams_all_clear()
{
    u32 nEntry      = 0;
    u32 nWaddr      = 0;
    u32 nWdata      = 0;
    u32 nRaddr      = 0;
    u32 nRdata      = 0;
    u32 nErrors     = 0;

    // Enable access to all channels.
    // Each channel should be written with same data.
    pulse_chsel_set(0xFFFFFFFF); 

    //-----------------------------------------------------------------
    // Clear all RAMs
    // Addresses are 4x nEntry because all addresses are byte addresses
    //-----------------------------------------------------------------
    for (nEntry = 0 ; nEntry < SIZERAM_PULSE_WAVE ; nEntry++)
    {
        nWdata = 0x0;
        nWaddr = ADR_BASE_PULSE_WAVE + 4*nEntry;
        Xil_Out32(nWaddr, nWdata);
    }
    // Pdef RAM
    for (nEntry = 0 ; nEntry < SIZERAM_PULSE_DEFN ; nEntry++)
    {
        nWdata = 0x0;
        nWaddr = ADR_BASE_PULSE_DEFN + 4*nEntry;
        Xil_Out32(nWaddr, nWdata);
    }

    //-----------------------------------------------------------------
    // Read back all RAMs. Every channel output is or'ed so when all 
    // channels are enabled the read back values should all still be zero.
    //-----------------------------------------------------------------
    for (nEntry = 0 ; nEntry < SIZERAM_PULSE_WAVE ; nEntry++)
    {
        nRaddr = ADR_BASE_PULSE_WAVE + 4*nEntry;
        nRdata = Xil_In32(nRaddr);
        if (nRdata != 0x0) {
            nErrors++;
            (void)xil_printf("ch all:  wave %d: (0x%08X) = 0x%08X not 0x00000000\r\n", nEntry, nRaddr, nRdata);
        }
    }
    for (nEntry = 0 ; nEntry < SIZERAM_PULSE_DEFN ; nEntry++)
    {
        nRaddr = ADR_BASE_PULSE_DEFN + 4*nEntry;
        nRdata = Xil_In32(nRaddr);
        if (nRdata != 0x0) {
            nErrors++;
            (void)xil_printf("ch all:  defn %d: (0x%08X) = 0x%08X not 0x00000000\r\n", nEntry, nRaddr, nRdata);
        }
    }
    // Report pass/fail
    if (nErrors == 0) 
        (void)xil_printf("Clearing pulse channel RAMs PASSED : %d errors\r\n", nErrors);
    else
        (void)xil_printf("Clearing pulse channel RAMs FAILED : %d errors\r\n", nErrors);

    return nErrors;
}


//---------------------------------------------------------
// Test Pulse Channel RAMs
// Set a bit in nChanValid for each channel that has full logic
// #define SIZERAM_PULSE_WAVE 512      Each memory address contains two waveform points
// #define SIZERAM_PULSE_DEFN 16       Each entry is composted a 4-word 
// RAM base address
// #define ADR_BASE_PULSE_WAVE     (ADR_BASE_DACS_AC + 0x0800)     // Either (512 x 32) for 1K table, or (2K x 32) for 4K tables
// #define ADR_BASE_PULSE_DEFN     (ADR_BASE_DACS_AC + 0x0000)
// Write each channel individually, then read back and check the data.
// Then write all zeros to all channels simultaneously and check that too.
//---------------------------------------------------------
int pulse_channels_rams_test(int nChanValid)
{
    u32 nChannel    = 0;
    u32 nEntry      = 0;
    u32 nWaddrBase  = 0;
    u32 nWdataBase  = 0;
    u32 nWaddr      = 0;
    u32 nWdata      = 0;
    u32 nRdata      = 0;
    u32 nErrors     = 0;

   (void)xil_printf("pulse_channels_rams_test(0x%08X)\r\n", nChanValid);

    //---------------------------------------------------------------------
    // Write RAMS in each channel
    //---------------------------------------------------------------------
    for (nChannel = 0 ; nChannel < 32 ; nChannel++)
    {
       (void)xil_printf("Write channel %d\r\n", nChannel);
        pulse_chsel_set(1 << nChannel); // Enable access to one channel only

        // If channel is full, not empty, write and read back, the waveform RAM and the pulse definition RAM
        // Otherwise write the single test register.
        // Each channel is be written with different data
        if (((nChanValid >> nChannel) & 0x1) == 1)
        {
            nWaddrBase  = ADR_BASE_PULSE_WAVE;
            nWdataBase  = 0x8000;
            for (nEntry = 0 ; nEntry < SIZERAM_PULSE_WAVE ; nEntry++)
            {
                // Two 16-bit data values. Each value is (15) = 1, (14:10)= nChannel, (9:0)= nEntry or nEntry+1
                nWdata = ((nWdataBase + (nChannel << 10) + nEntry + 1) << 16)
                         + nWdataBase + (nChannel << 10) + nEntry;
                nWaddr = nWaddrBase + 4*nEntry;
                Xil_Out32(nWaddr, nWdata);
                //xil_printf("ch %2d: wave %4d: (0x%08X) = 0x%08X\r\n", nChannel, nEntry, nWaddr, nWdata);
            }
           (void)xil_printf("ch %2d: wave done\r\n", nChannel);

            nWaddrBase  = ADR_BASE_PULSE_DEFN;
            nWdataBase  = 0x00800000;
            for (nEntry = 0 ; nEntry < SIZERAM_PULSE_DEFN ; nEntry++)
            {
                // 24-bit data value. (23:16)= nChannel, (3:0)= nEntry or 
                nWdata = nWdataBase + (nChannel << 16) + nEntry;
                nWaddr = nWaddrBase + 4*nEntry;
                Xil_Out32(nWaddr, nWdata);
                //xil_printf("ch %2d: defn %2d: (0x%08X) = 0x%06X\r\n", nChannel, nEntry, nWaddr, nWdata);
            }
           (void)xil_printf("ch %2d: defn done\r\n", nChannel);
        }
        else  // Write a single 32-bit register in 'empty' architecture
        {
            nEntry = 0;
            nWdata =  (1 << 31) + nChannel;     // Set MSB and channel number
            nWaddr  = ADR_BASE_PULSE_WAVE;
            Xil_Out32(nWaddr, nWdata);
           (void)xil_printf("ch %2d: test %d: (0x%08X) = 0x%08X\r\n", nChannel, nEntry, nWaddr, nWdata);
        }
       (void)xil_printf("Writing complete\r\n");
    }

    //---------------------------------------------------------------------
    // If channel is full, read back and test the waveform RAM and the pulse definition RAM,
    // Otherwise read/test the single test register.
    //---------------------------------------------------------------------
    for (nChannel = 0 ; nChannel < 32 ; nChannel++)
    {
       (void)xil_printf("Read channel %d\r\n", nChannel);
        pulse_chsel_set(1 << nChannel); // Enable access to one channel only

        // If channel is full, not empty, read back the waveform RAM and the pulse definition RAM
        // Otherwise read the single test register.
        if (((nChanValid >> nChannel) & 0x1) == 1)
        {
            nWaddrBase  = ADR_BASE_PULSE_WAVE;
            nWdataBase  = 0x8000;
            for (nEntry = 0 ; nEntry < SIZERAM_PULSE_WAVE ; nEntry++)
            {
                // Two 16-bit data values. Each value is (15) = 1, (14:10)= nChannel, (9:0)= nEntry or nEntry+1
                nWdata = ((nWdataBase + (nChannel << 10) + nEntry + 1) << 16)
                         + nWdataBase + (nChannel << 10) + nEntry;
                nWaddr = nWaddrBase + 4*nEntry;
                nRdata = Xil_In32(nWaddr);
                if (nRdata != nWdata)
                {
                    (void)xil_printf("ch %2d: wave %4d: (0x%08X) = 0x%08X not 0x%08X\r\n", nChannel, nEntry, nWaddr, nRdata, nWdata);
                    nErrors++;
                }
            }

            nWaddrBase  = ADR_BASE_PULSE_DEFN;
            nWdataBase  = 0x00800000;
            for (nEntry = 0 ; nEntry < SIZERAM_PULSE_DEFN ; nEntry++)
            {
                // 24-bit data value. (23:16)= nChannel, (3:0)= nEntry or 
                nWdata = nWdataBase + (nChannel << 16) + nEntry;
                nWaddr = nWaddrBase + 4*nEntry;
                nRdata = Xil_In32(nWaddr);
                if (nRdata != nWdata)
                {
                    (void)xil_printf("ch %2d: defn %4d: (0x%08X) = 0x%08X not 0x%08X\r\n", nChannel, nEntry, nWaddr, nRdata, nWdata);
                    nErrors++;
                }
            }
        }
        else  // Read and check 32-bit register in 'empty' architecture
        {
            nEntry = 0;
            nWdata =  (1 << 31) + nChannel;     // Set MSB and channel number
            nWaddr  = ADR_BASE_PULSE_WAVE;
            nRdata = Xil_In32(nWaddr);
            if (nRdata != nWdata)
            {
                (void)xil_printf("ch %2d: test %4d: (0x%08X) = 0x%08X not 0x0%8X\r\n", nChannel, nEntry, nWaddr, nRdata, nWdata);
                nErrors++;
            }
        }
        // Done all read and checking
    }
    nErrors = pulse_rams_all_clear();

    (void)xil_printf("Read test complete : ");
    if (nErrors != 0)
        (void)xil_printf(" %d errors\r\n", nErrors);
    else
        (void)xil_printf(" PASS\r\n");

    return nErrors;
}


//---------------------------------------------------------
// Write the pulse block individual channel enable register.
// One bit per channel.
//---------------------------------------------------------
void pulse_set_ch_en (int nChEnables)
{
	Xil_Out32(ADR_PULSE_REG_CH_EN, nChEnables);
}



//---------------------------------------------------------
// Control the PS GPIO bit that is the pulse block enable (gpio(1)
//---------------------------------------------------------
void set_ps_gpio_pulse_en  (int nValue)
{
	if (nValue == 1)
		ps_gpio_bit_set(BIT_GPIO_PULSE_ENABLE);
	else
		ps_gpio_bit_clr(BIT_GPIO_PULSE_ENABLE);
}
