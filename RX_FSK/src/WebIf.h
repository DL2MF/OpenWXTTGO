/*
 * WebIf.h
 * Async HTTP server: configuration UI, status/live JSON, KML/GPX export and
 * the SPIFFS file editor. Also owns the runtime tables read from SPIFFS
 * (channel list, WiFi list, config).
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef WebIf_h
#define WebIf_h

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

#define MAX_WIFI 10

/* Known WiFi networks, read from /networks.txt by setupWifiList(). */
extern int nNetworks;
extern struct WifiNetwork {
  String id;
  String pw;
} networks[MAX_WIFI];

/* Read /qrg.txt into sonde's channel list. */
void setupChannelList();
/* Read /networks.txt into networks[]. */
void setupWifiList();
/* Read /config.txt into sonde.config (via config_list[]). */
void setupConfigData();

/* (Re-)register all HTTP routes and start the server. */
void SetupAsyncServer();

/* Lookup helpers for the WiFi list. */
int fetchWifiIndex(const char *id);
const char *fetchWifiSSID(int i);
const char *fetchWifiPw(int i);
const char *fetchWifiPw(const char *id);

#endif
