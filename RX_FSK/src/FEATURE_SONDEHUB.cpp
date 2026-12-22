/*
 * FEATURE_SONDEHUB.cpp
 * SondeHub v2 telemetry upload and frequency import.
 *
 * Moved verbatim out of RX_FSK.ino; no functional change.
 * NOTE: this file previously held a stale copy of the same code that was
 * never compiled (it did not include features.h, so FEATURE_SONDEHUB was 0).
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>

#include "FEATURE_SONDEHUB.h"
#include "Uplink.h"
#include "DFM.h"   /* enum DFMSubtype, dfmSubtypeLong[] */
#include "WifiState.h"
#include "Sonde.h"
#include "Display.h"
#include "RS41.h"
#include "import_api.h"

/* software_name / software_version as reported to SondeHub. Defaults to this
   firmware's real identity; sondehub.software / sondehub.swversion override it
   for the case where SondeHub has registered the uploader under a particular
   string. Reporting another project's name to get past the allow-list would
   attribute this fork's data - and its faults - to that project, so the
   default stays truthful. */
static const char *shSoftwareName() {
  return sonde.config.sondehub.software[0] ? sonde.config.sondehub.software : version_name;
}
static const char *shSoftwareVersion() {
  if (sonde.config.sondehub.swversion[0]) return sonde.config.sondehub.swversion;
  /* The release number the map popup and the About box show, "3.1.001". */
  return version_short;
}

#if FEATURE_SONDEHUB
/* Times in ms */
#define SONDEHUB_STATION_UPDATE_TIME (60*60*1000) // 60 min
#define SONDEHUB_MOBILE_STATION_UPDATE_TIME (30*1000) // 30 sec

static void sondehub_send_header(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf, struct tm *now);
static void sondehub_send_next(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf, char *chunk, int chunklen, int first);
static void sondehub_send_last(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf);
#endif

