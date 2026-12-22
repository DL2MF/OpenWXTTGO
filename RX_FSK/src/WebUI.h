/*
 * WebUI.h
 * Async HTTP server: configuration UI, status/live JSON, KML/GPX export and
 * the SPIFFS file editor. Also owns the runtime tables read from SPIFFS
 * (channel list, WiFi list, config).
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef WebUI_h
#define WebUI_h

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

/* AsyncWebServer that turns a new connection away while the heap is short.
 * The stock accept handler news an AsyncWebServerRequest unconditionally; with
 * seven parallel browser requests on a 50 kB board that new threw bad_alloc
 * in the async_tcp task and the receiver rebooted. A refused connection costs
 * the browser one retry, a reboot costs the WiFi link. */
class GuardedWebServer : public AsyncWebServer {
public:
  explicit GuardedWebServer(uint16_t port);
};
extern GuardedWebServer server;

#define MAX_WIFI 10

/* Known WiFi networks, read from /networks.txt by setupWifiList(). */
extern int nNetworks;
extern struct WifiNetwork {
  String id;
  String pw;
} networks[MAX_WIFI];

/* Read /qrg.txt into sonde's channel list. Only safe while the rx task is
 * not decoding: at boot, or through applyChannelListReload(). */
void setupChannelList();
/* Set by the QRG page after it wrote /qrg.txt; loop() then rebuilds the
 * channel list with the rx task parked (applyChannelListReload() in
 * RX_FSK.ino). The web task must not rebuild it itself: addSonde() frees
 * the decoder's per-channel data while the rx task may be writing it. */
extern volatile bool channelListReloadPending;
void applyChannelListReload();
/* Read /networks.txt into networks[]. */
void setupWifiList();
/* Read /config.txt into sonde.config (via config_list[]). */
void setupConfigData();

/* (Re-)register all HTTP routes and start the server. */
void SetupAsyncServer();

/* Shared form/JSON buffer. One request is rendered at a time (all handlers run
 * on the AsyncTCP task), and the response is copied before send() returns. */
/* Shared buffer for every generated form and JSON body. It is static DRAM,
 * and the ESP32 static segment is a hard linker limit: at the old 38912 the
 * link overflows dram0_0_seg even before BLE is added. 16 kB is still about
 * three times the largest body this firmware actually produces (config form
 * ~5 kB; QRG form 1480 bytes at 20 channels), and the builders that scale
 * with the channel list stop at MESSAGE_BUFSZ - RESERVE rather than running
 * past the end. Override at build time if you need a bigger one. */
#ifndef MESSAGE_BUFSZ
#define MESSAGE_BUFSZ 16384
#endif
extern char message[MESSAGE_BUFSZ];

/* millis() deadline after which loop() reboots; 0 = no reboot pending.
 * The control page sets this instead of calling ESP.restart() from the
 * AsyncTCP callback, which would kill the task before the reply is sent. */
extern unsigned long pendingReboot;

/* Lookup helpers for the WiFi list. */
int fetchWifiIndex(const char *id);
const char *fetchWifiSSID(int i);
const char *fetchWifiPw(int i);

#endif
