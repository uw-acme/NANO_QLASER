//----------------------------------------------------------------------
// app_qlaser1.c ZCU102 + FMC216 bring-up
//
// Operating point (UART 'B', Distribution Mode):
//   Fin = 200 MHz on CLKin1  →  DACCLK = 200 MHz (bypass)
//   DCLKout10 = Fin/2 = 100 MHz GT refclk
//   SYSREF = Fin/32 = 6.25 MHz = LMFC
//   JESD204B: L=2, M=4, F=4, S=1, K=16, interp=2x, f_DATA=100 MSPS, 4.0 Gbps/lane
//
// UART 'F'/'X' still program the Dual-Loop table (100 MHz DACCLK, 3.125 MHz SYSREF).
// DAC + JESD software is sized for 'B', not for 'F'/'X'.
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


// Mode defines how subsequent characters are handled
#define C_MODE_CMD      0   // single char commands. 0-9 are characters are used to build a decimal value



//----------------------------------------------------------------
// 1.0.a Initial version.
// 1.0.b Test RAMs in pulse channel 0.
// 1.0.c Test RAMs in all pulse channels.
// 1.0.d Test all channel clear
// 1.0.e Start I2C dev
// 1.0.f More iic functions
// 1.0.g Set FMC216 board DACs and Clk to use 4-wire SPI so CPLD readback works
// 1.0.h Set LMK SPI output mux
// 1.0.i Add readout of JESD registers. Two JESD204c IP blocks added to PS
// 1.0.j Functions to set jesd_ip, pulse ramps and jesd axi switch
// 1.0.k Clock PLL Functions
// 1.0.l Bug fixes:
//         - hex2int(): correct lowercase 'a'-'f' conversion (was c-0x41, now c-0x61)
//         - set_jesd_ip_tx_gt(): add nLane*ADR_LANE_STEP to address in loop
//         - set_jesd_ip_8B10B_cfg(): populate FMC216 default JESD link parameters
//           (L=2, M=4, F=4, K=32, ILA=4, ILA enabled, no scrambling)
//         - set_jesd_ip_tx_ila_cfg1(): widen N and N' masks to 0x1F (5-bit fields)
//         - set_jesd_ip_tx_ila_cfg2(): correct S from 2 to 1 (FMC216 default S=1)
//         - set_jesd_ip_tx_ila_lid(): correct nLanesPerLink from 2 to 8 (L field
//           describes total lanes per JESD IP core link, not lanes per DAC chip);
//           lane IDs are now 0-7 per core (each core is an independent link)
//         - set_lmk_clk_src(): fix target registers (was writing PLL2_R, now writes
//           CLKin_SEL/POL reg) and implement the intended CLKin2 source selection
//         - fmc216_clks_spi_lock(): fix lock value (0x1FFF=0 unlocks, not locks;
//           use 1 to lock)
//         - fmc216_clks_init(): add mandatory LMK reset strobe and 0x171/0x172
//           fixed register writes per TI recommended programming sequence
//         - fmc216_dac_init(): implement mandatory DAC39J84 polarity inversion for
//           channels A and C (FMC216 UM s4.4.1 item 1: config1 bits 7,5 = 1)
//         - switch_jesd_set(): fix DAC 8-31 mux field: use nMuxInput not nDac
//         - iic_enable_fmc(): move unreachable xil_printf before return
//         - main(): initialise nSwPulseChannel/nSwDac/nSwInvert/nSwZero to 0
// 1.0.m Match qlaser_top_zcu102_fmc0_2links:
//         - LMK: table-only SPI writes (no 0x166..0x1FFF fill), TI §9.5.1 order
//         - DAC CPLD: proper RESET_DACS pulse and restore CTRL
//         - JESD: PS GPIO bit4 GT/PHY reset pulse + poll reset_done; FMC1 optional
// 1.0.n Clock plan locked to DACCLK = GT refclk = 100 MHz (LMK DCLKout ÷24), SYSREF ~LMFC:
//         - regmap comments + pinout create_clock; no change to SPI tables (already 0x18 ODL)
//         - GPIO matches clkdebug: gpin[0]/[1] reset_done, [4]/[5] gt_powergood; one PHY reset after all xil_jesd inits
// 1.0.o Bring-up plan is Distribution Mode 'B': external 200 MHz on CLKin1/Fin.
//         DACCLK = 200 MHz (bypass), DCLKout10 = Fin/2 = 100 MHz GT refclk,
//         SYSREF = Fin/32 = 6.25 MHz = LMFC at f_DATA=100 MSPS, K=16.
//         DAC interp=2x, L=2/M=4/F=4/S=1, 4.0 Gbps/lane. Dual-Loop 'F'/'X' still
//         program the 100 MHz / 3.125 MHz table and are not the matching path.
//         ILA LID = nLane/4 (0 or 1 per DAC), not 0-7. K=16, not the 1.0.l K=32.
// 1.0.p Reset to fix JESD IP reg write hanging.
//----------------------------------------------------------------
char    g_strVersion[]          = "1.0.p";
int     g_nStateButtons         = 0;
int     g_nStateSwitches        = 0;
char    inbyte      (void);
void    outbyte     (char c);


