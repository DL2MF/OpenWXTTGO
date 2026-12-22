// Configuration flags for including/excluding fuctionality from the compiled binary
// set flag to 0 for exclude/1 for include

/* data feed to sondehubv2 */
/* needs about 4k4 code, 200b data, 200b stack, 200b heap */
#define FEATURE_SONDEHUB 1

#define FEATURE_OPENWX 1
#define FEATURE_MQTT 1
#define FEATURE_API 1
#define FEATURE_AWTRIX 1

/* MySondy Go v4.1 protocol.
   FEATURE_MYSONDY is the protocol plus the serial transport, which takes over
   the USB port at 9600 baud when mysondy.active=1 (about 3 kB of code).
   FEATURE_MYSONDY_BLE additionally serves it over BLE. It needs the
   NimBLE-Arduino library at version 1.4.x, installed separately (Arduino IDE:
   Manage Libraries, "NimBLE-Arduino" by h2zero; PlatformIO: lib_deps +=
   h2zero/NimBLE-Arduino@^1.4.2). Do NOT use the 2.x line: it targets ESP32
   core 3.x and changes the callback API MySondyBLE.cpp is written against.
   The Bluedroid stack bundled
   with the ESP32 core does NOT fit: it adds 717 kB, which is 109% of the
   1.875 MB app partition. NimBLE fits: the PlatformIO build with BLE is about
   1.43 MB. Free heap while decoding is only around 75 kB and fragmented, so
   watch it when adding BLE features.
*/
#define FEATURE_MYSONDY 1
#define FEATURE_MYSONDY_BLE 1

/* The Arduino IDE only links a library if a sketch file includes its header
   on a path the preprocessor actually takes. MySondyBLE.cpp checks for the
   header with __has_include first, which hides it from that scan, so name it
   here. Only when BLE is on: a build without BLE must not need NimBLE. */
#if FEATURE_MYSONDY && FEATURE_MYSONDY_BLE
#include <NimBLEDevice.h>
#endif

#define FEATURE_RS92 1

/* M5Stack Core2 and Core Basic/Gray support: autodetection, their wiring,
   the backlight rails and the inverted panels. 0 builds a TTGO-only
   firmware and saves 840 bytes of flash. */
#define FEATURE_M5 1

/* Most recent version support fonts in a dedicated flash parition "fonts".
   This is incomabtible (in terms of code and flash layout) to previous versions.
   If LEGACY_FONTS_IN_CODEBIN is sets, fonts are also included in the bin image.
   This maintains compatibility for OTA with previous versions (in which case the
   bin image fonts will be used as before).
   The code automatically uses fonts in flash partition if that exists, otherwise
   fonts in code.
   The flash partition fonts support latin15 codeset (instead of 7bit ascii).
   Also, it is easier to use different fonts :) just flash the font partition w/ something else...
   This option will likely be removed post-master1.0
*/
#define LEGACY_FONTS_IN_CODEBIN 1
