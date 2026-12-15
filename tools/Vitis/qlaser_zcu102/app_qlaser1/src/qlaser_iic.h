//----------------------------------------------------------------------
// qlaser_iic.h
// I2C access: ZCU102 PS IIC controllers, port expanders, FMC mux, FMC216 CPLD (SPI bridge to DACs/LMK), AD7291
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef QLASER_IIC_H
#define QLASER_IIC_H

#include "qlaser_common.h"

#include "xiicps.h"
#define IIC_0_DEVICE_ID     XPAR_XIICPS_0_DEVICE_ID
#define IIC_1_DEVICE_ID     XPAR_XIICPS_1_DEVICE_ID


//----------------------------------------------------------------------
// IIC device addresses
//----------------------------------------------------------------------
#define IIC_ADDR_ZCU_PORT_EXP_U61   0x0021
#define IIC_ADDR_ZCU_PORT_EXP_U97   0x0020
#define IIC_ADDR_ZCU_BUS_MUX        0x0075
// Device addresses on the Abaco FMC216 boards. Global address bits GA0 and GA1 are tied to '0' on ZCU102 board
#define IIC_ADDR_ABA_CPLD           0x001C
#define IIC_ADDR_ABA_EEPROM         0x0050
#define IIC_ADDR_ABA_VMON           0x002F

// IIC TCA6416A Port Expander register addresses
#define REG_PORT_EXP_IN0            0x0
#define REG_PORT_EXP_IN1            0x1
#define REG_PORT_EXP_OUT0           0x2
#define REG_PORT_EXP_OUT1           0x3
#define REG_PORT_EXP_POL0           0x4
#define REG_PORT_EXP_POL1           0x5
#define REG_PORT_EXP_CONFIG0        0x6
#define REG_PORT_EXP_CONFIG1        0x7

// Presence-detect bits in lower 2 bits of REG_PORT_EXP_CONFIG1
#define BIT_FMC_HPC0_PRSNT_M2C_B    0x01    // Bit 0 is presence detect for FMC0 (P10)
#define BIT_FMC_HPC1_PRSNT_M2C_B    0x02    // Bit 1 is presence detect for FMC1 (P11)

// IIC CPLD internal addresses
#define IIC_CPLD_REG_CMD        0x00    // Bits initiate SPI transfers to DACs and Clk (Write only)
#define     CPLD_CMD_WR_CLK         0x01    // Bit-0 triggers SPI xfer to LMK04828
#define     CPLD_CMD_WR_DAC0        0x02    // Bit-1 triggers SPI xfer to DAC0
#define     CPLD_CMD_WR_DAC1        0x04    // Bit-2 triggers SPI xfer to DAC1
#define     CPLD_CMD_WR_DAC2        0x08    // Bit-3 triggers SPI xfer to DAC2
#define     CPLD_CMD_WR_DAC3        0x10    // Bit-4 triggers SPI xfer to DAC3

#define IIC_CPLD_REG_CTRL       0x01    // Bit 5 -0 control various oscillator and DAC features, reset DACs and CLK
#define IIC_CPLD_REG_CTRL_DAC   0x02    // Bit 3-0 control DAC amp enables, 7-4 DAC sleep mode
#define IIC_CPLD_REG_EN_OUT     0x03    // Bit 3-0 DAC output enables, 5-4 SYNC controls
#define IIC_CPLD_REG_ALARM      0x04    // Bit 3-0 DAC alarms, 4 AD7291 alert, 6-5 GA[1:0] status
#define IIC_CPLD_REG_VERSION    0x05    // CPLD version (Read only)
#define IIC_CPLD_REG_SPI_0      0x06    // SPI byte 0 bits 7-0 last sent
#define IIC_CPLD_REG_SPI_1      0x07    // SPI byte 1
#define IIC_CPLD_REG_SPI_2      0x08    // SPI byte 2
#define IIC_CPLD_REG_SPI_3      0x09    // SPI byte 3 bits 31-24 first sent
#define IIC_CPLD_REG_SPI_RD_1   0x0E    // SPI byte readback upper bits 15-8 (Read only)
#define IIC_CPLD_REG_SPI_RD_0   0x0F    // SPI byte readback lower bits  7-0 (Read only)

// I2C controller instances (defined in qlaser_iic.c, initialised in main())
extern XIicPs IicPs0;
extern XIicPs IicPs1;
extern XIicPs_Config *IicConfig0;
extern XIicPs_Config *IicConfig1;

int iic_enable_fmc(int nFMC);
int iic_read_fmc_mux(void);
int iic_read_portexp_reg(int nDevAddr, int nRdReg);
int iic_write_portexp_reg(int nDevAddr, int nWrReg, int nWrData);
int is_present_fmc(int nFMC);
int iic_read_cpld_reg(int nReg);
int iic_write_cpld_reg(u8 nReg, u8 nData);
void iic_fmc_reset_dacs_and_clk(void);
int iic_write_dac_reg(int nDac, int nReg, int nData);
int iic_cpld_test(void);
int iic_read_reg_dac(int nDac, int nReg);
int iic_write_clk_reg(int nReg, int nData);
int iic_read_clk_reg(int nReg);
int iic_dacs_sleep(int nData);
void iic_set_fmc_spi4(void);
void iic_test_write_dacs_clk(void);
int iic_enable_fmc_temp(void);
int iic_read_fmc_temp(int nReg);

#endif // QLASER_IIC_H
