#include <Arduino.h>
#include <SPIFFS.h>
#include <string.h>

#include "SondeStore.h"

#define STORE_PATH   "/lastsondes.txt"
#define FLUSH_MS     (5*60*1000UL)   /* at most one write per 5 minutes */

static StoredSonde store[SONDESTORE_MAX];
static int nStore = 0;
static bool dirty = false;
static unsigned long lastFlush = 0;

int sondeStoreCount() { return nStore; }
const StoredSonde *sondeStoreEntry(int i) {
  return (i >= 0 && i < nStore) ? &store[i] : NULL;
}

static int findSer(const char *ser) {
  for (int i = 0; i < nStore; i++)
    if (strcmp(store[i].ser, ser) == 0) return i;
  return -1;
}

/* Drop anything older than the retention window. time==0 means "no GPS time
   known", which we cannot age out, so those are kept until pushed out. */
static void prune(uint32_t now) {
  if (now < 1600000000UL) return;    /* clock not set yet, cannot judge age */
  int w = 0;
  for (int i = 0; i < nStore; i++) {
    if (store[i].time && (now - store[i].time) > SONDESTORE_MAX_AGE) { dirty = true; continue; }
    if (w != i) store[w] = store[i];
    w++;
  }
  nStore = w;
}

/* Append one sampled point to the tail. Called on every position update but
   only keeps a point every SONDESTORE_TAIL_SEC, so the ten slots cover the
   last few minutes of flight rather than the last ten frames. */
static void addTailPt(StoredSonde &e, double lat, double lon, float alt, uint32_t t) {
  if (!t) return;                       /* no GPS time: cannot space samples */
  if (lat == 0 && lon == 0) return;
  if (e.nTail && (t - e.lastTailT) < SONDESTORE_TAIL_SEC) return;
  if (e.nTail >= SONDESTORE_TAIL) {
    memmove(&e.tail[0], &e.tail[1], (SONDESTORE_TAIL - 1) * sizeof(TrackPt));
    e.nTail = SONDESTORE_TAIL - 1;
  }
  e.tail[e.nTail].lat = (float)lat;
  e.tail[e.nTail].lon = (float)lon;
  e.tail[e.nTail].alt = alt;
  e.tail[e.nTail].t   = t;
  e.nTail++;
  e.lastTailT = t;
  e.tailSaved = 0;                      /* track moved again, needs rewriting */
}

void sondeStoreUpdate(const char *ser, const char *type, double lat, double lon,
                      float alt, float freq, uint32_t time, float vs, float hs) {
  if (!ser || !*ser) return;
  int i = findSer(ser);
  if (i < 0) {
    if (nStore < SONDESTORE_MAX) i = nStore++;
    else {
      /* replace the oldest entry */
      i = 0;
      for (int k = 1; k < nStore; k++) if (store[k].time < store[i].time) i = k;
    }
    memset(&store[i], 0, sizeof(store[i]));
    strncpy(store[i].ser, ser, sizeof(store[i].ser) - 1);
  }
  strncpy(store[i].type, type ? type : "", sizeof(store[i].type) - 1);
  store[i].lat = lat;
  store[i].lon = lon;
  store[i].alt = alt;
  store[i].freq = freq;
  store[i].vs = vs;
  store[i].hs = hs;
  if (time) store[i].time = time;
  store[i].frames++;
  addTailPt(store[i], lat, lon, alt, time);
  dirty = true;
}

int sondeStoreRemove(const char *ser) {
  int i = findSer(ser);
  if (i < 0) return 0;
  for (int k = i; k + 1 < nStore; k++) store[k] = store[k + 1];
  nStore--;
  dirty = true;
  sondeStoreFlush(true);
  return 1;
}

/* Pointer to field n (0-based) of a ';'-separated line, NULL if absent. */
static const char *nthField(const char *line, int n) {
  while (n > 0 && line) {
    line = strchr(line, ';');
    if (line) line++;
    n--;
  }
  return (line && *line) ? line : NULL;
}

