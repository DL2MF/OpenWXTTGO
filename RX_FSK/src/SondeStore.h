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
};

/* Read /lastsondes.txt into RAM. Call once at startup, after SPIFFS.begin(). */
void sondeStoreLoad();

/* Remember the current position of one sonde (RAM only, cheap to call). */
void sondeStoreUpdate(const char *ser, const char *type, double lat, double lon,
                      float alt, float freq, uint32_t time, float vs, float hs);

/* Write the table back if it changed and the flush interval has elapsed.
 * Safe to call from loop() on every pass. */
void sondeStoreFlush(bool force = false);

/* Read access for the JSON endpoint. Entries are newest first. */
int  sondeStoreCount();
const StoredSonde *sondeStoreEntry(int i);

/* Forget one entry (used by the map's remove action); returns 1 if removed. */
int  sondeStoreRemove(const char *ser);

#endif
