/*
 * Uplink.h
 * State and constants shared by the network telemetry uplinks
 * (APRS/SondeHub/OpenWX-API).
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 * The variables declared here are still defined in RX_FSK.ino.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef Uplink_h
#define Uplink_h

#include <Arduino.h>
#include <WiFi.h>

#include "../features.h"
#include "Sonde.h"
#include "Display.h"   /* gpsPos, used by SH_LOC_AUTO_IS_CHASE */

/* SH_LOC_OFF: never send position information to SondeHub
   SH_LOC_FIXED: send fixed position (if specified in config) to sondehub
   SH_LOC_CHASE: always activate chase mode and send GPS position (if available)
   SH_LOC_AUTO: if there is no valid GPS position, or GPS position < MIN_LOC_AUTO_DIST away from known fixed position: use FIXED mode
                otherwise, i.e. if there is a valid GPS position and (either no fixed position in config, or GPS position is far away from fixed position), use CHASE mode.
*/
// same constants used for SondeHub and APRS
enum { SH_LOC_OFF, SH_LOC_FIXED, SH_LOC_CHASE, SH_LOC_AUTO };
/* auto mode is chase if valid GPS position and (no fixed location entered OR valid GPS position and distance in lat/lon deg to fixed location > threshold) */
#define MIN_LOC_AUTO_DIST 200   /* meter */
#define SH_LOC_AUTO_IS_CHASE ( gpsPos.valid && ( (isnan(sonde.config.rxlat) || isnan(sonde.config.rxlon) ) ||  \
                               calcLatLonDist( gpsPos.lat, gpsPos.lon, sonde.config.rxlat, sonde.config.rxlon ) > MIN_LOC_AUTO_DIST ) )
extern float calcLatLonDist(float lat1, float lon1, float lat2, float lon2);

/* All defined in RX_FSK.ino */
extern boolean connected;
extern const char *sondeTypeStrSH[NSondeTypes];
extern const char *dfmSubtypeStrSH[16];
extern const char *version_name;
extern const char *version_id;

#if FEATURE_SONDEHUB || FEATURE_OPENWX
extern WiFiClient shclient;
extern int shImportInterval;
extern char shImport;
extern unsigned long time_last_update;
#endif

#endif