#if FEATURE_SONDEHUB
// Sondehub v2 DB related codes
/*
 	Update station data to the sondehub v2 DB
*/
/* which_pos: 0=none, 1=fixed, 2=gps */
void sondehub_station_update(WiFiClient * client, struct st_sondehub * conf) {
/* callsign, email and antenna are 63 characters each, software 23 and
   swversion 15; with the JSON around them the worst case is a little over
   400 bytes. At 300 a wordy antenna description plus a normal email
   overflowed this - on the main loop task's stack, once an hour. */
#define STATION_DATA_LEN 512
  char data[STATION_DATA_LEN];
  char *w;
  /* bytes still free after w, for the snprintf calls below */
#define STATION_LEFT() (int)(STATION_DATA_LEN - (w - data))

  // If there is no connection to some WiFi AP, we cannot upload any data at all....
  if ( wifi_state != WIFI_CONNECTED ) return;

  unsigned long time_now = millis();
  // time_delta will be correct, even if time_now overflows
  unsigned long time_delta = time_now - time_last_update;

  int chase = conf->chase;
  // automatically decided if CHASE or FIXED mode is used (for config AUTO)
  if (chase == SH_LOC_AUTO) {
    if (SH_LOC_AUTO_IS_CHASE) chase = SH_LOC_CHASE; else chase = SH_LOC_FIXED;
  }

  // Use 30sec update time in chase mode, 60 min in station mode.
  unsigned long update_time = (chase == SH_LOC_CHASE) ? SONDEHUB_MOBILE_STATION_UPDATE_TIME : SONDEHUB_STATION_UPDATE_TIME;

  // If it is not yet time to send another update. do nothing....
  if ( (time_delta <= update_time) ) return;

  Serial.println("sondehub_station_update()");
  time_last_update = time_now;

  if (!client->connected()) {
    if (!client->connect(conf->host, 80)) {
      Serial.println("Connection FAILED");
      return;
    }
  }

  w = data;
  // not necessary...  memset(w, 0, STATION_DATA_LEN);


  snprintf(w, STATION_LEFT(),
          "{"
          "\"software_name\": \"%s\","
          "\"software_version\": \"%s\","
          "\"uploader_callsign\": \"%s\",",
          shSoftwareName(), shSoftwareVersion(), conf->callsign);
  w += strlen(w);

  // Only send email if provided
  if (strlen(conf->email) != 0) {
    snprintf(w, STATION_LEFT(), "\"uploader_contact_email\": \"%s\",", conf->email);
    w += strlen(w);
  }

  // Only send antenna if provided
  if (strlen(conf->antenna) != 0) {
    snprintf(w, STATION_LEFT(), "\"uploader_antenna\": \"%s\",", conf->antenna);
    w += strlen(w);
  }

  // We send GPS position: (a) in CHASE mode, (b) in AUTO mode if no fixed location has been specified in config
  if (chase == SH_LOC_CHASE) {
    if (gpsPos.valid) {
      snprintf(w, STATION_LEFT(),
              "\"uploader_position\": [%.6f,%.6f,%d],"
              "\"mobile\": true",
              gpsPos.lat, gpsPos.lon, gpsPos.alt);
    } else {
      snprintf(w, STATION_LEFT(), "\"uploader_position\": [null,null,null]");
    }
    w += strlen(w);
  }
  // Otherweise, in FIXED mode we send the fixed position from config (if specified)
  else if (chase == SH_LOC_FIXED) {
    if ((!isnan(sonde.config.rxlat)) && (!isnan(sonde.config.rxlon))) {
      if (isnan(sonde.config.rxalt))
        snprintf(w, STATION_LEFT(), "\"uploader_position\": [%.6f,%.6f,null]", sonde.config.rxlat, sonde.config.rxlon);
      else
        snprintf(w, STATION_LEFT(), "\"uploader_position\": [%.6f,%.6f,%d]", sonde.config.rxlat, sonde.config.rxlon, (int)sonde.config.rxalt);
    } else {
      snprintf(w, STATION_LEFT(), "\"uploader_position\": [null,null,null]");
    }
    w += strlen(w);
  } else {
    snprintf(w, STATION_LEFT(), "\"uploader_position\": [null,null,null]");
    w += strlen(w);
  }

  // otherwise (in SH_LOC_NONE mode) we dont include any position info
  snprintf(w, STATION_LEFT(), "}");

  client->println("PUT /listeners HTTP/1.1");
  client->print("Host: ");
  client->println(conf->host);
  client->println("accept: text/plain");
  client->println("Content-Type: application/json");
  client->print("Content-Length: ");
  client->println(strlen(data));
  client->println();
  client->println(data);
  Serial.println(strlen(data));
  Serial.println(data);
  Serial.println("Waiting for response");
  // TODO: better do this asyncrhonously
  // At least, do this safely. See Notes-on-Using-WiFiClient.txt for details
  // If any of the client->print failed before (remote end closed connection),
  // then calling client->read will cause a LoadProhibited exception
  if (client->connected()) {
    String response = client->readString();
    Serial.println(response);
    Serial.println("Response done...");
  } else {
    Serial.println("SH client connection closed\n");
  }
  //client->stop();
}

/*
 	Update sonde data to the sondehub v2 DB
*/
enum SHState { SH_DISCONNECTED, SH_CONNECTING, SH_CONN_IDLE, SH_CONN_APPENDING, SH_CONN_WAITACK };

SHState shState = SH_DISCONNECTED;
time_t shStart = 0;

/* Milliseconds to wait for the "HTTP/1.1 200" that ends a batch. Without a
   limit here a single lost reply parks the uploader in SH_CONN_WAITACK and
   every later frame is discarded - the state only ever recovered when the
   far end happened to close the socket. dl9rdz's dev2 branch grew the same
   timeout in its rewritten client FSM. */
#define SONDEHUB_ACK_TIMEOUT 15000UL
static unsigned long shWaitStart = 0;

/* Frames that arrived while the connection was busy waiting for an ack. They
   are perfectly good telemetry - time_received is stamped when the frame is
   built, not when it is sent - so they go into the next batch instead of
   being thrown away. At one frame per second a handful of slots covers a
   normal round trip and a short reconnect. */
#define SH_QUEUE_SLOTS  6
#define SH_QUEUE_SLOTSZ 800
static char     shQueue[SH_QUEUE_SLOTS][SH_QUEUE_SLOTSZ];
static uint16_t shQueueLen[SH_QUEUE_SLOTS];
static uint8_t  shQTail = 0, shQCount = 0;

struct ShStats shStats = { };

const struct ShStats *sondehubStats() { return &shStats; }
int sondehubState() { return (int)shState; }
const char *sondehubStateName() {
  switch (shState) {
    case SH_DISCONNECTED:  return "disconnected";
    case SH_CONNECTING:    return "connecting";
    case SH_CONN_IDLE:     return "idle";
    case SH_CONN_APPENDING: return "sending";
    case SH_CONN_WAITACK:  return "waiting for ack";
  }
  return "?";
}

