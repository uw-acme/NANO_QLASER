//----------------------------------------------------------------------
// qlaser_common.h
// Includes and CPU-bus address map shared by all app_qlaser1 modules.
// (Split out of app_qlaser1.c; content unchanged.)
//----------------------------------------------------------------------
#ifndef QLASER_COMMON_H
#define QLASER_COMMON_H

#include "xparameters.h"
#include <stdio.h>
#include <stdlib.h>
#include "sleep.h"
#include "stdbool.h"
#include "platform.h"
#include "xil_printf.h"
#include "xil_io.h"
#include "xuartps_hw.h"

#include "qlaser_fpga.h"
#include "jesd204c_ip.h"

//#include "qlaser_fpga_zc102.h"          // Constant definitions. Register addresses etc.

// Memory size on CPU bus
#define SIZERAM_PULSE_WAVE 2048         // Each memory address contains two waveform points
#define SIZERAM_PULSE_DEFN 1024         // Each entry consists of 4 32-bit words
#define PDEF_NUM_ENTRY     (SIZERAM_PULSE_DEFN/4)

#define ADR_BASE_GPIO_INT  XPAR_AXI_GPIO_INT_BASEADDR
#define ADR_GPIO_OUT       (ADR_BASE_GPIO_INT + 0x0)
#define ADR_GPIO_IN        (ADR_BASE_GPIO_INT + 0x8)


#define BIT_GPIO_PULSE_TRIGGER 	0
#define BIT_GPIO_PULSE_ENABLE 	1	// Enable the global pulse generator

// LED and Button
#define ADR_BASE_GPIO_LED_BTN   XPAR_AXI_GPIO_LED_BTN_BASEADDR
#define ADR_GPIO_LED       (ADR_BASE_GPIO_LED_BTN + 0x0)
#define ADR_GPIO_BTN       (ADR_BASE_GPIO_LED_BTN + 0x8)
//#define XGPIO_DATA_OFFSET     0x0   /**< Data register for 1st channel */
//#define XGPIO_TRI_OFFSET      0x4   /**< I/O direction reg for 1st channel */
//#define XGPIO_DATA2_OFFSET    0x8   /**< Data register for 2nd channel */
//#define XGPIO_TRI2_OFFSET     0xC   /**< I/O direction reg for 2nd channel */

// Addresses reached through CPUINT
#define ADR_BASE_CPUINT    XPAR_AXI_CPUINT_S00_AXI_BASEADDR    // from xparameters.h

// Main sub-block base addresses. ps_addr (17:16) are used to make four block selects.
#define ADR_BASE_DACS_DC    (ADR_BASE_CPUINT + 0x00000)
#define ADR_BASE_DACS_AC    (ADR_BASE_CPUINT + 0x10000)
#define ADR_BASE_MISC       (ADR_BASE_CPUINT + 0x20000)
#define ADR_BASE_SWITCH     (ADR_BASE_CPUINT + 0x30000)
//#define ADR_BASE_P2PMOD     (ADR_BASE_CPUINT + 0x30000)

// MISC block registers (32-bit word addresses)
#define ADR_MISC_VERSION    (ADR_BASE_MISC + 4*0x0000)
#define ADR_MISC_LEDS       (ADR_BASE_MISC + 4*0x0001)     // '1' sets LED on if corresponding bit in reg_leds_en is also set
#define ADR_MISC_LEDS_EN    (ADR_BASE_MISC + 4*0x0002)     // '1' allows CPU control of LEDs. '0' allows FPGA logic
#define ADR_MISC_DEBUG_CTRL (ADR_BASE_MISC + 4*0x0003)     // Select debug output from top level to pins
#define ADR_MISC_TRIGGER    (ADR_BASE_MISC + 4*0x0004)     // Generate trigger

