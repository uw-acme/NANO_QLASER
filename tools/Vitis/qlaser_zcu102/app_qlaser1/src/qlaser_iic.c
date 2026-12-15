//----------------------------------------------------------------------
// qlaser_iic.c
// I2C access: ZCU102 PS IIC controllers, port expanders, FMC mux, FMC216 CPLD (SPI bridge to DACs/LMK), AD7291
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



//----------------------------------------------------------------------
// Global variables for I2C controller instances
//----------------------------------------------------------------------
XIicPs IicPs0;
XIicPs IicPs1;
XIicPs_Config *IicConfig0;
XIicPs_Config *IicConfig1;


//---------------------------------------------------------
// Set the I2C mux to connect the ZCU102 IIC_1 bus to the Abaco
// FMC boards. The mux is also on the IIC_1 bus 
// FMC_0 requires setting bit-0. FMC_1 requires setting bit-1
//---------------------------------------------------------
int iic_enable_fmc(int nFMC)
{
    int nStatusIic;
    u8  MsgWr[2];


    if (nFMC == 0)
        MsgWr[0] = (u8)0x01; // FMC_0 requires setting bit-0. FMC_1 requires setting bit-1
    else if (nFMC == 1)
        MsgWr[0] = (u8)0x02;
    else {
        xil_printf ("iic_enable_fmc(%d) invalid FMC connector. Must be 0 or 1\r\n", nFMC);
        return XST_FAILURE;
    }

    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }

    nStatusIic = XIicPs_MasterSendPolled(&IicPs1, &MsgWr[0], 1, IIC_ADDR_ZCU_BUS_MUX);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail config ZCU IIC mux for access to FMC %d\r\n", nFMC);
        return XST_FAILURE;
    } else {
        xil_printf("Selected FMC %d\r\n", nFMC);
        return XST_SUCCESS;
    }
}


//---------------------------------------------------------
// Read the contents of the IIC_1 mux control register.
// Should be 0x1 or 0
// FMC boards. The mux is also on the IIC_1 bus 
// FMC_0 requires setting bit-0. FMC_1 requires setting bit-1
//---------------------------------------------------------
int iic_read_fmc_mux()
{
    int nStatusIic;
    u8  MsgRd[2];

    // Read back
    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }
    MsgRd[0] =  0xCC;
    nStatusIic = XIicPs_MasterRecvPolled(&IicPs1, &MsgRd[0], 1, IIC_ADDR_ZCU_BUS_MUX);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail read ZCU IIC mux\r\n");
        return -1;
    }
    else {
        xil_printf("Read mux = 0x%02X : ", MsgRd[0]);
        if (MsgRd[0] == 0x01) 
            xil_printf ("Access enabled to FMC_0\r\n"); 
        else if (MsgRd[0] == 0x02) 
            xil_printf ("Access enabled to FMC_1\r\n"); 
        else if (MsgRd[0] == 0x03) 
            xil_printf ("Access enabled to FMC_0 and FMC_1\r\n"); 
        else  
            xil_printf ("Unexpected setting\r\n"); 
        return MsgRd[0];
    }
}