static void shQueuePush(const char *msg, int len) {
  if (len >= SH_QUEUE_SLOTSZ) {
    Serial.printf("sondehub: frame of %d bytes does not fit the queue slot\n", len);
    shStats.dropped++;
    return;
  }
  if (shQCount >= SH_QUEUE_SLOTS) {   /* full: drop the oldest, keep the newest */
    shQTail = (shQTail + 1) % SH_QUEUE_SLOTS;
    shQCount--;
    shStats.dropped++;
  }
  int head = (shQTail + shQCount) % SH_QUEUE_SLOTS;
  memcpy(shQueue[head], msg, len);
  shQueueLen[head] = len;
  shQCount++;
  if (shQCount > shStats.queuemax) shStats.queuemax = shQCount;
}



void sondehub_reply_handler(WiFiClient * client) {
  // sondehub handler for tasks to be done even if no data is to be sent:
  //   process response messages from sondehub
  //   request frequency list (if active)
#define MSG_SIZE 1000
  char rs_msg[MSG_SIZE];

  {
    // Channel import runs in import_api.cpp / FEATURE_API.cpp only, so every
    // reply seen here belongs to a telemetry upload. Just print it.
    // and wait for a valid HTTP response
    int cnt = 0;
    while (client->available() > 0) {
      // data is available from remote server, process it...
      // readBytesUntil may wait for up to 1 second if enough data is not available...
      // int cnt = client->readBytesUntil('\n', rs_msg, MSG_SIZE - 1);
      int c = client->read();
      if (c < 0) break; // should never happen in available() returned >0 right before....
      rs_msg[cnt++] = c;
      if (c == '\n') {
        rs_msg[cnt] = 0;
        Serial.println(rs_msg);
        // If something that looks like a valid HTTP response is received, we are ready to send the next data item
        if (shState == SH_CONN_WAITACK && cnt > 11 && strncmp(rs_msg, "HTTP/1", 6) == 0) {
          shState = SH_CONN_IDLE;
          shWaitStart = 0;
          shStats.acks++;
        }
        cnt = 0;
      }
      if (cnt >= MSG_SIZE - 1) {
        cnt = 0;
        Serial.println("(overlong line from network, ignoring)");
      }
    }
    if (cnt > 0) {
      rs_msg[cnt + 1] = 0;
      Serial.println(rs_msg);
    }
  }
  /* No reply within the timeout: the batch is lost either way, so drop the
     socket and start over rather than sitting in WAITACK discarding frames. */
  if (shState == SH_CONN_WAITACK && shWaitStart &&
      (millis() - shWaitStart) > SONDEHUB_ACK_TIMEOUT) {
    Serial.println("sondehub: no ack within 15 s, resyncing connection");
    shStats.timeouts++;
    client->stop();
    shState = SH_DISCONNECTED;
    shWaitStart = 0;
  }

  // also handle periodic station updates here...
  // interval check moved to sondehub_station_update to avoid having to calculate distance in auto mode twice
  if (sonde.config.sondehub.active) {
    if (shState == SH_CONN_IDLE || shState == SH_DISCONNECTED ) {
      // (do not set station update while a telemetry report is being sent
      sondehub_station_update(&shclient, &sonde.config.sondehub);
    }
  }
}


/* Append one ready-made JSON object to the batch that is currently open,
   opening one if needed and closing it once it has been collecting for
   SONDEHUB_MAXAGE seconds. Returns 0 if the connection is not in a state
   that can take data, so the caller can queue the frame instead of losing
   it. */
// max age of data in JSON request (in seconds)
#define SONDEHUB_MAXAGE 15
static int shTryAppend(WiFiClient *client, SondeInfo *s, struct st_sondehub *conf,
                       const char *msg, int len) {
  if (shState != SH_CONN_IDLE && shState != SH_CONN_APPENDING) return 0;
  time_t now;
  time(&now);
  if (shState != SH_CONN_APPENDING) {
    struct tm ti;
    gmtime_r(&now, &ti);
    sondehub_send_header(client, s, conf, &ti);
    sondehub_send_next(client, s, conf, (char *)msg, len, 1);
    shState = SH_CONN_APPENDING;
    shStart = now;
  } else {
    sondehub_send_next(client, s, conf, (char *)msg, len, 0);
  }
  shStats.uploaded++;
  if (now - shStart > SONDEHUB_MAXAGE) {
    sondehub_send_last(client, s, conf);
    shState = SH_CONN_WAITACK;
    shWaitStart = millis();
    shStart = 0;
  }
  return 1;
}