//----------------------------------------------------------------
// Return 1 if character is a valid hex digit, else 0
//----------------------------------------------------------------
u8 is_hex(char c)
{
    u8 result = 0;
    if ((c >= 0x30) && (c <= 0x39))         // '0' to '9'
        result = 1;
    else if ((c >= 0x41) && (c <= 0x46))    // 'A' to 'F'
        result = 1;
    else if ((c >= 0x61) && (c <= 0x66))    // 'a' to 'f'
        result = 1;

    return(result);
}

//----------------------------------------------------------------
// Convert ASCII char into corresponding digit value
//----------------------------------------------------------------
u8 hex2int(char c)
{
    u8 result = 0;
    if ((c >= 0x30) && (c <= 0x39))         // '0' to '9'
        result = c - 0x30;
    else if ((c >= 0x41) && (c <= 0x46))    // 'A' to 'F'
        result = c - 0x41 + 10;
    else if ((c >= 0x61) && (c <= 0x66))    // 'a' to 'f'
        result = c - 0x61 + 10;
    else {
        result = 0;
        print("Error : ");
    }
   (void)xil_printf("hex2int = %d\r\n", result);
    return(result);
}


//----------------------------------------------------------------
// Print help menu
//----------------------------------------------------------------
void print_help()
{
   (void)xil_printf("\r\n");
   (void)xil_printf("\r\n");
   (void)xil_printf("---------------------------------------------------------------------\r\n");
   (void)xil_printf(" Project app_qlaser1 : version %s\r\n", g_strVersion);
   (void)xil_printf(" FPGA version : %08X \r\n", Xil_In32(ADR_MISC_VERSION));
   (void)xil_printf("---------------------------------------------------------------------\r\n");
   (void)xil_printf(" h   : Print this message\r\n");
   (void)xil_printf(" R   : Reset DACs/PLL, clear axi switch\r\n");
   (void)xil_printf(" 0-9 : Enter a 'Value'\r\n");
   (void)xil_printf(" P   : Print registers\r\n");
   (void)xil_printf(" c   : Set current pulse channel to 'Value'.  (99 = all channels)\r\n");
   (void)xil_printf(" s   : Set pulse seq length to 'Value'.\r\n");
   (void)xil_printf(" M   : Test all Pulse Channels RAMs.\r\n");
   (void)xil_printf(" g   : (value=bit) toggle green LED bit\r\n");
   (void)xil_printf(" i   : Read port expander\r\n");
   (void)xil_printf(" m   : Set FMC mux {0 or 1}\r\n");
   (void)xil_printf(" L   : Lock/Unlock PLL SPI write access {1=lock, 0=unlock}\r\n");
   (void)xil_printf(" t   : Read temp from FMC216 AD7291 voltage/temp monitor chip\r\n");
   (void)xil_printf(" S   : DAC sleep\r\n");
   (void)xil_printf(" A   : DAC awaken\r\n");
   (void)xil_printf(" d   : Dump FMC registers\r\n");
   (void)xil_printf(" k   : Set FMC devices to 4-wire SPI\r\n");
   (void)xil_printf(" m   : (value = fmc) Select FMC board to talk to (0  or 1)\r\n");
   (void)xil_printf(" T   : Test default regs (0-3 = DACs, 4 = CLK LMK, 5 = CPLD\r\n");
   (void)xil_printf(" I   : AXI-switch : Set Invert flag 1,0   (applied by W)\r\n");
   (void)xil_printf(" Z   : AXI-switch : Set Zero flag 1,0     (applied by W)\r\n");
   (void)xil_printf(" D   : AXI-switch : Set destination DAC output 0-31 (applied by W)\r\n");
   (void)xil_printf(" W   : AXI-switch : Set pulse source 0-31 and apply. 99W = identity map\r\n");
   (void)xil_printf(" y   : Test writes to a DAC reg and a clock reg\r\n");
   (void)xil_printf(" G   : Go. Start ramps running (1G = run, 0G = stop)\r\n");
   (void)xil_printf(" E   : FMC216 analog outputs on/off (1E = amps + DAC TXENABLE on, 0E = mute)\r\n");
   (void)xil_printf(" O   : One-hot channel test. <n>O leaves only channel n ramping. 99O restores all\r\n");
   (void)xil_printf(" e   : JESD link status (SYSREF captured, SYNC~, per-lane ILA)\r\n");
   (void)xil_printf(" F   : Init FMCs Dual-Loop (on-board 100 MHz CLKin2). DACCLK=100 MHz, SYSREF=3.125 MHz.\r\n");
   (void)xil_printf("       Does not match the DAC/JESD 200 MHz / 4.0 Gbps software — use B for bring-up.\r\n");
   (void)xil_printf(" X   : Dual-Loop with EXTERNAL 100 MHz on CLKin1 SMA (CLKin->PLL1->VCXO->PLL2).\r\n");
   (void)xil_printf("       Same 100 MHz DACCLK / 3.125 MHz SYSREF as F. Restores default after.\r\n");
   (void)xil_printf(" B   : Init FMCs in DISTRIBUTION MODE (TI SNAS605 §9.4.5) — both PLLs bypassed;\r\n");
   (void)xil_printf("       external 200 MHz on CLKin1 SMA -> DACCLK=200 MHz (bypass),\r\n");
   (void)xil_printf("       DCLKout10=100 MHz (÷2 GT refclk), SYSREF=6.25 MHz (÷32).\r\n");
   (void)xil_printf("       No PLL lock needed; use when PLL1 path is dead or external master is required.\r\n");
   (void)xil_printf(" C   : Detailed clock debug report (value=FMC 0 or 1)\r\n");
   (void)xil_printf(" J   : LMK CLKin sweep (try CLKin0/1/2 manually, report which lets PLL1 lock)\r\n");
   (void)xil_printf(" Q   : LMK PLL1 deep diagnostic (RB_DAC, holdover/MAN_DAC, dividers vs regmap)\r\n");
   (void)xil_printf("\r\n");
}