//---------------------------------------------------------
// To read the port expander
// Following the successful acknowledgment of the address byte, the bus controller sends a command byte, which
// is stored in the control register in the TCA6416A. Three bits of this data byte state the operation (read or write)
// and the internal registers (input, output, polarity inversion, or configuration) that will be affected. This register can
// be written or read through the I2C bus.
//
// The command byte is sent only during a write transmission.
//
// The last bit of the target address defines the operation (read or write) to be performed. A high (1) selects a read
// operation, while a low (0) selects a write operation.
//---------------------------------------------------------
int iic_read_portexp_reg(int nDevAddr, int nRdReg)
{
    int nStatusIic;
    u8  MsgRd[2];
    u8  MsgWr[2];

    //xil_printf("iic_read_portexp_reg(%d, %d)\r\n", nDevAddr, nRdReg);

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs0)) {
        /* NOP */
    }
    // Read Port Expander reg ZCU102 board
    // Write the command byte with the read register address.
    MsgWr[0] = (u8)nRdReg; // Port Expander reg address

    nStatusIic  = XIicPs_MasterSendPolled(&IicPs0, &MsgWr[0], 1, nDevAddr);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail to set Port Exp address %d , status  0x%04X\r\n", nRdReg, nStatusIic);
        return XST_FAILURE;
    }
    else { // Read back data
        MsgRd[0] =  0xCC;
        nStatusIic = XIicPs_MasterRecvPolled(&IicPs0, &MsgRd[0], 1, nDevAddr);

        if (nStatusIic != XST_SUCCESS) {
            xil_printf("Fail to read Port Exp register %d, status 0x%04X\r\n", nRdReg, nStatusIic);
            return XST_FAILURE;
        }
        else {
            xil_printf("Read PortExp[%d] = 0x%02X\r\n", nRdReg, MsgRd[0]);
            return MsgRd[0];
        }
    }
}


//---------------------------------------------------------
// To write the port expander
// Following the successful acknowledgment of the address byte, the bus controller sends a command byte, which
// is stored in the control register in the TCA6416A. Three bits of this data byte state the operation (read or write)
// and the internal registers (input, output, polarity inversion, or configuration) that will be affected. 
// This register can be written or read through the I2C bus.
//
// The command byte is sent only during a write transmission.
//
// The last bit of the target address defines the operation (read or write) to be performed. A high (1) selects a read
// operation, while a low (0) selects a write operation.
//---------------------------------------------------------
int iic_write_portexp_reg(int nDevAddr, int nWrReg, int nWrData)
{
    int     nStatusIic;
    u8      MsgWr[2];
    bool    bNoisy = true;

    xil_printf("iic_write_portexp_reg(%d, %d, 0x%04X)\r\n", nDevAddr, nWrReg, nWrData);

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs0)) {
        /* NOP */
    }
    // Write Port Expander reg ZCU102 board
    // Write the command byte with the write register address.
    MsgWr[0] = (u8)nWrReg; // Port Expander reg address
    MsgWr[1] = (u8)nWrData; // Port Expander reg data

    nStatusIic  = XIicPs_MasterSendPolled(&IicPs0, &MsgWr[0], 2, nDevAddr);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail to set Port Exp address %d to 0x%02X, status  0x%04X\r\n", nWrReg, nWrData, nStatusIic);
        return XST_FAILURE;
    }
    else {
        if (bNoisy == true)
            xil_printf("Wrote 0x%02X to Port Exp address %d, status  0x%04X\r\n",nWrData, nWrReg,  nStatusIic);
        return XST_SUCCESS;
    }
}


//---------------------------------------------------------
// Read the IIC-0 port expander U97 on the ZCU102 board to
// see if FMC0 and FMC1 have boards plugged in. 
// U97-P10 is for FMC0
// U97-P11 is for FMC1
// The ZCU102 has pullups on these signals.
// The FMC216 DAC boards tie these connector pins to ground.
// Therefore a '0' means 'Board Present'
// Register 1 in the TCA6416A port expander U97 is used to read the level
//---------------------------------------------------------
int is_present_fmc(int nFMC)
{  
    int     nRdata = 0;
    bool    bNoisy = TRUE;

    nRdata = iic_read_portexp_reg(IIC_ADDR_ZCU_PORT_EXP_U97, REG_PORT_EXP_IN1);

    if (nFMC == 0) {
        if ((nRdata & BIT_FMC_HPC0_PRSNT_M2C_B) == 0) {
            if (bNoisy == TRUE)
                xil_printf("FMC0 is present\r\n");
            return 1;
        }
        else {
            if (bNoisy == TRUE)
                xil_printf("FMC0 board is not present\r\n");
            return 0;
        }
    }


    else if (nFMC == 1) {
        if ((nRdata & BIT_FMC_HPC1_PRSNT_M2C_B) == 0) {
            if (bNoisy == TRUE)
                xil_printf("FMC1 is present\r\n");
            return 1;
        }
        else {
            if (bNoisy == TRUE)
                xil_printf("FMC1 board is not present\r\n");
            return 0;
        }
    }
    else
    {
        xil_printf("Invalid FMC board number\r\n");
        return -1;
    }

}


