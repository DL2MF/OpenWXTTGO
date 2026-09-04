/*
 * Uplink.h
 * State and constants shared by the network telemetry uplinks
 * (SondeHub / OpenWX API).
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
#include "VersionInfo.h"

/* SH_LOC_OFF: never send position information to SondeHub
   SH_LOC_FIXED: send fixed position (if specified in config) to sondehub
   SH_LOC_CHASE: always activate chase mode and send GPS position (if available)
   SH_LOC_AUTO: if there is no valid GPS position, or GPS position < MIN_LOC_AUTO_DIST away from known fixed position: use FIXED mode
                otherwise, i.e. if there is a valid GPS position and (either no fixed position in config, or GPS position is far away from fixed position), use CHASE mode.
*/
// position reporting mode
enum { SH_LOC_OFF, SH_LOC_FIXED, SH_LOC_CHASE, SH_LOC_AUTO };
/* auto mode is chase if valid GPS position and (no fixed location entered OR valid GPS position and distance in lat/lon deg to fixed location > threshold) */
#define MIN_LOC_AUTO_DIST 200   /* meter */
#define SH_LOC_AUTO_IS_CHASE ( gpsPos.valid && ( (isnan(sonde.config.rxlat) || isnan(sonde.config.rxlon) ) ||  \
                               calcLatLonDist( gpsPos.lat, gpsPos.lon, sonde.config.rxlat, sonde.config.rxlon ) > MIN_LOC_AUTO_DIST ) )
extern float calcLatLonDist(float lat1, float lon1, float lat2, float lon2);

/* Callsign this station reports itself under. Set on the Station tab;
 * Sonde::checkConfig() seeds it from the MQTT client id or the mDNS name for
 * a config written before the setting existed, so this only falls back when
 * the config has not been read yet. Used by the uplinks and by live.json. */
static inline const char *stationCallsign() {
	const char *call = sonde.config.call;
	if (*call == 0) call = sonde.config.mqtt.id;
	if (*call == 0 || strcmp(call, "NOCALL") == 0) call = sonde.config.mdnsname;
	return call;
}

/* All defined in RX_FSK.ino */
extern boolean connected;
extern const char *sondeTypeStrSH[NSondeTypes];
/* DFM subtype names, indexed by enum DFMSubtype (defined in DFM.cpp) */
extern const char *dfmSubtypeLong[];

#if FEATURE_SONDEHUB || FEATURE_OPENWX
extern WiFiClient shclient;
extern WiFiClient apiclient;   /* OpenWX API - must not share shclient */
extern int apiImportInterval;
extern char apiImport;
extern unsigned long time_last_update;
#endif

#endif
