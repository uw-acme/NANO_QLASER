//----------------------------------------------------------------------
// qlaser_jesd.h
// Xilinx JESD204C IP (8b10b TX) configuration, PHY reset and link status
// (Split out of app_qlaser1.c; function bodies unchanged.)
//----------------------------------------------------------------------
#ifndef QLASER_JESD_H
#define QLASER_JESD_H

#include "qlaser_common.h"

void set_jesd_ip_subclass(int nFMC, int nSubClass);
void set_jesd_ip_8B10B_cfg(int nFMC);
void set_jesd_ip_lane_en     (int nFMC, int nEnables);
void set_jesd_ip_test_mode   (int nFMC);
void set_jesd_ip_sysref      (int nFMC);
void set_jesd_ip_ctrl_irq (int nFMC);
void set_jesd_ip_tx_ila_cfg0 (int nFMC);
void set_jesd_ip_tx_ila_cfg1 (int nFMC);
void set_jesd_ip_tx_ila_cfg2 (int nFMC);
void set_jesd_ip_tx_ila_cfg3 (int nFMC);
void set_jesd_ip_tx_ila_cfg4 (int nFMC);
void set_jesd_ip_tx_ila_lid  (int nFMC);
void set_jesd_ip_tx_gt       (int nFMC);
void xil_jesd_ip_init(int nFMC);
void jesd_link_status(int nFMC);
void jesd_tx_phy_reset_pulse(void);
int  jesd_tx_wait_reset_done(unsigned wait_mask, int max_ms);   /* 0 = done, -1 = timeout */

#endif // QLASER_JESD_H
