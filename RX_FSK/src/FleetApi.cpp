#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "FleetApi.h"
#include "../features.h"
#include "Sonde.h"
#include "Display.h"
#include "DFM.h"
#include "VersionInfo.h"
#include "JsonUtil.h"
#include "WebUI.h"
#include "Uplink.h"

extern char message[];
extern unsigned long totalFrames;
extern const char *ephtxt[];
extern int ephstate;
#if FEATURE_MQTT
extern boolean mqttEnabled;
#endif
extern boolean connected;

/* An ISO-8601 UTC timestamp, the format the monitor's parse_iso_epoch() wants.
   Returns an empty string when the time is not plausible (no fix yet). */
static const char *isoTime(uint32_t t, char *buf, size_t buflen) {
  if (t < 1600000000UL) { *buf = 0; return buf; }   /* before 2020: not set */
  time_t tt = (time_t)t;
  struct tm tm;
  gmtime_r(&tt, &tm);
  strftime(buf, buflen, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

/* Channels that are enabled, and those currently decoding a sonde. */
static void countSondes(int *active, int *withId) {
  int a = 0, w = 0;
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    SondeInfo *si = &sonde.sondeList[i];
    if (!si->active) continue;
    if (si->lastState == 1) a++;
    if (si->d.validID) w++;
  }
  if (active) *active = a;
  if (withId) *withId = w;
}

const char *createApiStatus() {
  char *ptr = message;
  int active = 0, withId = 0;
  countSondes(&active, &withId);

  uint32_t heapFree = ESP.getFreeHeap();
  uint32_t heapTotal = ESP.getHeapSize();
  float usedPct = heapTotal ? (100.0f * (heapTotal - heapFree) / heapTotal) : 0.0f;

  char jbuf[96];
  snprintf(jbuf, sizeof(jbuf), "%s %s", version_name, version_id);
  char esc[192];

  /* cpu_percent is deliberately absent: the ESP32 has no comparable load
     figure, and the monitor renders a missing value as '-' rather than 0. */
  sprintf(ptr,
    "{\"active_sondes\": %d,"
    "\"total_sondes\": %d,"
    "\"total_frames\": %lu,"
    "\"uptime_seconds\": %lu,"
    "\"memory_percent\": %.1f,"
    "\"memory_used_mb\": %.2f,"
    "\"memory_total_mb\": %.2f,"
    "\"free_heap\": %lu,"
    "\"software_version\": \"%s\","
    "\"frequencies\": [",
    active, withId, (unsigned long)totalFrames,
    (unsigned long)(millis() / 1000), usedPct,
    (heapTotal - heapFree) / 1048576.0, heapTotal / 1048576.0,
    (unsigned long)heapFree,
    jsonstr(jbuf, esc, sizeof(esc)));

  int first = 1;
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    if (!sonde.sondeList[i].active) continue;
    sprintf(ptr + strlen(ptr), "%s%.3f", first ? "" : ", ", sonde.sondeList[i].freq);
    first = 0;
  }
  strcat(ptr, "]}");
  return message;
}

const char *createApiHealth() {
  char *ptr = message;
  int active = 0;
  countSondes(&active, NULL);

  /* Newest reception across all channels, for last_frame_time. */
  uint32_t newest = 0;
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    SondeInfo *si = &sonde.sondeList[i];
    if (si->active && si->d.validID && si->d.time > newest) newest = si->d.time;
  }
  char tbuf[32];
  isoTime(newest, tbuf, sizeof(tbuf));

  const char *mqttState = "disabled";
#if FEATURE_MQTT
  if (sonde.config.mqtt.active) mqttState = (connected && mqttEnabled) ? "connected" : "disconnected";
#endif
  const char *shState = "disabled";
#if FEATURE_SONDEHUB
  if (sonde.config.sondehub.active) shState = connected ? "enabled" : "no network";
#endif
  const char *owxState = "disabled";
#if FEATURE_OPENWX
  if (sonde.config.openwx.active) owxState = connected ? "enabled" : "no network";
#endif

  /* The monitor reads the radio state from the "rtlsdr" key; "radio" carries
     the same value under a name that is true for this hardware. */
  sprintf(ptr,
    "{\"rtlsdr\": {\"status\": \"connected\", \"device\": \"SX1276/78 FSK\"},"
    "\"radio\": {\"status\": \"connected\", \"device\": \"SX1276/78 FSK\"},"
    "\"decoder_manager\": {\"status\": \"%s\", \"active_decoders\": %d},"
    "\"mqtt\": {\"status\": \"%s\"},"
    "\"sondehub\": {\"status\": \"%s\"},"
    "\"openwx\": {\"status\": \"%s\"},"
    "\"wifi\": {\"status\": \"%s\", \"rssi\": %d},"
    "\"ephemeris\": {\"status\": \"%s\"},"
    "\"last_frame_time\": \"%s\"}",
    active > 0 ? "running" : "idle", active > 0 ? 1 : 0,
    mqttState, shState, owxState,
    connected ? "connected" : (sonde.isAP ? "access point" : "disconnected"),
    (int)WiFi.RSSI(), ephtxt[ephstate], tbuf);
  return message;
}