//----------------------------------------------------------------
// MAIN
//----------------------------------------------------------------
int main()
{
    u32     nRdata = 0;

    char    cUartRx;    // Data from UART

    u8      nDigit  = 0;

    int     nValue  = 0;
    int     nSwPulseChannel = 0;
    int     nSwDac          = 0;
    int     nSwInvert       = 0;
    int     nSwZero         = 0;

    int     fmc0_detected = 0;
    int     fmc1_detected = 0;

    int     nStateButtonsLast   = 0;
    int     nStateSwitchesLast  = 0;
    int     nMode = C_MODE_CMD;
    int     nStatusIic;

    init_platform();

   (void)xil_printf("---------------------------------------------------------------------\r\n");
   (void)xil_printf(" app_qlaser1 : version %s\r\n", g_strVersion);
   (void)xil_printf("---------------------------------------------------------------------\r\n");
    nRdata = Xil_In32(ADR_MISC_VERSION);
   (void)xil_printf("FPGA Version = 0x%08X\r\n", nRdata);
    print("\n\r");

    //----------------------------------------------------------------------
    // Initialize the IIC driver so that it's ready to use
    // Look up the configuration in the config table, then initialize it.
    //----------------------------------------------------------------------
    IicConfig0 = XIicPs_LookupConfig(IIC_0_DEVICE_ID);
    if (NULL == IicConfig0) {
        xil_printf("Fail lookup IIC_0\r\n");
    }

    nStatusIic = XIicPs_CfgInitialize(&IicPs0, IicConfig0, IicConfig0->BaseAddress);
    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail config IIC_0\r\n");
    }
    else {
        xil_printf("Successfully config IIC_0\r\n");
    }

    IicConfig1 = XIicPs_LookupConfig(IIC_1_DEVICE_ID);
    if (NULL == IicConfig1) {
        xil_printf("Fail lookup IIC_1\r\n");
    }

    nStatusIic = XIicPs_CfgInitialize(&IicPs1, IicConfig1, IicConfig1->BaseAddress);
    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail config IIC_1\r\n");
    }
    else {
        xil_printf("Successfully config IIC_1\r\n");
    }
    // Set I2C bus clock rates
    XIicPs_SetSClk(&IicPs0, 100000);
    XIicPs_SetSClk(&IicPs1, 100000);


    //----------------------------------------------------------------------
    // Detect FMC boards (Fpga Mezzanine Cards)
    //----------------------------------------------------------------------
    // Write port expander to make presence detect bits inputs P10, P11
    iic_write_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, REG_PORT_EXP_CONFIG1, 0x03);
    fmc0_detected = is_present_fmc(FMC_BOARD_0);
    (void)xil_printf("fmc0_detected = %d\r\n", fmc0_detected);
    fmc1_detected = is_present_fmc(FMC_BOARD_1);
    (void)xil_printf("fmc1_detected = %d\r\n", fmc1_detected);

    //-----------------------------------------------------
    // Reset DACs and clock. (Required after power-up).
    // Set FMC DACs and Clock chip to 4-wire SPI mode so that they can be read
    //-----------------------------------------------------
    if (fmc0_detected == 1) {
        iic_enable_fmc(0);
        iic_fmc_reset_dacs_and_clk();
        iic_set_fmc_spi4();
        dump_regs_fmc();

        // Lowest power dissipation
        iic_dacs_sleep(0xF0);

        // Enable temperature measurements
        (void)iic_enable_fmc_temp();
    }
    if (fmc1_detected == 1) {
        iic_enable_fmc(1);
        iic_fmc_reset_dacs_and_clk();
        iic_set_fmc_spi4();
        dump_regs_fmc();

        // Lowest power dissipation
        iic_dacs_sleep(0xF0);

        // Enable temperature measurements
        (void)iic_enable_fmc_temp();
    }

    //----------------------------------------------------------------------
    // Write to the ZCU102 board I2C_1 mux. Set bit 0 to enable connection to FMC_0
    //----------------------------------------------------------------------
    if (fmc0_detected == 1) {
        iic_enable_fmc(0);
        iic_read_fmc_mux();
    }


    //----------------------------------------------------------------------
    // Command parser. Loops forever.
    //----------------------------------------------------------------------
    print("Ready>\r\n");

    while (1)
    {
        if (XUartPs_IsReceiveData(STDIN_BASEADDRESS))
        {
            cUartRx = (u8)XUartPs_ReadReg(STDIN_BASEADDRESS, XUARTPS_FIFO_OFFSET);
            outbyte(cUartRx);       // Echo the received char
            outbyte(0x0D);          // CR
            outbyte(0x0A);          // LF

            //---------------------------------------------------------------------
            // In COMMAND mode all non-digit characters are single-character commands
            //---------------------------------------------------------------------
            if (nMode == C_MODE_CMD)
            {
                //---------------------------------------------------------
                // If character is 0-9, build a number value with it.
                // Every time a consecutive digit is received, multiply nValue by 10 and add the new digit.
                //---------------------------------------------------------
                if ( (cUartRx >= 0x30) && (cUartRx <= 0x39) )
                {
                    if (nDigit == 0)
                        nValue = cUartRx - 0x30;
                    else
                        nValue = (nValue * 10) + (cUartRx - 0x30);

                    nDigit++;
                   (void)xil_printf("Value = %d\r\n", nValue);
                }

                else       // All non-digit characters are single-character commands
                {
                    switch (cUartRx)
                    {
                        //---------------------------------------------------------
                        // Help menu
                        //---------------------------------------------------------
                        case 'h': 
                            print_help();
                        break;


                        //---------------------------------------------------------
                        // Print registers
                        //---------------------------------------------------------
                        case 'P':
                            print_regs(nValue);
                        break;


                        //---------------------------------------------------------
                        // Reset stuff
                        //---------------------------------------------------------
                        case 'R':
                            // Reset DACs and clock chip using the CPLD REG_CTRL bits
                            // write 08 then 07
                            iic_fmc_reset_dacs_and_clk();

                            if (fmc0_detected == 1) {
                                iic_enable_fmc(0);
                                iic_fmc_reset_dacs_and_clk();
                                iic_set_fmc_spi4();
                                dump_regs_fmc();

                                // Lowest power dissipation
                                iic_dacs_sleep(0xF0);

                                // Enable temperature measurements
                                (void)iic_enable_fmc_temp();
                            }
                            if (fmc1_detected == 1) {
                                iic_enable_fmc(1);
                                iic_fmc_reset_dacs_and_clk();
                                iic_set_fmc_spi4();
                                dump_regs_fmc();

                                // Lowest power dissipation
                                iic_dacs_sleep(0xF0);

                                // Enable temperature measurements
                                (void)iic_enable_fmc_temp();
                            }

                            // Clear a DACs error count registers (config100-config109)
                            //for (int n = ADR_CONFIG_100 ; n < ADR_CONFIG_110 ; n++) {
                            //    iic_write_dac_reg(nValue, n , 0xFFFF);
                            //}
                            switch_jesd_clear();

                        break;


                        //---------------------------------------------------------
                        // Test Pulse Channel RAMs
                        //---------------------------------------------------------
                        case 'M':
                           // Load each channel and read back. Dummy channels have only a single register
                           int nPulseChannelsFull = 0x00000001;    // Set a bit for each channel that has full logic
                           (void)pulse_channels_rams_test(nPulseChannelsFull);
                        break;


                        //---------------------------------------------------------
                        // Set pulse sequence length
                        //---------------------------------------------------------
                        case 's':
                            (void)xil_printf ("Set pulse seq length to %d\r\n", nValue);

                            Xil_Out32(ADR_PULSE_REG_SEQ_LEN, nValue);
                            nRdata = Xil_In32(ADR_PULSE_REG_SEQ_LEN);
                            (void)xil_printf ("Verify 0x%08X\r\n", nRdata);

                        break;

                        //---------------------------------------------------------
                        // Set Pulse block channel select register
                        //---------------------------------------------------------
                        case 'c':
                            if (nValue == 99)
                                pulse_chsel_set(0xFFFFFFFF);
                            else
                                pulse_chsel_set(nValue);
                        break;

                        //---------------------------------------------------------
                        // AXI-switch routing.  'I', 'Z' and 'D' only latch a value;
                        // 'W' applies them, routing pulse channel 'W' to output 'D'
                        // with the invert/zero flags from 'I'/'Z'.
                        //---------------------------------------------------------
                        case 'I':
                                nSwInvert   = nValue & 0x1;
                                (void)xil_printf("nSwInvert = %d\r\n", nSwInvert);
                        break;
                        case 'Z':
                                nSwZero     = nValue & 0x1;
                                (void)xil_printf("nSwZero = %d\r\n", nSwZero);
                        break;
                        case 'D':
                                nSwDac      = nValue & 0x1F;
                                (void)xil_printf("nSwDac = %d\r\n", nSwDac);
                        break;
                        case 'W':
                        		if (nValue == 99)
                        			switch_jesd_init();
                        		else
                        		{
                        			nSwPulseChannel	= (nValue & 0x1F);
                                	(void)xil_printf("nSwPulseChannel = %d\r\n", nSwPulseChannel);

                                	switch_jesd_set(nSwDac, nSwPulseChannel, nSwInvert, nSwZero);
                        		}
                        break;

                        //---------------------------------------------------------
                        // Toggle a LED bit
                        //---------------------------------------------------------
                        case 'g':
                            //gpo_toggle(nValue, ADR_MISC_LEDS);
                           (void)xil_printf ("Set ADR_MISC_LEDS = to %X\r\n", nValue);
                           (void)xil_printf ("ADR_MISC_LEDS = %08X\r\n", ADR_MISC_LEDS);
                            Xil_Out32(ADR_MISC_LEDS, nValue);
                        break;

                        //----------------------------------------------------------------------
                        // Read from the U61 and U97 port expanders on the ZCU102 board I2C_0 bus.
                        //----------------------------------------------------------------------
                        case 'x':

                            //----------------------------------------------------------------------
                            // Read all Port Expander registers
                            //----------------------------------------------------------------------
                            xil_printf("Read PortExp U61\r\n");
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 0);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 1);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 2);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 3);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 4);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 5);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 6);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U61, 7);


                            xil_printf("Read PortExp U97\r\n");
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 0);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 1);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 2);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 3);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 4);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 5);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 6);
                            iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, 7);

                        break;

                        //----------------------------------------------------------------------
                        // Read from the IN1 reg U97 port expander on the ZCU102 board I2C_0 bus.
                        // Bit-7 and bit-6 are presence detect bits for the FMC216 boards
                        //----------------------------------------------------------------------
                        case 'i':

                            //----------------------------------------------------------------------
                            // Detect FMC boards (Fpga Mezzanine Cards)
                            //----------------------------------------------------------------------
                            fmc0_detected = is_present_fmc(FMC_BOARD_0);
                            (void)xil_printf("fmc0_detected = %d\r\n", fmc0_detected);
                            fmc1_detected = is_present_fmc(FMC_BOARD_1);
                            (void)xil_printf("fmc1_detected = %d\r\n", fmc1_detected);

                        break;

                        case 'p':
                            //----------------------------------------------------------------------
                            // Read all CPLD registers
                            //----------------------------------------------------------------------
                            xil_printf("Read FMC216 CPLD registers\r\n");

                            // Read 0 to 15
                            for (int i=0; i < 16 ; i++) 
                            {
                                xil_printf("CPLD[%d] = 0x%02X\r\n", i, iic_read_cpld_reg((u8)i));
                            }
                        break;


                        //----------------------------------------------------------------------
                        // Write to the ZCU102 board I2C_1 mux.
                        // I2C mux setting to 'value'
                        // Set bit 0 to enable connection to FMC_0
                        // Set bit 1 to enable connection to FMC_1
                        //----------------------------------------------------------------------
                        case 'm':

                            iic_enable_fmc(nValue);
                            iic_read_fmc_mux();

                        break;

                        //----------------------------------------------------------------------
                        // Lock/Unlock PLL SPI write access
                        //----------------------------------------------------------------------
                        case 'L':

                        	if (nValue == 0)
                        		fmc216_clks_spi_unlock();
                        	else
                        		fmc216_clks_spi_lock();

                        break;


                        //----------------------------------------------------------------------
                        // Read temp from FMC216 AD7291 voltage/temp monitor chip
                        //----------------------------------------------------------------------
                        case 't':
                            iic_read_fmc_temp(0);
                            iic_read_fmc_temp(1);
                            iic_read_fmc_temp(2);   // Tsense
                            iic_read_fmc_temp(3);   // Averaged Temp
                            iic_read_fmc_temp(4);
                            iic_read_fmc_temp(5);
                            iic_read_fmc_temp(6);
                            iic_read_fmc_temp(7);

                            // Convert 11 LSB to degrees. Bits [15:12] should be 0x80
                            double dTemp = (double)(iic_read_fmc_temp(2) & 0xFFF)/4.0;
                            printf("Temperature = %5.2f degrees C\r\n", dTemp);

                        break;

                        //----------------------------------------------------------------------
                        // Set sleep mode for DACs
                        //----------------------------------------------------------------------
                        case 'S':
                            iic_dacs_sleep(0xF0);
                        break;

                        //----------------------------------------------------------------------
                        // Set awake mode for DACs
                        //----------------------------------------------------------------------
                        case 'A':
                            iic_dacs_sleep(0x0F);
                        break;

                        //----------------------------------------------------------------------
                        // Read some registers from FMC board CPLD, DACs and Clock chip
                        //----------------------------------------------------------------------
                        case 'd':
                            dump_regs_fmc();
                        break;

                        //----------------------------------------------------------------------
                        // Set FMC DACs and Clock chip to 4-wire SPI mode so that they can be read
                        //----------------------------------------------------------------------
                        case 'k':
                            iic_set_fmc_spi4();
                        break;

                        //----------------------------------------------------------------------
                        // Test something
                        //----------------------------------------------------------------------
                        case 'T':
                            // Read default values from DAC chips
                            if      (nValue == 0)
                                test_regs_default_dac(0);
                            else if (nValue == 1)
                                test_regs_default_dac(1);
                            else if (nValue == 2)
                                test_regs_default_dac(2);
                            else if (nValue == 3)
                                test_regs_default_dac(3);

                            // Read default register values of clock generator
                            else if (nValue == 4)
                                test_regs_default_clk();

                            // CPLD test R/W
                            else if (nValue == 5)
                                iic_cpld_test();

                        break;

                        //----------------------------------------------------------------------
                        // Test writes to a DAC reg and a clock reg
                        //----------------------------------------------------------------------
                        case 'y':
                            iic_test_write_dacs_clk();
                        break;

                        //----------------------------------------------------------------------
                        // Initialize FMC216 board PLL and DACs
                        //----------------------------------------------------------------------
                        case 'F':
                            fmc216_boards_init();
                        break;

                        //----------------------------------------------------------------------
                        // Initialize FMCs with an EXTERNAL 100 MHz reference on CLKin1.
                        // Same DACCLK (100 MHz) and SYSREF (3.125 MHz) as 'F'; only the
                        // PLL1 reference source changes (CLKin1 SMA instead of on-board
                        // CCLD-033-50 on CLKin2).  Patches CLKin1_R = 1250 and 0x147[6:4] = 1.
                        //----------------------------------------------------------------------
                        case 'X':
                            fmc216_boards_init_with_clkin_src(LMK_PLL1_CLKIN_EXTERNAL);
                        break;

                        //----------------------------------------------------------------------
                        // LMK04828 Distribution Mode (TI SNAS605 §9.4.5) — bypass BOTH PLLs;
                        // route external 200 MHz on CLKin1/Fin through the output dividers.
                        // DACCLK = 200 MHz (bypass), DCLKout10 = 100 MHz (÷2), SYSREF = 6.25 MHz.
                        // No PLL lock required; ideal fallback when PLL1 won't lock.
                        //----------------------------------------------------------------------
                        case 'B':
                            fmc216_boards_init_distribution_extref();
                        break;

                        //----------------------------------------------------------------------
                        // Detailed clock debug sequence and focused LMK/CPLD report
                        //----------------------------------------------------------------------
                        case 'C':
                            debug_clocks_fmc(nValue);
                        break;

                        //----------------------------------------------------------------------
                        // CLKin sweep: try CLKin0/1/2 manually as PLL1 reference and report
                        // which (if any) lets PLL1 lock.  Use this to isolate a dead on-board
                        // 100 MHz oscillator from a healthy LMK / divider configuration.
                        //----------------------------------------------------------------------
                        case 'J':
                            if (fmc0_detected == 1) {
                                iic_enable_fmc(FMC0);
                            } else if (fmc1_detected == 1) {
                                iic_enable_fmc(FMC1);
                            } else {
                                (void)xil_printf("J: no FMC detected — run F first.\r\n");
                                break;
                            }
                            fmc216_clks_spi_unlock();
                            lmk_clksrc_sweep_test();
                            fmc216_clks_spi_lock();
                        break;

                        //----------------------------------------------------------------------
                        // PLL1 deep diagnostic: RB_DAC motion, MAN_DAC/holdover, divider checks
                        //----------------------------------------------------------------------
                        case 'Q':
                            if (fmc0_detected == 1) {
                                iic_enable_fmc(FMC0);
                            } else if (fmc1_detected == 1) {
                                iic_enable_fmc(FMC1);
                            } else {
                                (void)xil_printf("Q: no FMC detected — run F first.\r\n");
                                break;
                            }
                            iic_set_fmc_spi4();
                            fmc216_clks_spi_unlock();
                            lmk_dump_pll1_debug();
                            fmc216_clks_spi_lock();
                        break;


                        //----------------------------------------------------------------------
                        // 'Go' : Write ramps generators, init the switch, enable all channels
                        // then set the PS output to enable data generation (loop)
                        //----------------------------------------------------------------------
                        case 'G':
                        	switch_jesd_init();
                        	pulse_ramp_all_set();
                        	pulse_set_ch_en (0xFFFFFFFF);
                        	set_ps_gpio_pulse_en(nValue); // 1 to run, 0 to stop
                        break;

                        //----------------------------------------------------------------------
                        // FMC216 analog outputs: 1E enables the amplifier banks and DAC
                        // TXENABLE lines, 0E mutes them (outputs go to midscale).
                        //----------------------------------------------------------------------
                        case 'E':
                            if (fmc0_detected == 1) {
                                iic_enable_fmc(FMC0);
                                fmc216_outputs_enable(FMC0, nValue);
                            }
                            if (fmc1_detected == 1) {
                                iic_enable_fmc(FMC1);
                                fmc216_outputs_enable(FMC1, nValue);
                            }
                            if ((fmc0_detected == 0) && (fmc1_detected == 0))
                                (void)xil_printf("E: no FMC detected — run F first.\r\n");
                        break;

                        //----------------------------------------------------------------------
                        // One-hot channel test: <n>O leaves only channel n ramping so you can
                        // identify which SMA it comes out of.  99O restores all channels.
                        //----------------------------------------------------------------------
                        case 'O':
                            switch_one_hot(nValue);
                        break;

                        //----------------------------------------------------------------------
                        // JESD link status: SYSREF capture, SYNC~ and per-lane ILA settings
                        //----------------------------------------------------------------------
                        case 'e':
                            if (fmc0_detected == 1)
                                jesd_link_status(FMC0);
