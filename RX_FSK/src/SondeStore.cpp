#include <Arduino.h>
#include <SPIFFS.h>
#include <string.h>

#include "SondeStore.h"

#define STORE_PATH   "/lastsondes.txt"
#define FLUSH_MS     (5*60*1000UL)   /* at most one index write per 5 minutes */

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

/* ------------------------------------------------------------- track files */

const char *sondeTrackPath(const char *ser, char *buf, int buflen) {
  /* SPIFFS is a flat namespace with a 32 byte name limit, so the serial is
     part of the filename and anything that is not plainly a serial is
     dropped rather than escaped. */
  int w = 0;
  buf[w++] = '/'; buf[w++] = 't'; buf[w++] = 'r'; buf[w++] = 'k'; buf[w++] = '_';
  for (const char *p = ser; *p && w < buflen - 5; p++) {
    char c = *p;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
        (c >= 'a' && c <= 'z') || c == '-' || c == '_') buf[w++] = c;
  }
  if (w <= 5) { buf[0] = 0; return buf; }   /* nothing usable in the serial */
  strcpy(buf + w, ".csv");
  return buf;
}

/* One flash write per call: append everything the buffer holds. */
static void trackFlush(StoredSonde &e) {
  if (!e.nBuf) return;
  char path[40];
  sondeTrackPath(e.ser, path, sizeof(path));
  if (!path[0]) { e.nBuf = 0; return; }
  if (e.nPoints >= SONDESTORE_TRACK_MAX) { e.nBuf = 0; return; }

  File f = SPIFFS.open(path, e.nPoints ? FILE_APPEND : FILE_WRITE);
  if (!f) { Serial.printf("sondeStore: cannot open %s\n", path); return; }
  for (int i = 0; i < e.nBuf && e.nPoints < SONDESTORE_TRACK_MAX; i++) {
    f.printf("%.5f,%.5f,%.0f,%lu\n", e.buf[i].lat, e.buf[i].lon,
             e.buf[i].alt, (unsigned long)e.buf[i].t);
    e.nPoints++;
  }
  f.close();
  e.nBuf = 0;
  dirty = true;      /* nPoints changed, so the index is stale */
}

static void trackRemove(const char *ser) {
  char path[40];
  sondeTrackPath(ser, path, sizeof(path));
  if (path[0] && SPIFFS.exists(path)) SPIFFS.remove(path);
}

/* Track files whose entry is gone - dropped by age while the receiver was off,
   or left by an older firmware - would otherwise sit in flash forever. */
static void trackSweep() {
  File dir = SPIFFS.open("/");
  if (!dir) return;
  File f;
  int removed = 0;
  while ((f = dir.openNextFile())) {
    const char *name = f.name();
    /* SPIFFS returns names with and without the leading slash depending on
       the core version. */
    const char *base = (*name == '/') ? name + 1 : name;
    /* name() points into the File object, so take a copy before close() */
    char bcopy[40];
    strncpy(bcopy, base, sizeof(bcopy) - 1);
    bcopy[sizeof(bcopy) - 1] = 0;
    f.close();
    if (strncmp(bcopy, "trk_", 4) != 0) continue;
    char ser[12] = "";
    const char *dot = strrchr(bcopy, '.');
    int n = dot ? (int)(dot - bcopy - 4) : (int)strlen(bcopy + 4);
    if (n <= 0 || n >= (int)sizeof(ser)) continue;
    memcpy(ser, bcopy + 4, n);
    ser[n] = 0;
    if (findSer(ser) >= 0) continue;
    char path[48];
    snprintf(path, sizeof(path), "/%s", bcopy);
    if (SPIFFS.remove(path)) removed++;
  }
  dir.close();
  if (removed) Serial.printf("sondeStore: %d orphan track file(s) removed\n", removed);
}

/* ------------------------------------------------------------- sampling */

uint16_t sondeTrackInterval(float vs, float alt) {
  /* No altitude means no idea how close to the ground it is: sample slowly
     rather than filling flash at 1 Hz on a bad fix. */
  if (!(alt > 0)) return 60;
  if (!(vs < -0.5f)) return 60;        /* climbing, level, or unknown */
  if (alt > 2000) return 60;
  if (alt > 1000) return 30;
  if (alt >  500) return 15;
  if (alt >  250) return 5;
  return 1;
}

static void addPoint(StoredSonde &e, double lat, double lon, float alt,
                     uint32_t t, float vs) {
  if (!t) return;                       /* no GPS time: cannot space samples */
  if (lat == 0 && lon == 0) return;
  if (e.lastPtT && (t - e.lastPtT) < sondeTrackInterval(vs, alt)) return;
  if (e.nBuf >= SONDESTORE_BUF) trackFlush(e);
  if (e.nBuf >= SONDESTORE_BUF) return; /* flush failed; drop rather than spin */
  e.buf[e.nBuf].lat = (float)lat;
  e.buf[e.nBuf].lon = (float)lon;
  e.buf[e.nBuf].alt = alt;
  e.buf[e.nBuf].t   = t;
  e.nBuf++;
  e.lastPtT = t;
  if (e.nBuf >= SONDESTORE_BUF) trackFlush(e);
}

/* ------------------------------------------------------------- the index */

/* Drop anything older than the retention window. time==0 means "no GPS time
   known", which we cannot age out, so those are kept until pushed out. */
