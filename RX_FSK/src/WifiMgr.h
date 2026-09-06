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

/* Shut WiFi and every network service down for good, and hand the memory back.
   BLE needs about 47 kB of heap that this receiver does not have while WiFi,
   the async web server and MQTT are running - with all of them up, free heap
   sits between 9 and 18 kB and both the WebUI and the BLE stack start failing
   allocations. There is no reconnect after this: config.wifi is cleared so the
   background state machine stays out, and a reboot brings the network back. */
void shutdownNetworkForBle();

/* Keep the WiFi driver from ever starting, for the boot-time BLE start.
   restartNetworkAfterBle() undoes this one too. */
void suppressNetworkForBle();

/* Undo it. config.wifi is restored from what shutdownNetworkForBle() saved and
   the background state machine is put back into WIFI_DISABLED, from which it
   rescans and reconnects on its own; enableNetwork(true) then runs as usual
   from the connect event. SetupAsyncServer() begins with server.reset(), so
   re-registering the routes does not accumulate handlers. */
void restartNetworkAfterBle();

/* Arduino WiFi event callback, registered in setup(). */
void WiFiEvent(WiFiEvent_t event);

/* Blocking scan + connect used by mainState == ST_WIFISCAN. */
void loopWifiScan();

/* Non-blocking reconnect/AP-fallback state machine, called from loop(). */
void loopWifiBackground();

/* Leave the WiFi mode and enter the configured startup display mode. */
void initialMode();

#endif
