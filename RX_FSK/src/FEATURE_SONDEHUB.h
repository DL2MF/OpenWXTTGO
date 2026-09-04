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

/* Upload accounting, shown in the live map's System Health panel. A stalled
   uploader used to be invisible: frames were counted as decoded and silently
   discarded on the way out. */
struct ShStats {
  uint32_t offered;    /* frames handed to the uploader */
  uint32_t uploaded;   /* frames actually written to a request */
  uint32_t skipped;    /* frames the filters rejected (no fix, no serial, ...) */
  uint32_t dropped;    /* frames lost: queue full or no connection */
  uint32_t acks;       /* batches acknowledged by the server */
  uint32_t timeouts;   /* batches that never got an acknowledgement */
  uint32_t reconnects;
  uint8_t  queuemax;   /* high-water mark of the pending queue */
};
const struct ShStats *sondehubStats();
int sondehubState();
const char *sondehubStateName();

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

#endif
#endif