/* "lat,lon,alt,t|lat,lon,alt,t|..." - written by sondeStoreFlush. */
static void parseTail(StoredSonde &e, const char *p) {
  e.nTail = 0;
  while (p && *p && e.nTail < SONDESTORE_TAIL) {
    float la = 0, lo = 0, al = 0;
    unsigned long tt = 0;
    if (sscanf(p, "%f,%f,%f,%lu", &la, &lo, &al, &tt) == 4) {
      e.tail[e.nTail].lat = la;
      e.tail[e.nTail].lon = lo;
      e.tail[e.nTail].alt = al;
      e.tail[e.nTail].t   = (uint32_t)tt;
      e.nTail++;
      e.lastTailT = (uint32_t)tt;
    }
    p = strchr(p, '|');
    if (p) p++;
  }
}

void sondeStoreLoad() {
  nStore = 0;
  File f = SPIFFS.open(STORE_PATH, FILE_READ);
  if (!f) return;
  char line[640];
  while (f.available() && nStore < SONDESTORE_MAX) {
    int n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    if (n < 5 || line[0] == '#') continue;
    StoredSonde e;
    memset(&e, 0, sizeof(e));
    char ser[12] = "", type[8] = "";
    double lat = 0, lon = 0;
    float alt = 0, freq = 0, vs = 0, hs = 0;
    unsigned long t = 0, fr = 0;
    /* ser;type;lat;lon;alt;freq;time;frames[;vs;hs]
       Files written before vs/hs existed stop after frames and read back with
       both speeds zero, so an upgrade does not discard the stored landings. */
    if (sscanf(line, "%11[^;];%7[^;];%lf;%lf;%f;%f;%lu;%lu;%f;%f",
               ser, type, &lat, &lon, &alt, &freq, &t, &fr, &vs, &hs) < 7) continue;
    strncpy(e.ser, ser, sizeof(e.ser) - 1);
    strncpy(e.type, type, sizeof(e.type) - 1);
    e.lat = lat; e.lon = lon; e.alt = alt; e.freq = freq;
    e.vs = vs; e.hs = hs;
    e.time = (uint32_t)t; e.frames = (uint32_t)fr;
    parseTail(e, nthField(line, 10));
    e.tailSaved = 1;                    /* came from flash, already stored */
    store[nStore++] = e;
  }
  f.close();
  time_t now; time(&now);
  prune((uint32_t)now);
  dirty = false;
  lastFlush = millis();
  Serial.printf("sondeStore: %d entries loaded\n", nStore);
}

void sondeStoreFlush(bool force) {
  if (!dirty) return;
  if (!force && (millis() - lastFlush) < FLUSH_MS) return;
  time_t now; time(&now);
  prune((uint32_t)now);

  File f = SPIFFS.open(STORE_PATH, FILE_WRITE);
  if (!f) { Serial.println("sondeStore: cannot open " STORE_PATH); return; }
  f.println("# ser;type;lat;lon;alt;freq;time;frames;vs;hs;tail");
  for (int i = 0; i < nStore; i++) {
    f.printf("%s;%s;%.6f;%.6f;%.0f;%.3f;%lu;%lu;%.1f;%.1f;",
             store[i].ser, store[i].type, store[i].lat, store[i].lon,
             store[i].alt, store[i].freq,
             (unsigned long)store[i].time, (unsigned long)store[i].frames,
             store[i].vs, store[i].hs);
    for (int k = 0; k < store[i].nTail; k++)
      f.printf("%s%.5f,%.5f,%.0f,%lu", k ? "|" : "",
               store[i].tail[k].lat, store[i].tail[k].lon,
               store[i].tail[k].alt, (unsigned long)store[i].tail[k].t);
    f.println();
    store[i].tailSaved = 1;
  }
  f.close();
  dirty = false;
  lastFlush = millis();
  Serial.printf("sondeStore: %d entries written\n", nStore);
}

/* One write per track, at the moment the track stops changing: when a sonde
   with an unsaved tail has been silent for SONDESTORE_STALE_SEC, the tail is
   final and worth the flash cycle. Nothing is written while sondes are live. */
void sondeStoreTick() {
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck < 10000UL) return;
  lastCheck = millis();
  if (!dirty) return;
  time_t now; time(&now);
  if ((uint32_t)now < 1600000000UL) return;   /* clock not set */
  for (int i = 0; i < nStore; i++) {
    if (store[i].tailSaved || !store[i].nTail || !store[i].time) continue;
    if ((uint32_t)now - store[i].time < SONDESTORE_STALE_SEC) continue;
    Serial.printf("sondeStore: %s went stale, writing %d track points\n",
                  store[i].ser, store[i].nTail);
    sondeStoreFlush(true);                    /* marks every tail as saved */
    return;
  }
}
