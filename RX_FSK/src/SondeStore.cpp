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

void sondeStoreLoad() {
  nStore = 0;
  File f = SPIFFS.open(STORE_PATH, FILE_READ);
  if (!f) return;
  char line[160];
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
  f.println("# ser;type;lat;lon;alt;freq;time;frames;vs;hs");
  for (int i = 0; i < nStore; i++) {
    f.printf("%s;%s;%.6f;%.6f;%.0f;%.3f;%lu;%lu;%.1f;%.1f\n",
             store[i].ser, store[i].type, store[i].lat, store[i].lon,
             store[i].alt, store[i].freq,
             (unsigned long)store[i].time, (unsigned long)store[i].frames,
             store[i].vs, store[i].hs);
  }
  f.close();
  dirty = false;
  lastFlush = millis();
  Serial.printf("sondeStore: %d entries written\n", nStore);
}
