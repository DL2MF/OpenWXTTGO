/*
 * FleetApi.h
 * Read-only receiver status API, in the shape the OpenWXSDR Fleet Monitor
 * polls (see fleetmon/poller.py and fleetmon/normalize.py):
 *
 *   GET /api/status    frames, active sondes, memory, uptime, version
 *   GET /api/health    radio + decoder + MQTT + SondeHub state
 *   GET /api/devices   one tile per receiver (the TTGO has exactly one)
 *   GET /api/sondes    every channel with a decoded serial
 *
 * Plus two the monitor's drawer proxies (freqs_mhz/power_db/noise_floor and
 * the frequency repository), and the stored-landing list used by the map:
 *
 *   GET /api/spectrum[?scan=1]      last RSSI sweep; scan=1 asks for a fresh one
 *   GET /api/frequency_repository   the scan list as detected/decoded channels
 *   GET /api/lastsondes             positions kept across a reboot
 *
 * The monitor treats a gateway as online when any one of these answers, so a
 * TTGO joins a fleet of full SDR gateways without changes on the monitor side.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef FleetApi_h
#define FleetApi_h

const char *createApiStatus();
const char *createApiSpectrum(int rescan);
const char *createApiFreqRepo();
const char *createApiLastSondes();
const char *createApiHealth();
const char *createApiDevices();
const char *createApiSondes();

#endif