static void prune(uint32_t now) {
  if (now < 1600000000UL) return;    /* clock not set yet, cannot judge age */
  int w = 0;
  for (int i = 0; i < nStore; i++) {
    if (store[i].time && (now - store[i].time) > SONDESTORE_MAX_AGE) {
      trackRemove(store[i].ser);
      dirty = true;
      continue;
    }
    if (w != i) store[w] = store[i];
    w++;
  }
  nStore = w;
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
      trackFlush(store[i]);       /* do not lose its last points */
      trackRemove(store[i].ser);
    }
    memset(&store[i], 0, sizeof(store[i]));
    strncpy(store[i].ser, ser, sizeof(store[i].ser) - 1);
    trackRemove(ser);             /* a new flight, not a continuation */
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
  addPoint(store[i], lat, lon, alt, time, vs);
  dirty = true;
}

/* The map's Remove action arrives on the AsyncTCP task, and everything else
   here runs on the main loop. Compacting the array under a concurrent
   sondeStoreUpdate() let the loop task finish writing into an index that had
   just shifted - appending one sonde's track points to another sonde's file -
   and put two tasks inside SPIFFS at once. So the request is only recorded
   here and carried out by sondeStoreTick(). */
static char pendingRemove[12];
static volatile bool haveRemove = false;

int sondeStoreRemove(const char *ser) {
  if (!ser || !*ser) return 0;
  if (findSer(ser) < 0) return 0;
  strncpy(pendingRemove, ser, sizeof(pendingRemove) - 1);
  pendingRemove[sizeof(pendingRemove) - 1] = 0;
  haveRemove = true;
  return 1;
}

/* Main loop task only. */
static void applyRemove() {
  if (!haveRemove) return;
  haveRemove = false;
  int i = findSer(pendingRemove);
  if (i < 0) return;
  trackRemove(store[i].ser);
  for (int k = i; k + 1 < nStore; k++) store[k] = store[k + 1];
  nStore--;
  dirty = true;
  sondeStoreFlush(true);
}

void sondeStoreLoad() {
  nStore = 0;
  File f = SPIFFS.open(STORE_PATH, FILE_READ);
  if (!f) { trackSweep(); return; }
  char line[200];
  while (f.available() && nStore < SONDESTORE_MAX) {
    int n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    if (n < 5 || line[0] == '#') continue;
    StoredSonde e;
    memset(&e, 0, sizeof(e));
    char ser[12] = "", type[8] = "";
    double lat = 0, lon = 0;
    float alt = 0, freq = 0, vs = 0, hs = 0;
    unsigned long t = 0, fr = 0, pts = 0;
    /* ser;type;lat;lon;alt;freq;time;frames[;vs;hs[;points]]
       Files written before vs/hs existed stop after frames and read back with
       both speeds zero, so an upgrade does not discard the stored landings.
       Files written by the tail-in-the-index version have a "lat,lon,alt,t|..."
       string in the eleventh field; %lu reads the leading number, and the
       exists() check below throws that number away because no track file
       matches it. */
    if (sscanf(line, "%11[^;];%7[^;];%lf;%lf;%f;%f;%lu;%lu;%f;%f;%lu",
               ser, type, &lat, &lon, &alt, &freq, &t, &fr, &vs, &hs, &pts) < 7) continue;
    strncpy(e.ser, ser, sizeof(e.ser) - 1);
    strncpy(e.type, type, sizeof(e.type) - 1);
    e.lat = lat; e.lon = lon; e.alt = alt; e.freq = freq;
    e.vs = vs; e.hs = hs;
    e.time = (uint32_t)t; e.frames = (uint32_t)fr;
    e.nPoints = (pts > SONDESTORE_TRACK_MAX) ? 0 : (uint16_t)pts;
    char path[40];
    sondeTrackPath(e.ser, path, sizeof(path));
    if (!path[0] || !SPIFFS.exists(path)) e.nPoints = 0;
    e.lastPtT = e.time;
    store[nStore++] = e;
  }
  f.close();
  time_t now; time(&now);
  prune((uint32_t)now);
  trackSweep();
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
  f.println("# ser;type;lat;lon;alt;freq;time;frames;vs;hs;points");
  for (int i = 0; i < nStore; i++) {
    f.printf("%s;%s;%.6f;%.6f;%.0f;%.3f;%lu;%lu;%.1f;%.1f;%u\n",
             store[i].ser, store[i].type, store[i].lat, store[i].lon,
             store[i].alt, store[i].freq,
             (unsigned long)store[i].time, (unsigned long)store[i].frames,
             store[i].vs, store[i].hs, (unsigned)store[i].nPoints);
  }
  f.close();
  dirty = false;
  lastFlush = millis();
  Serial.printf("sondeStore: %d entries written\n", nStore);
}

/* A buffer only fills while the sonde is being heard. When one goes quiet its
   last few points would sit in RAM until the next reception that never comes,
   so they are written out here instead - one extra flash write per flight, at
   the moment the track stops changing. */
void sondeStoreTick() {
  applyRemove();
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck < 10000UL) return;
  lastCheck = millis();
  time_t now; time(&now);
  if ((uint32_t)now < 1600000000UL) return;   /* clock not set */
  for (int i = 0; i < nStore; i++) {
    if (!store[i].nBuf || !store[i].time) continue;
    if ((uint32_t)now - store[i].time < SONDESTORE_STALE_SEC) continue;
    Serial.printf("sondeStore: %s went stale, writing %d track point(s)\n",
                  store[i].ser, store[i].nBuf);
    trackFlush(store[i]);
    sondeStoreFlush(true);
    return;
  }
}