#if JESD_HAS_FMC1
                            if (fmc1_detected == 1)
                                jesd_link_status(FMC1);
#endif
                            if ((fmc0_detected == 0) && (fmc1_detected == 0))
                                (void)xil_printf("e: no FMC detected — run F first.\r\n");
                        break;

                    }
                    nDigit = 0;
                }
            }
        }

        //----------------------------------------------------------------------
        // Print button state if it changes. Carry out user actions.
        // No de-bouncing but seems to be safe. (Delays in interrupt routine etc)
        //----------------------------------------------------------------------
        nRdata = Xil_In32(ADR_GPIO_BTN);
        g_nStateButtons = nRdata;
        Xil_Out32(ADR_GPIO_LED, nRdata);

        if (g_nStateButtons != nStateButtonsLast)
        {
           (void)xil_printf ("Buttons changed to %d\r\n", g_nStateButtons);

            // Add actions here
            if (g_nStateButtons == 0x1)     // Button 0 was pressed
            {
                xil_printf ("Button 1 \r\n");
            }
            nStateButtonsLast = g_nStateButtons;
        }
        //----------------------------------------------------------------------
        // Print switch state if it changed. Carry out user actions.
        //----------------------------------------------------------------------
        if (g_nStateSwitches != nStateSwitchesLast)
        {
           (void)xil_printf ("Switches changed to %d\r\n", g_nStateSwitches);

            //--------------------------------------------------------------
            // If SW1 is set then enable real messages
            //--------------------------------------------------------------
            if ((g_nStateSwitches & 0x2) == 2) {
                xil_printf ("Switch 2 \r\n");
            }
            //--------------------------------------------------------------
            // If SW0 is set then enable dummy messages
            //--------------------------------------------------------------
            else if ((g_nStateSwitches & 0x1) == 1){
                xil_printf ("Switch 1 \r\n");

            }
            else {
                xil_printf ("Switch ? \r\n");

            }
            nStateSwitchesLast = g_nStateSwitches;
        }
    }

    print("Exit!\n");
    cleanup_platform();
    return 0;
}
