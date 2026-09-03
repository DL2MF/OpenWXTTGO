/*
 * SondeStore.h
 * Last known position of recently decoded sondes, kept across a reboot.
 *
 * The table lives in RAM and is flushed to /lastsondes.txt at most every few
 * minutes, so a restart (or a power cut in the field) does not lose the
 * landing position of a sonde that was being tracked. Entries older than
 * SONDESTORE_MAX_AGE are dropped on load and on flush.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef SondeStore_h
#define SondeStore_h

#include <stdint.h>

#define SONDESTORE_MAX      16          /* entries kept */
#define SONDESTORE_MAX_AGE  (72*3600)   /* seconds; 72 h as requested */

/* A short tail of the track, so a restart still shows which way the sonde was
   going on its way down. Sampled rather than "the last N frames": ten
   consecutive frames can span ten seconds and show no direction at all,
   whereas one point per 30 s covers the last five minutes of the descent. */
#define SONDESTORE_TAIL      10         /* points kept per sonde */
#define SONDESTORE_TAIL_SEC  30         /* seconds between sampled points */
#define SONDESTORE_STALE_SEC 120        /* silence after which the tail is written */

struct TrackPt {
	float    lat, lon, alt;
	uint32_t t;
};

struct StoredSonde {
	char   ser[12];
	char   type[8];
	double lat, lon;
	float  alt;
	float  freq;
	float  vs;          /* vertical speed m/s at that position, 0 if unknown */
	float  hs;          /* horizontal speed m/s at that position, 0 if unknown */
	uint32_t time;      /* unix seconds of the last position */
	uint32_t frames;    /* receptions counted while it was tracked */
	TrackPt  tail[SONDESTORE_TAIL];  /* oldest first */
	uint8_t  nTail;
	uint8_t  tailSaved; /* 1 once this track has been written to flash */
	uint32_t lastTailT; /* time of the last sampled point */
};

/* Read /lastsondes.txt into RAM. Call once at startup, after SPIFFS.begin(). */
void sondeStoreLoad();

/* Remember the current position of one sonde (RAM only, cheap to call). */
void sondeStoreUpdate(const char *ser, const char *type, double lat, double lon,
                      float alt, float freq, uint32_t time, float vs, float hs);

/* Write the table back if it changed and the flush interval has elapsed.
 * Safe to call from loop() on every pass. */
void sondeStoreFlush(bool force = false);

/* Call from loop(). Writes the table once when a sonde has been silent for
   SONDESTORE_STALE_SEC - the moment its track stops changing - so the tail
   reaches flash without paying for it on every position update. */
void sondeStoreTick();

/* Read access for the JSON endpoint. Entries are newest first. */
int  sondeStoreCount();
const StoredSonde *sondeStoreEntry(int i);

/* Forget one entry (used by the map's remove action); returns 1 if removed. */
int  sondeStoreRemove(const char *ser);

#endif