//---------------------------------------------------------
// Read the contents of a CPLD register
//---------------------------------------------------------
int iic_read_cpld_reg(int nReg)
{
    int     nStatusIic;
    u8      MsgRd[2];
    u8      MsgWr[2];
    bool    bNoisy = false;


    if (bNoisy == TRUE)
        xil_printf("iic_read_cpld_reg(%d)\r\n", nReg);

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }
    // Read CPLD reg on an attached Abaco FMC216 board 
    // First write the address.
    MsgWr[0] = (u8)nReg; // CPLD reg

    nStatusIic  = XIicPs_MasterSendPolled(&IicPs1, &MsgWr[0], 1, IIC_ADDR_ABA_CPLD);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("*** Fail to set CPLD address %d , status  0x%04X\r\n", nReg, nStatusIic);
        return XST_FAILURE;
    }
    else { // Read back data
        MsgRd[0] =  0xCC;
        nStatusIic = XIicPs_MasterRecvPolled(&IicPs1, &MsgRd[0], 1, IIC_ADDR_ABA_CPLD);

        if (nStatusIic != XST_SUCCESS) {
            xil_printf("*** Fail to read CPLD register %d, status 0x%04X\r\n", nReg, nStatusIic);
            return XST_FAILURE;
        }
        else {
            if (bNoisy == true)
                xil_printf("Read CPLD[%d] = 0x%02X\r\n", nReg, MsgRd[0]);
            return MsgRd[0];
        }
    }
}

                         
//---------------------------------------------------------
// Write data to a CPLD register
//---------------------------------------------------------
int iic_write_cpld_reg(u8 nReg, u8 nData)
{
    int     nStatusIic;
    u8      MsgWr[2];
    bool    bNoisy = false;

    // Load transmit buffer
    MsgWr[0] = (u8)nReg;    // CPLD reg address
    MsgWr[1] = (u8)nData;   // CPLD reg data

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }
    nStatusIic  = XIicPs_MasterSendPolled(&IicPs1, &MsgWr[0], 2, IIC_ADDR_ABA_CPLD);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Failed to write CPLD address %d, to 0x%02X,  status  0x%04X\r\n", nReg, nData, nStatusIic);
        return XST_FAILURE;
    }
    else {
        if (bNoisy == true)
            xil_printf("Wrote 0x%02X to CPLD address %d, status  0x%04X\r\n",nData, nReg,  nStatusIic);
        return XST_SUCCESS;
    }
}


//---------------------------------------------------------
// Reset DACs and clock chip on the CURRENTLY SELECTED 
// FMC216 board using the CPLD REG_CTRL bits.
// Write the register to 0x08 then 0x07
//---------------------------------------------------------
void iic_fmc_reset_dacs_and_clk()
{
    iic_write_cpld_reg(IIC_CPLD_REG_CTRL, 0x08);
    iic_write_cpld_reg(IIC_CPLD_REG_CTRL, 0x07);
}


//---------------------------------------------------------
// Write 16-bit data to a FMC216 DAC register
// 
// The 32-bit SPI message is written into four registers on the CPLD
// then the CPLD command register is written with a bit to 
// select the target device.
// The 32-bit message starts with an 8-bit all zero word,
// then R/W bit 1=read, 0=write,
// followed by a 7 bit address and then 16 bits of data
//---------------------------------------------------------
int iic_write_dac_reg(int nDac, int nReg, int nData)
{
    int nStatusIic      = XST_SUCCESS;
    u8 nSpiCommand      = (u8)nReg & 0x7F;       // 7-bit DAC register address
    u8 nSpiDataUpper    = (u8)((nData >> 8) & 0xFF);
    u8 nSpiDataLower    = (u8)(nData & 0xFF);

    // Write SPI word into the four CPLD SPI data registers
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_3, 0x00);           // SPI message 31:24
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_2, nSpiCommand);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_1, nSpiDataUpper);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_0, nSpiDataLower);  // SPI message  7:0

    // Trigger SPI write by setting a bit in the CPLD command register 
    if      (nDac == 0)
        nStatusIic  = iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC0) ;
    else if (nDac == 1)
        nStatusIic  = iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC1);
    else if (nDac == 2)
        nStatusIic  = iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC2);
    else if (nDac == 3)
        nStatusIic  = iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC3);
    else {
        xil_printf("iic_write_dac() illegal DAC number %d. Must be 0-3\r\n", nDac);
        return XST_FAILURE;
    }
    return nStatusIic;
}


