/*
 * GPSTask.h
 * NMEA GPS receiver task (u-blox on Serial2).
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef GPSTask_h
#define GPSTask_h

#include "Display.h"   /* struct GpsPos / extern gpsPos */

/* Configures Serial2 according to sonde.config.gps_rxd / gps_txd and starts
 * the background task that keeps gpsPos up to date.
 * Does nothing if no GPS is configured (gps_rxd < 0). */
void initGPS();

/* Drains and prints whatever the GPS module currently sends (debug helper). */
void dumpGPS();

/* Last GGA/RMC sentence received, empty until the GPS delivers one. */
extern char lastnmea[101];

#endif
