/*
 * FEATURE_SONDEHUB.h
 * SondeHub v2 telemetry upload and frequency import.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef FEATURE_SONDEHUB_h
#define FEATURE_SONDEHUB_h

#include "../features.h"
#if FEATURE_SONDEHUB

#include <WiFi.h>
#include "Sonde.h"

/* Uploads receiver station metadata (position, antenna, software version). */
void sondehub_station_update(WiFiClient *client, struct st_sondehub *conf);

/* Called once per main-loop pass: drains the server reply and triggers a
 * frequency import when one is due. */
void sondehub_reply_handler(WiFiClient *client);

/* Sends one telemetry frame (opens/keeps a chunked HTTP PUT alive). */
void sondehub_send_data(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf);

/* Closes an open request when no frame was decoded. */
void sondehub_finish_data(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf);

/* Requests the frequency list from the SondeHub server. */
void sondehub_send_fimport(WiFiClient *client);

#endif
#endif