// in hours.... max allowed diff UTC <-> sonde time
#define SONDEHUB_TIME_THRESHOLD (3)
void sondehub_send_data(WiFiClient * client, SondeInfo * s, struct st_sondehub * conf) {
  Serial.println("sondehub_send_data()");
  Serial.printf("shState = %d\n", shState);
  shStats.offered++;

  char rs_msg[MSG_SIZE];
  char *w;
  struct tm ts;
  // config setting M10 and M20 will both decode both types, so use the real type that was decoded
  uint8_t realtype = sonde.realType(s);

  // For DFM, s->d.time is data from subframe DAT8 (gps date/hh/mm), and sec is from DAT1 (gps sec/usec)
  // For all others, sec should always be 0 and time the exact time in seconds
  time_t t = s->d.time;

  int chase = conf->chase;
  // automatically decided if CHASE or FIXED mode is used (for config AUTO)
  if (chase == SH_LOC_AUTO) {
    if (SH_LOC_AUTO_IS_CHASE) chase = SH_LOC_CHASE; else chase = SH_LOC_FIXED;
  }


  struct tm timeinfo;
  time_t now;
  struct timeval tvnow;
  gettimeofday(&tvnow, NULL);   // time_received to the millisecond, as auto_rx
  now = tvnow.tv_sec;
  gmtime_r(&now, &timeinfo);
  if (timeinfo.tm_year <= (2016 - 1900)) {
    Serial.println("Failed to obtain time");
    return;
  }

  // Check if current sonde data is valid. If not, don't do anything....
  if (*s->d.ser == 0) { shStats.skipped++; return; }	// Don't send anything without serial number

  // ## 20220303 - DL2MF - change compare must be || (OR) not && (AND)
  if (((int)s->d.lat == 0) || ((int)s->d.lon == 0)) { shStats.skipped++; return; }	// Sometimes these values are zeroes. Don't send those to the sondehub
  if ((int)s->d.alt > 50000) { shStats.skipped++; return; }	// If alt is too high don't send to SondeHub
  // M20 data does not include #sat information
  if ( realtype != STYPE_M20 && (int)s->d.sats < 4) { shStats.skipped++; return; }	// If not enough sats don't send to SondeHub

  // If not connected to sondehub, try reconnecting.
  // TODO: do this outside of main loop
  if (!client->connected()) {
    Serial.println("NO CONNECTION");
    shState = SH_DISCONNECTED;
    shWaitStart = 0;
    if (!client->connect(conf->host, 80)) {
      Serial.println("Connection FAILED");
      shStats.dropped++;
      return;
    }
    client->Client::setTimeout(0);  // does this work?
    shStats.reconnects++;
    shState = SH_CONN_IDLE;
  }

  if ( abs(now - (time_t)s->d.time) > (3600 * SONDEHUB_TIME_THRESHOLD) ) {
    Serial.printf("Sonde time %d too far from current UTC time %ld", s->d.time, now);
    shStats.skipped++;
    return;
  }

  //  DFM uses UTC. Most of the other radiosondes use GPS time
  // SondeHub expect datetime to be the same time sytem as the sonde transmits as time stamp
  // only where the sonde sent GPS time (RS41 0x7C, RS92, M20); RS41 X-series sends UTC
  if ( s->d.timeRef == TIMEREF_GPS ) {
    t += 18;	// convert back to GPS time from UTC time +18s
  }

  gmtime_r(&t, &ts);

  memset(rs_msg, 0, MSG_SIZE);
  w = rs_msg;


  // ## 20220303 - DL2MF - TODO: check this later!
  sprintf(w,
          " {"
          "\"software_name\": \"%s\","
          "\"software_version\": \"%s\","
          "\"uploader_callsign\": \"%s\","
          "\"time_received\": \"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ\","
          "\"manufacturer\": \"%s\","
          "\"serial\": \"%s\","
          "\"datetime\": \"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ\","
          "\"lat\": %.5f,"
          "\"lon\": %.5f,"
          "\"alt\": %.5f,"
          "\"frequency\": %.3f,"
          "\"vel_h\": %.5f,"
          "\"vel_v\": %.5f,"
          "\"heading\": %.5f,"
          "\"rssi\": %.1f,"
          "\"frame\": %d,"
          "\"type\": \"%s\",",
          shSoftwareName(), shSoftwareVersion(), conf->callsign,
          timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday, timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec, (int)(tvnow.tv_usec / 1000),
          manufacturer_string[realtype], s->d.ser,
          ts.tm_year + 1900, ts.tm_mon + 1, ts.tm_mday, ts.tm_hour, ts.tm_min, ts.tm_sec, (int)(s->d.ms % 1000),   /* fraction kept (upstream #595) */
          (float)s->d.lat, (float)s->d.lon, (float)s->d.alt, (float)s->freq, (float)s->d.hs, (float)s->d.vs,
          (float)s->d.dir, -((float)s->rssi / 2), s->d.vframe,
          (realtype == STYPE_IMET4 && s->d.subtype == 1) ? "iMet-1" : sondeTypeStrSH[realtype]
         );
  w += strlen(w);

  /* time base of datetime, as auto_rx sends it (only where the decoder knows it) */
  if (s->d.timeRef == TIMEREF_GPS || s->d.timeRef == TIMEREF_UTC) {
    sprintf(w, "\"ref_datetime\": \"%s\",", s->d.timeRef == TIMEREF_GPS ? "GPS" : "UTC");
    w += strlen(w);
  }

  // Only send sats if not M20
  if (realtype != STYPE_M20) {
    sprintf(w, "\"sats\": %d,", (int)s->d.sats);
    w += strlen(w);
  }

  /* if there is a subtype (DFM only) */
  if ( TYPE_IS_DFM(s->type) && s->d.subtype > 0 ) {
    // as in https://github.com/projecthorus/radiosonde_auto_rx/blob/e680221f69a568e1fdb24e76db679233f32cb027/auto_rx/autorx/sonde_specific.py#L84
    if ( (s->d.subtype & 0xF) != DFM_UNK )
      sprintf(w, "\"subtype\": \"%s\",", dfmSubtypeLong[s->d.subtype & 0xF]);
    else
      sprintf(w, "\"subtype\": \"DFMx%X\",", s->d.subtype >> 4); // Unknown subtype
    w += strlen(w);
  } else if ( s->type == STYPE_RS41 ) {
    char buf[11];
    if (RS41::getSubtype(buf, 11, s) == 0) {
      sprintf(w, "\"subtype\": \"%s\",", buf);
      w += strlen(w);
    }
  }

  // Only send temp if provided
  if (!isnan(s->d.temperature)) {
    sprintf(w, "\"temp\": %.1f,", s->d.temperature);
    w += strlen(w);
  }

  // Only send humidity if provided
  if (!isnan(s->d.relativeHumidity)) {
    sprintf(w, "\"humidity\": %.1f,", s->d.relativeHumidity);
    w += strlen(w);
  }

  // Only send pressure if provided
  if (!isnan(s->d.pressure)) {
    sprintf(w, "\"pressure\": %.2f,", s->d.pressure);
    w += strlen(w);
  }

  // Only send burst timer if RS41 and fresh within the last 51s
  if ((realtype == STYPE_RS41) && (s->d.crefKT > 0) && (s->d.vframe - s->d.crefKT < 51)) {
    sprintf(w, "\"burst_timer\": %d,", (int)s->d.countKT);
    w += strlen(w);
  }

  // Only send battery if provided
  if (s->d.batteryVoltage > 0) {
    sprintf(w, "\"batt\": %.2f,", s->d.batteryVoltage);
    w += strlen(w);
  }

  // Only send antenna if provided
  if (strlen(conf->antenna) != 0) {
    sprintf(w, "\"uploader_antenna\": \"%s\",", conf->antenna);
    w += strlen(w);
  }

  // We send GPS position: (a) in CHASE mode, (b) in AUTO mode if no fixed location has been specified in config
  if (chase == SH_LOC_CHASE) {
    if (gpsPos.valid) {
      sprintf(w, "\"uploader_position\": [%.6f,%.6f,%d]", gpsPos.lat, gpsPos.lon, gpsPos.alt);
    } else {
      sprintf(w, "\"uploader_position\": [null,null,null]");
    }
    w += strlen(w);
  }
  // Otherweise, in FIXED mode we send the fixed position from config (if specified)
  else if (chase == SH_LOC_FIXED) {
    if ((!isnan(sonde.config.rxlat)) && (!isnan(sonde.config.rxlon))) {
      if (isnan(sonde.config.rxalt))
        sprintf(w, "\"uploader_position\": [%.6f,%.6f,null]", sonde.config.rxlat, sonde.config.rxlon);
      else
        sprintf(w, "\"uploader_position\": [%.6f,%.6f,%d]", sonde.config.rxlat, sonde.config.rxlon, (int)sonde.config.rxalt);
    } else {
      sprintf(w, "\"uploader_position\": [null,null,null]");
    }
    w += strlen(w);
  } else {
    sprintf(w, "\"uploader_position\": [null,null,null]");
    w += strlen(w);
  }

  // otherwise (in SH_LOC_NONE mode) we dont include any position info
  sprintf(w, "}");

  /* Anything held back while the last batch was being acknowledged goes out
     first, oldest frame first, so the track stays in order. */
  while (shQCount && shTryAppend(client, s, conf, shQueue[shQTail], shQueueLen[shQTail])) {
    shQTail = (shQTail + 1) % SH_QUEUE_SLOTS;
    shQCount--;
  }
  if (!shTryAppend(client, s, conf, rs_msg, strlen(rs_msg)))
    shQueuePush(rs_msg, strlen(rs_msg));
  //client->println(rs_msg);
  //Serial.println(rs_msg);
  //String response = client->readString();
  //Serial.println(response);
}