//---------------------------------------------------------
// Write/Readback some CPLD registers
//#define IIC_CPLD_REG_CTRL       0x01    // Bit 5 -0 control various oscillator and DAC features
//#define IIC_CPLD_REG_CTRL_DAC   0x02    // Bit 3-0 control DAC amp enables, 7-4 DAC sleep mode
//#define IIC_CPLD_REG_EN_OUT     0x03    // Bit 3-0 DAC output enables, 5-4 SYNC controls
//#define IIC_CPLD_REG_ALARM      0x04    // Bit 3-0 DAC alarms, 4 AD7291 alert, 6-5 GA[1:0] status
//#define IIC_CPLD_REG_VERSION    0x05    // CPLD version (Read only)
//---------------------------------------------------------
int iic_cpld_test()
{
    int nStatusIic      = XST_SUCCESS;
    int nReadData       = 0;
    int nExpVersion     = 0x11;

    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_CTRL);
    xil_printf("iic_cpld_test(0x01     CTRL)  0x%02X\r\n", nReadData);


    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_CTRL_DAC);
    xil_printf("iic_cpld_test(0x02 CTRL_DAC)  0x%02X\r\n", nReadData);


    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_EN_OUT);
    xil_printf("iic_cpld_test(0x03   EN_OUT)  0x%02X\r\n", nReadData);

    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_ALARM);
    xil_printf("iic_cpld_test(0x04    ALARM)  0x%02X\r\n", nReadData);


    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_VERSION);
    if (nReadData == nExpVersion)
        xil_printf("iic_cpld_test(0x05  VERSION)  0x%02X  PASS\r\n", nReadData);
    else
        xil_printf("iic_cpld_test(0x05  VERSION)  0x%02X  FAIL****\r\n", nReadData);
        

    /*
    // Write SPI word into CPLD SPI registers
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_0, 0x06);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_1, 0x07);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_2, 0x08);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_3, 0x09);

    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_SPI_0);
    if (nReadData == nExpData0)
        xil_printf("iic_cpld_test(0) PASS 0x%02X\r\n", nReadData);
    else
        xil_printf("iic_cpld_test(0) FAIL 0x%02X  ****\r\n", nReadData);
        
    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_SPI_1);
    if (nReadData == nExpData1)
        xil_printf("iic_cpld_test(1) PASS 0x%02X\r\n", nReadData);
    else
        xil_printf("iic_cpld_test(1) FAIL 0x%02X  ****\r\n", nReadData);

    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_SPI_2);
    if (nReadData == nExpData2)
        xil_printf("iic_cpld_test(2) PASS 0x%02X\r\n", nReadData);
    else
        xil_printf("iic_cpld_test(2) FAIL 0x%02X  ****\r\n", nReadData);

    nReadData = iic_read_cpld_reg(IIC_CPLD_REG_SPI_3);
    if (nReadData == nExpData3)
        xil_printf("iic_cpld_test(3) PASS 0x%02X\r\n", nReadData);
    else
        xil_printf("iic_cpld_test(3) FAIL 0x%02X  ****\r\n", nReadData);
*/
    return nStatusIic;
}


