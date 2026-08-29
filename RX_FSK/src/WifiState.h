/*
 * WifiState.h
 * State of the WiFi connection state machine driven by loopWifiBackground().
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef WifiState_h
#define WifiState_h

enum t_wifi_state { WIFI_DISABLED, WIFI_SCAN, WIFI_CONNECT, WIFI_CONNECTED, WIFI_APMODE };

/* defined in RX_FSK.ino */
extern t_wifi_state wifi_state;

#endif
