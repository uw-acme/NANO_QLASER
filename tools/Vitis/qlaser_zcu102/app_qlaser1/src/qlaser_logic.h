//----------------------------------------------------------------------
// qlaser_logic.h
// FPGA logic: PS GPIO, pulse generator channels, JESD AXIS switch, register dump
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef QLASER_LOGIC_H
#define QLASER_LOGIC_H

#include "qlaser_common.h"

extern int g_nStateGpioOut;   // PS GPIO output shadow (output regs cannot be read back)

int set_bit(int nData, u8 nBit);
int clr_bit(int nData, u8 nBit);
void ps_gpio_bit_set(int nBit);
void ps_gpio_bit_clr(int nBit);
int toggle_bit(int nData, u8 nBit);
u8 get_bit(int nData, u8 nBit);
void gpo_toggle(int nBit, int nAddr);
void gpo_set(int nBit, int nAddr);
void gpo_clr(int nBit, int nAddr);
void print_regs(int nValue);
void pulse_wave_load(int nChannel, int nAddrStart, int nSize);
void pulse_defn_entry_set(int nEntry, int nStartTime, int nWaveAddr, int nWaveLen, int nScaleGain, int nScaleAddr, int nFlattop);
void pulse_defn_load(int nChannel);
void pulse_chsel_set(int nValue);
int pulse_chsel_get(void);
void pulse_ramp_set(int nChannel, int nRampRate);
void pulse_ramp_all_set(void);
void switch_jesd_set(int nDac, int nPulseChannel, int nInvert, int nZero);
void switch_jesd_clear(void);
void switch_jesd_init(void);
void switch_one_hot(int nChannel);
int pulse_rams_all_clear(void);
int pulse_channels_rams_test(int nChanValid);
void pulse_set_ch_en (int nChEnables);
void set_ps_gpio_pulse_en  (int nValue);

#endif // QLASER_LOGIC_H