//---------------------------------------------------------
// Read 16-bit data from a FMC216 DAC register
// 
// The 32-bit SPI message is written into four registers on the CPLD
// then the CPLD command register is written with a bit to 
// select the target device.
// The 32-bit message starts with an 8-bit all zero word,
// then R/W bit 1=read, 0=write,
// followed by a 7 bit address and then 16 bits of dummy data.
// Two CPLD registers will contain the data that was read.
//---------------------------------------------------------
int iic_read_reg_dac(int nDac, int nReg)
{
    int nReadData       = 0xCCCC;
    u8 nSpiCommand      = (u8)((nReg & 0x7F) | 0x80);       // DAC register address, R/W_n = 1

    // Write SPI word into CPLD registers
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_3, 0x00);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_2, nSpiCommand);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_1, 0x00);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_0, 0x00);

    // Trigger SPI read by setting a bit 
    if      (nDac == 0)
        iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC0) ;
    else if (nDac == 1)
        iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC1);
    else if (nDac == 2)
        iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC2);
    else if (nDac == 3)
        iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_DAC3);
    else {
        xil_printf("iic_write_dac() illegal DAC number %d. Must be 0-3\r\n", nDac);
        return 0x5555;
    }

    // Read DAC data from the two CPLD registers
    nReadData  = iic_read_cpld_reg(IIC_CPLD_REG_SPI_RD_0) << 8;         // Upper bits
    nReadData  = nReadData + iic_read_cpld_reg(IIC_CPLD_REG_SPI_RD_1);  // Lower bits

    return nReadData;
}


//---------------------------------------------------------
// Write 8-bit data to a FMC216 LMK04828 clock chip register
// 
// The 32-bit SPI message is written into four registers on the CPLD
// then the CPLD command register is written with a bit to 
// select the target device.
// The 32-bit message starts with an 8-bit all zero dummy word,
// then R/W bit 1=read, 0=write,
// w1 and w0 bits , both zero,
// followed by a 13 bit address and then 8 bits of data
//---------------------------------------------------------
int iic_write_clk_reg(int nReg, int nData)
{
    int nStatusIic      = XST_SUCCESS;
    int nSpiAddr        = nReg & 0x1FFF;       // A12-A0 Register address
    u8  nSpiCmdUpper    = (u8)(nSpiAddr >> 8); 
    u8  nSpiCmdLower    = (u8)(nSpiAddr & 0xFF); 
    u8  nSpiData        = (u8)(nData & 0xFF);

    //(void)xil_printf("nReg          = 0x%04X\r\n", nReg);
    //(void)xil_printf("nSpiAddr      = 0x%04X\r\n", nSpiAddr);
    //(void)xil_printf("nSpiCmdUpper  = 0x%02X\r\n", nSpiCmdUpper);
    //(void)xil_printf("nSpiCmdLower  = 0x%02X\r\n", nSpiCmdLower);
    //(void)xil_printf("nSpiData      = 0x%02X\r\n", nSpiData);

    // Write SPI word into CPLD registers
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_3, 0x00);           // SPI message 31:24
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_2, nSpiCmdUpper);   // SPI message 23:16  r/w, w[1:0], addr[12:8]
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_1, nSpiCmdLower);   // SPI message 15:8   addr[7:0]
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_0, nSpiData);       // SPI message  7:0   d[7:0]

    // Trigger SPI write by setting a bit 
    nStatusIic  = iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_CLK) ;

    lmk_dbg_emit_wr(nReg, nData);

    return nStatusIic;
}


