/*
 * SondeStore.h
 * Last known position of recently decoded sondes, kept across a reboot, and
 * the flight track behind each one.
 *
 * Two files per concern. /lastsondes.txt is the index: one line per sonde with
 * its last position, flushed at most every few minutes, so a restart (or a
 * power cut in the field) does not lose the landing position of a sonde that
 * was being tracked. The track itself lives in /trk_<serial>.csv, appended a
 * buffer at a time, because a flight is far too much data to rewrite whole on
 * every update. Entries older than SONDESTORE_MAX_AGE are dropped on load and
 * on flush, and their track file goes with them.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef SondeStore_h
#define SondeStore_h

#include <stdint.h>

#define SONDESTORE_MAX      16          /* entries kept */
#define SONDESTORE_MAX_AGE  (72*3600)   /* seconds; 72 h as requested */

/* Points are buffered in RAM and appended to the track file a bufferful at a
   time: one flash write per buffer instead of one per point. Ten points is
   ten minutes of climb, ten seconds of the final descent. */
#define SONDESTORE_BUF       10
/* Ceiling per track file. A normal flight samples a little over 200 points
   under the rules below, so this only bites on a sonde heard far longer than
   one flight - a ground station, or a balloon that never burst. */
#define SONDESTORE_TRACK_MAX 500
/* Silence after which a track is final and its buffer is written out. */
#define SONDESTORE_STALE_SEC 120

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
	TrackPt  buf[SONDESTORE_BUF];  /* points not yet written, oldest first */
	uint8_t  nBuf;
	uint16_t nPoints;   /* points already in /trk_<ser>.csv */
	uint32_t lastPtT;   /* time of the last sampled point */
};

/* How often to sample, from where the sonde is and which way it is going.
   A climb needs one point a minute to draw; the last 250 m of a descent is
   where a track stops being a picture and starts being a search area, so it
   is sampled every second. */
uint16_t sondeTrackInterval(float vs, float alt);

/* Read /lastsondes.txt into RAM. Call once at startup, after SPIFFS.begin(). */
void sondeStoreLoad();

/* Remember the current position of one sonde. Cheap: appends to a RAM buffer
   and writes to flash only when that buffer is full. */
void sondeStoreUpdate(const char *ser, const char *type, double lat, double lon,
                      float alt, float freq, uint32_t time, float vs, float hs);

/* Write the index back if it changed and the flush interval has elapsed.
 * Safe to call from loop() on every pass. */
void sondeStoreFlush(bool force = false);

/* Call from loop(). Writes out the buffer of a sonde that has been silent for
   SONDESTORE_STALE_SEC - the moment its track stops changing - so the last
   points reach flash without waiting for a buffer that will never fill. */
void sondeStoreTick();

/* Read access for the JSON endpoint. Entries are newest first. */
int  sondeStoreCount();
const StoredSonde *sondeStoreEntry(int i);

/* Path of one sonde's track file, "" if the serial is unusable. The buffer
   must hold at least 32 bytes. */
const char *sondeTrackPath(const char *ser, char *buf, int buflen);

/* Ask for one entry and its track to be forgotten (the map's remove action).
   Safe to call from any task: the entry is dropped by the next
   sondeStoreTick() on the main loop, not here. Returns 1 if the serial was
   in the store when asked. */
int  sondeStoreRemove(const char *ser);

#endif
