/*
 * MySondy.h
 * MySondy Go v4.1 protocol (Mirko Dalmonte IZ4PNN et al.), as spoken by the
 * MySondy mobile app and by desktop tools such as mysondyalert.py.
 *
 * The protocol core here is transport independent: MySondy.cpp drives it over
 * the USB serial port, MySondyBLE.cpp over a Nordic UART BLE service.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef MySondy_h
#define MySondy_h

#include <stddef.h>
#include "../features.h"

#if FEATURE_MYSONDY

/* The VER field of every protocol line. The apps read it as the MySondy
   firmware version they are talking to, not as a product name, so it reports
   the protocol level this implementation follows. The receiver identifies
   itself in MYCALL and in the WebUI. */
#define MYSONDY_VER "4.1"

/* The VER field actually sent: mysondy.ver from config.txt, MYSONDY_VER if
   that is empty. */
const char *mysondyVer();

/* Longest line is the serial "3/..." settings string. */
#define MYSONDY_LINEBUF 320

/* --- protocol core, shared by every transport ------------------------- */

/* Build the periodic status line: "0/..." when nothing is being received,
   "2/..." when a sonde is decoding but has no position yet, "1/..." with a
   position. Returns the length written. */
int mysondyStatusLine(char *buf, size_t n);

/* Build the "3/..." reply to the "?" command. The serial variant carries four
   extra fields (LCDON/BLUON/COM/BAUD) that the BLE variant does not. */
int mysondySettingsLine(char *buf, size_t n, bool serial);

/* Receive state. The API document says serial and BLE "can work
   simultaneously or singly", so each transport keeps its own framing buffer
   rather than sharing one across two tasks. Zero-initialise before first use. */
struct MySondyRx {
  char buf[192];
  int  len;
  int  serial;      /* 1 on the USB port, 0 over BLE - see mysondySettingsLine */
  char reply[MYSONDY_LINEBUF];
};

/* Handle the text between "o{" and "}o". reply/replyLen receive a response
   when the command produces one ("?"); reply[0] is 0 otherwise. `serial` picks
   which "3/..." variant the "?" command answers with - they differ. */
void mysondyCommand(char *body, char *reply, size_t replyLen, bool serial);

/* Feed one received byte; a complete o{...}o frame is dispatched. Returns a
   reply to send back, or NULL. */
const char *mysondyFeed(struct MySondyRx *ctx, char c);

/* --- serial transport -------------------------------------------------- */

/* Takes over the USB port when config.mysondy.active is set: UART0 is stopped
   (which silences every Serial.print in the firmware at the driver level,
   because HardwareSerial::end() nulls the port handle) and UART1 is remapped
   onto GPIO1/GPIO3, the pins the USB bridge is wired to. */
void mysondySetup();
void mysondyLoop();

/* Hand the Bluetooth controller's DRAM back when BLE will not be started.
   Call once, before mysondyBleSetup(). */
void mysondyBleReleaseUnusedMemory();

#else
#define mysondySetup() do {} while (0)
#define mysondyLoop() do {} while (0)
#define mysondyBleReleaseUnusedMemory() do {} while (0)
#endif

#if FEATURE_MYSONDY && FEATURE_MYSONDY_BLE
void mysondyBleSetup();
void mysondyBleLoop();

/* Called from loop(). BLE and the WiFi stack do not fit in this ESP32's RAM
   at the same time, so BLE does not start at boot: the WebUI and MQTT run for
   mysondy.bledelay seconds first - long enough to change your mind and set
   mysondy.ble=0 - and then the network is shut down and BLE starts with the
   whole heap to itself. A reboot puts the network back. */
void mysondyBleTakeover();

/* True while the BLE stack is up and advertising - drives the display icon. */
bool mysondyBleActive();

/* Runtime on/off from the WebUI header. Turning it off also stops the stack
   and brings WiFi back if BLE had already taken over. */
void mysondyBleSetEnabled(bool on);

/* Called from setup() before anything brings WiFi up. Starts BLE straight
   away, on a pristine heap, if the previous run rebooted specifically to do
   that. See MySondyBLE.cpp for why the reboot is needed. */
void mysondyBleBootDirect();

/* True once the boot-time release of the Bluetooth controller DRAM has run,
   which happens when mysondy.ble was 0 at boot. The release is one-way, so
   from then on BLE cannot start until the next reboot however the setting is
   changed. */
extern bool btMemReleased;
#else
#define mysondyBleSetup() do {} while (0)
#define mysondyBleLoop() do {} while (0)
#define mysondyBleTakeover() do {} while (0)
#define mysondyBleActive() false
#define mysondyBleSetEnabled(x) do {} while (0)
#define mysondyBleBootDirect() do {} while (0)
#endif

#endif