const char *createApiDevices() {
  char *ptr = message;
  SondeInfo *cur = &sonde.sondeList[sonde.currentSonde];
  int active = 0;
  countSondes(&active, NULL);

  const char *state = "idle";
  if (cur->lastState == 1) state = "decoding";
  else if (cur->lastState == 0) state = "scanning";

  char j1[96], j2[64], j3[64], j4[192];
  const char *board = boardName(sonde.fingerprint, fingerprintValue, fingerprintText);

  sprintf(ptr,
    "{\"devices\": [{"
    "\"serial\": \"SX1278\","
    "\"id\": \"SX1278\","
    "\"status\": \"%s\","
    "\"present\": true,"
    "\"frequency\": %.3f,"
    "\"freq_label\": \"%s\","
    "\"sonde_type\": \"%s\","
    "\"sonde_serial\": \"%s\","
    "\"rssi\": %.1f,"
    "\"active_sondes\": %d,"
    "\"decode_source\": \"SX1276/78 FSK\","
    "\"sweep_enabled\": false,"
    "\"hardware\": \"%s\","
    "\"channel\": %d}]}",
    state, cur->freq,
    jsonstr(cur->launchsite, j1, sizeof(j1)),
    jsonstr(sondeTypeStr[sonde.realType(cur)], j2, sizeof(j2)),
    cur->d.validID ? jsonstr(cur->d.ser, j3, sizeof(j3)) : "",
    cur->rssi / -2.0, active,
    jsonstr(board, j4, sizeof(j4)),
    sonde.currentSonde + 1);
  return message;
}

const char *createApiSondes() {
  char *ptr = message;
  strcpy(ptr, "{\"sondes\": [");

  /* Each entry is at most ~420 bytes; stop before the shared buffer overflows
     rather than truncating the JSON into something unparseable. */
  const size_t RESERVE = 512;
  int first = 1, skipped = 0;
  char j1[64], j2[64], j3[96];

  for (int i = 0; i < sonde.config.maxsonde; i++) {
    SondeInfo *si = &sonde.sondeList[i];
    if (!si->active || !si->d.validID) continue;
    if (strlen(message) + RESERVE >= MESSAGE_BUFSZ) { skipped++; continue; }
    ptr = message + strlen(message);

    char tbuf[32];
    isoTime(si->d.time, tbuf, sizeof(tbuf));

    sprintf(ptr, "%s{\"serial\": \"%s\", \"type\": \"%s\", \"frequency\": %.3f,"
                 "\"frame\": %lu, \"rssi\": %.1f, \"channel\": %d",
            first ? "" : ", ",
            jsonstr(si->d.ser, j1, sizeof(j1)),
            jsonstr(sondeTypeStr[sonde.realType(si)], j2, sizeof(j2)),
            si->freq, (unsigned long)si->d.vframe, si->rssi / -2.0, i + 1);
    first = 0;

    if (TYPE_IS_DFM(si->type) && si->d.subtype > 0 && (si->d.subtype & 0xF) != DFM_UNK)
      sprintf(ptr + strlen(ptr), ", \"subtype\": \"%s\"", dfmSubtypeLong[si->d.subtype & 0xF]);
    if (*tbuf)
      sprintf(ptr + strlen(ptr), ", \"reception_time\": \"%s\"", tbuf);
    if (VALIDPOS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"lat\": %.6f, \"lon\": %.6f", si->d.lat, si->d.lon);
    if (VALIDALT(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"alt\": %.0f", si->d.alt);
    if (VALIDHS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"vel_h\": %.1f", si->d.hs);
    if (VALIDVS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"vel_v\": %.1f", si->d.vs);
    if (VALIDDIR(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"heading\": %.0f", si->d.dir);
    if (VALIDSATS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"sats\": %d", si->d.sats);
    if (!isnan(si->d.temperature))
      sprintf(ptr + strlen(ptr), ", \"temp\": %.1f", si->d.temperature);
    if (!isnan(si->d.relativeHumidity))
      sprintf(ptr + strlen(ptr), ", \"humidity\": %.1f", si->d.relativeHumidity);
    if (!isnan(si->d.pressure))
      sprintf(ptr + strlen(ptr), ", \"pressure\": %.2f", si->d.pressure);
    if (!isnan(si->d.batteryVoltage) && si->d.batteryVoltage > 0)
      sprintf(ptr + strlen(ptr), ", \"batt\": %.2f", si->d.batteryVoltage);
    sprintf(ptr + strlen(ptr), ", \"launchsite\": \"%s\"}",
            jsonstr(si->launchsite, j3, sizeof(j3)));
  }
  sprintf(message + strlen(message), "], \"skipped\": %d}", skipped);
  return message;
}
