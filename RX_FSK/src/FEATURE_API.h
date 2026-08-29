/*
 * FEATURE_API.h
 * OpenWX telemetry upload and frequency import API (v1.0).
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef FEATURE_API_h
#define FEATURE_API_h

#include "../features.h"
#if FEATURE_API

#include <WiFi.h>
#include "Sonde.h"

/* Called once per main-loop pass: drains the server reply and triggers a
 * frequency import when one is due. */
void sondeapi_reply_handler(WiFiClient *client);

/* Sends one telemetry frame (opens/keeps a chunked HTTP POST alive). */
void sondeapi_send_data(WiFiClient *client, SondeInfo *s, struct st_sondeapi *conf);

/* Closes an open request when no frame was decoded. */
void sondeapi_finish_data(WiFiClient *client, SondeInfo *s, struct st_sondeapi *conf);

/* Requests the frequency list from the API server. */
void sondeapi_send_fimport(WiFiClient *client);

#endif
#endif