//---------------------------------------------------------
// Read 8-bit data from a FMC216 Clock chip register
// 
// The 32-bit SPI message is written into four registers on the CPLD
// then the CPLD command register is written with a bit to 
// select the target device.
// The 32-bit message starts with an 8-bit all zero word,
// then R/W bit 1=read, 0=write,
// w1 and w0 bits , both zero,
// followed by a 13 bit address and then 8 bits of dummy data
// One CPLD register will contain the data that was read.
//---------------------------------------------------------
int iic_read_clk_reg(int nReg)
{
    int nReadData       = 0xCC;
    int nSpiAddr        = nReg & 0x1FFF;       // A12-A0 Register address
    u8  nSpiCmdUpper    = (u8)((nSpiAddr >> 8) | 0x80);
    u8  nSpiCmdLower    = (u8)(nSpiAddr & 0xFF);

    // Write SPI word into CPLD registers
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_3, 0x00);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_2, nSpiCmdUpper);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_1, nSpiCmdLower);
    iic_write_cpld_reg(IIC_CPLD_REG_SPI_0, 0x00);

    // Trigger SPI read by setting a bit 
    iic_write_cpld_reg(IIC_CPLD_REG_CMD, CPLD_CMD_WR_CLK) ;

    // Read 8-bit data from the CPLD register
    nReadData  = iic_read_cpld_reg(IIC_CPLD_REG_SPI_RD_0) << 8;
    nReadData  = nReadData + iic_read_cpld_reg(IIC_CPLD_REG_SPI_RD_1);

    return nReadData;
}


//---------------------------------------------------------
// Bit 0 ‘0’ Disables output amplifiers for DAC Channels 0,1,2, and 3
//       ‘1’ Enables output amplifiers for DAC Channels 0,1,2, and 3
// Bit 1, channels 7-4
// Bit 2, channels 11-8
// Bit 3, channels 15-12
// Bit 4, '1'  Places DAC0 in sleep mode
// Bit 5, '1'  Places DAC1 in sleep mode
// Bit 6, '1'  Places DAC2 in sleep mode
// Bit 7, '1'  Places DAC3 in sleep mode
//---------------------------------------------------------
int iic_dacs_sleep(int nData)
{
    int nStatusIic      = XST_SUCCESS;

    // Write SPI word into CPLD registers
    nStatusIic = iic_write_cpld_reg(IIC_CPLD_REG_CTRL_DAC, (u8)(nData & 0xFF));

    return nStatusIic;
}

//---------------------------------------------------------
// Write to the DACs and the Clock generator on the
// selected FMC board to set their SPI interfaces to 4-wire
// mode so that registers can be read.
//---------------------------------------------------------
void iic_set_fmc_spi4()
{
    int nDac    = 0;
    int nWdata  = 0xCC;

    (void)xil_printf("iic_set_fmc_spi4()\r\n");

    // Set all four DAC chips to 4-wire SPI mode
    // Set bit7 (sif4_ena) to '1' in register config02
    nWdata = 0x0080;
    for (nDac = 0; nDac < 4 ; nDac++) {
        iic_write_dac_reg(nDac, 0x0002, nWdata);
        (void)xil_printf("DAC%d SPI set to 4-wire mode\r\n", nDac);
    }

    // Set bit4 (SPI_3WIRE_DIS) to '1' in reg0
    nWdata = 0x0010;
    iic_write_clk_reg(0x0000, nWdata);
    (void)xil_printf("Set LMK04821 SPI set to 4-wire mode  reg_0x000 to 0x%02X\r\n", nWdata);

    // Set PLL1_LD_MUX (reg_0x15F[7:3]) to 7 (SPI_Readback)
    // Set PLL1_LD_TYPE reg_0x15F[2:0]) to 3 (default: Push pull to CPLD. 06=Open drain output to CPLD)
    nWdata = (0x07 << 3) + 0x03;
    iic_write_clk_reg(0x015F, nWdata);
    (void)xil_printf("Set LMK04821 SPI output on PLL1_LD   reg_0x15F to 0x%02X\r\n", nWdata);

    (void)xil_printf("\r\n");
}

