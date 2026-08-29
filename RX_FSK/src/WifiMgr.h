/*
 * WifiMgr.h
 * WiFi station/AP handling: scan, connect, the background state machine and
 * the services that are started once the network is up.
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef WifiMgr_h
#define WifiMgr_h

#include <WiFi.h>
#include "WifiState.h"

/* True while an IP connection is usable (set from the WiFi event handler). */
extern boolean connected;

/* Start or stop the network services (web server, mDNS, UDP, TNC, MQTT, uplinks). */
void enableNetwork(bool enable);

/* Arduino WiFi event callback, registered in setup(). */
void WiFiEvent(WiFiEvent_t event);

/* Blocking scan + connect used by mainState == ST_WIFISCAN. */
void loopWifiScan();

/* Non-blocking reconnect/AP-fallback state machine, called from loop(). */
void loopWifiBackground();

/* Leave the WiFi mode and enter the configured startup display mode. */
void initialMode();

#endif