// DAC DC block registers (32-bit word addresses)
#define C_ADDR_SPI0         (ADR_BASE_DACS_DC + 4*0x00000)
#define C_ADDR_SPI1         (ADR_BASE_DACS_DC + 4*0x00001)
#define C_ADDR_SPI2         (ADR_BASE_DACS_DC + 4*0x00002)
#define C_ADDR_SPI3         (ADR_BASE_DACS_DC + 4*0x00003)
#define C_ADDR_SPI_ALL      (ADR_BASE_DACS_DC + 4*0x00004)
#define C_ADDR_INTERNAL_REF (ADR_BASE_DACS_DC + 4*0x00005)
#define C_ADDR_POWER_ON     (ADR_BASE_DACS_DC + 4*0x00006)

// DAC DC block commands (sent to DAC)
#define C_CMD_DAC_DC_WR            0x3 
#define C_CMD_DAC_DC_INTERNAL_REF  0x8 
#define C_CMD_DAC_DC_POWER         0x4 

// DAC AC (Pulse) block sub-blocks.  
// Block contains 32 channels. Channels are accessed by first setting bit to '1' in the channel select reg. REG_CH_SEL)
#define ADR_BASE_PULSE_REGS     (ADR_BASE_DACS_AC + 0x4000)
#define ADR_PULSE_REG_SEQ_LEN   (ADR_BASE_PULSE_REGS + 4*0x00)
#define ADR_PULSE_REG_CHSEL     (ADR_BASE_PULSE_REGS + 4*0x01)    // Channel select for CPU writes. One bit per channel. Can have multiple bits set
#define ADR_PULSE_REG_CH_EN     (ADR_BASE_PULSE_REGS + 4*0x02)    // Channel enables. One bit per channel.
#define ADR_PULSE_REG_GSTATUS   (ADR_BASE_PULSE_REGS + 4*0x03)    // Global status bit-0 = busy, '1' if any ch running, bit-4 error set if any JESD channel is not sync'ed
#define ADR_PULSE_REG_CHSTATUS  (ADR_BASE_PULSE_REGS + 4*0x04)    // Channel JESD status. One bit per channel. Set if JESD not sync'ed.
#define ADR_PULSE_REG_TIMER     (ADR_BASE_PULSE_REGS + 4*0x05)    // Current timer count since trigger

// RAM base address
#define ADR_BASE_PULSE_WAVE     (ADR_BASE_DACS_AC + 0x0800)     // Either (512 x 32) for 1K table, or (2K x 32) for 4K tables
#define ADR_BASE_PULSE_DEFN     (ADR_BASE_DACS_AC + 0x0000)

#define ADR_PULSE_RAMP_RATE     (ADR_BASE_DACS_AC + 4*0x00)     // The 'ramp' arch of the pulse generator channel has one register to set the ramp increment rate
#define ADR_PULSE_RAMP_1234     (ADR_BASE_DACS_AC + 4*0x01)     // Read back 0x00001234
#define ADR_PULSE_RAMP_UNDEF    (ADR_BASE_DACS_AC + 4*0x02)     // Read back 0xCCCCCCCC

// Registers in the AXI-Stream switch block.
// Enables any pulse output 0-15 to be sent to any FMC0 DAC
// Enables any pulse output 16-31 to be sent to any FMC1 DAC
#define ADR_SW_MUX7_0           (ADR_BASE_SWITCH + 4*0x00)      // 8, 4-bit mux selects 
#define ADR_SW_MUX15_8          (ADR_BASE_SWITCH + 4*0x01)
#define ADR_SW_MUX23_16         (ADR_BASE_SWITCH + 4*0x02)
#define ADR_SW_MUX31_24         (ADR_BASE_SWITCH + 4*0x03)
#define ADR_SW_INV              (ADR_BASE_SWITCH + 4*0x04)      // Invert chN if bit N is set
#define ADR_SW_ZERO             (ADR_BASE_SWITCH + 4*0x05)      // Zero chN if bit N is set

#endif // QLASER_COMMON_H