//---------------------------------------------------------
// Write to the DACs and the Clock generator on the
// selected FMC board to set their SPI interfaces to 4-wire
// mode so that registers can be read.
//---------------------------------------------------------
void iic_test_write_dacs_clk()
{
    int nDac    = 0;
    int nWdata  = 0x0;

    (void)xil_printf("iic_test_write_dacs_clk()\r\n");

    // Set all four DAC chips alarm reg config4
    nWdata = 0x1230;
    for (nDac = 0; nDac < 4 ; nDac++) {
        iic_write_dac_reg(nDac, ADR_CONFIG_4, (nWdata + nDac));
        (void)xil_printf("DAC%d config04 set to 0x123%d\r\n", nDac, nDac);
    }

    // Set reg 0x101 ADR_REG_LMK_DCLK0_DDLY to 0x44
    nWdata = 0x0044;
    iic_write_clk_reg(ADR_REG_LMK_DCLK0_DDLY, nWdata);
    (void)xil_printf("Set LMK04821 ADR_REG_LMK_DCLK0_DDLY to 0x%02X\r\n", nWdata);

    // Read back all four DAC chips alarm reg config4
    nWdata = 0x1230;
    for (nDac = 0; nDac < 4 ; nDac++) {
        if (iic_read_reg_dac(nDac, ADR_CONFIG_4) == (nWdata + nDac))
            (void)xil_printf("DAC%d config04 set to 0x123%d  PASS\r\n", nDac, nDac);
        else
            (void)xil_printf("DAC%d config04 set to 0x123%d  **** FAIL ****\r\n", nDac, nDac);
    }

    // Readback 0x101 ADR_REG_LMK_DCLK0_DDLY
    nWdata = 0x0044;
    if (iic_read_clk_reg(ADR_REG_LMK_DCLK0_DDLY) == nWdata)
        (void)xil_printf("Set LMK04821 ADR_REG_LMK_DCLK0_DDLY to 0x%02X PASS\r\n", nWdata);
    else
        (void)xil_printf("Set LMK04821 ADR_REG_LMK_DCLK0_DDLY to 0x%02X  **** FAIL ****\r\n", nWdata);

    (void)xil_printf("\r\n");
}


//---------------------------------------------------------
// Enable AD7291 temperature measurements
//---------------------------------------------------------
int iic_enable_fmc_temp()
{
    int nStatusIic;
    u8  MsgWr[3];

    xil_printf("iic_enable_fmc_temp()\r\n");

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }

    // First write the address pointer register followed by 16-bit data.
    MsgWr[0] = (u8)0x00;  // Select the command reg
    MsgWr[1] = (u8)0x00;  // Set MSB[15:8]
    MsgWr[2] = (u8)0x80;  // Set bit 7, TSENSE enable

    nStatusIic  = XIicPs_MasterSendPolled(&IicPs1, &MsgWr[0], 3, IIC_ADDR_ABA_VMON);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail to set AD7291 address %d , status  0x%04X\r\n", 0, nStatusIic);
        return XST_FAILURE;
    }
    else

        return XST_SUCCESS;
}


//---------------------------------------------------------
// Read the contents of a AD7291 temperature register
//---------------------------------------------------------
int iic_read_fmc_temp(int nReg)
{
    int nStatusIic;
    u8  MsgRd[2];
    u8  MsgWr[2];
    int nTemp = 0;

    xil_printf("iic_read_fmc_temp(%d)\r\n", nReg);

    // Wait for bus to be free
    while (XIicPs_BusIsBusy(&IicPs1)) {
        /* NOP */
    }
    // Read  temperature register
    // First write the address
    MsgWr[0] = (u8)nReg; //

    nStatusIic  = XIicPs_MasterSendPolled(&IicPs1, &MsgWr[0], 1, IIC_ADDR_ABA_VMON);

    if (nStatusIic != XST_SUCCESS) {
        xil_printf("Fail to set AD7291 address %d , status  0x%04X\r\n", nReg, nStatusIic);
        return XST_FAILURE;
    }
    else { // Read back data
        MsgRd[0] =  0xCC;
        MsgRd[1] =  0xCC;

        nStatusIic = XIicPs_MasterRecvPolled(&IicPs1, &MsgRd[0], 2, IIC_ADDR_ABA_VMON);

        if (nStatusIic != XST_SUCCESS) {
            xil_printf("Fail to read VMON register %d, status 0x%04X\r\n", nReg, nStatusIic);
            return XST_FAILURE;
        }
        else {
            nTemp = (MsgRd[0] << 8) + MsgRd[1];
            xil_printf("Read VMON[%d] = 0x%04X\r\n", nReg, nTemp);
            return nTemp;
        }
    }
}