void sondehub_finish_data(WiFiClient * client, SondeInfo * s, struct st_sondehub * conf) {
  // If there is an "old" pending collection of JSON data sets, send it even if no now data is received
  if (shState == SH_CONN_APPENDING) {
    time_t now;
    time(&now);
    if (now - shStart > SONDEHUB_MAXAGE + 3) { // after MAXAGE seconds
      sondehub_send_last(client, s, conf);
      shState = SH_CONN_WAITACK;
      shWaitStart = millis();
      shStart = 0;
    }
  }
}

static const char *DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
static const char *MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static void sondehub_send_header(WiFiClient * client, SondeInfo * s, struct st_sondehub * conf, struct tm * now) {
  Serial.print("PUT /sondes/telemetry HTTP/1.1\r\n"
               "Host: ");
  Serial.println(conf->host);
  Serial.print("accept: text/plain\r\n"
               "Content-Type: application/json\r\n"
               "Transfer-Encoding: chunked\r\n");

  client->print("PUT /sondes/telemetry HTTP/1.1\r\n"
                "Host: ");
  client->println(conf->host);
  client->print("accept: text/plain\r\n"
                "Content-Type: application/json\r\n"
                "Transfer-Encoding: chunked\r\n");
  if (now) {
    Serial.printf("Date: %s, %02d %s %04d %02d:%02d:%02d GMT\r\n",
                  DAYS[now->tm_wday], now->tm_mday, MONTHS[now->tm_mon], now->tm_year + 1900,
                  now->tm_hour, now->tm_min, now->tm_sec);
    client->printf("Date: %s, %02d %s %04d %02d:%02d:%02d GMT\r\n",
                   DAYS[now->tm_wday], now->tm_mday, MONTHS[now->tm_mon], now->tm_year + 1900,
                   now->tm_hour, now->tm_min, now->tm_sec);
  }
  client->print("User-agent: ");
  client->print(version_name);
  client->print("/");
  client->println(version_id);
  client->println(""); // another cr lf as indication of end of header
}
static void sondehub_send_next(WiFiClient * client, SondeInfo * s, struct st_sondehub * conf, char *chunk, int chunklen, int first) {
  // send next chunk of JSON request
  client->printf("%x\r\n", chunklen + 1);
  client->write(first ? "[" : ",", 1);
  client->write(chunk, chunklen);
  client->print("\r\n");

  Serial.printf("%x\r\n", chunklen + 1);
  Serial.write((const uint8_t *)(first ? "[" : ","), 1);
  Serial.write((const uint8_t *)chunk, chunklen);
  Serial.print("\r\n");
}
static void sondehub_send_last(WiFiClient * client, SondeInfo * s, struct st_sondehub * conf) {
  // last chunk. just the closing "]" of the json request
  client->printf("1\r\n]\r\n0\r\n\r\n");
  Serial.printf("1\r\n]\r\n0\r\n\r\n");
}


// End of sondehub v2 related codes
#endif
