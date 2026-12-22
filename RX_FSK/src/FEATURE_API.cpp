/*
 * FEATURE_API.cpp
 * OpenWX telemetry upload and frequency import API (v1.0), forked from the
 * SondeHub v2 uploader.
 *
 * Moved verbatim out of RX_FSK.ino; no functional change.
 * NOTE: this file previously held a stale copy of the same code that was
 * never compiled (it did not include features.h, so FEATURE_API was 0).
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>

#include "FEATURE_API.h"
#include "Uplink.h"
#include "DFM.h"   /* enum DFMSubtype, dfmSubtypeLong[] */
#include "Sonde.h"
#include "Display.h"
#include "import_api.h"
#include "RS41.h"

#if FEATURE_API
static void sondeapi_send_header(WiFiClient *client, SondeInfo *s, struct st_sondeapi *conf, struct tm *now);
static void sondeapi_send_next(WiFiClient *client, SondeInfo *s, struct st_sondeapi *conf, char *chunk, int chunklen, int first);
static void sondeapi_send_last(WiFiClient *client, SondeInfo *s, struct st_sondeapi *conf);
#endif

// ==========================================================================================================================
//  General sonde import API - don't use together with FEATURE_SONDEHUB
// ==========================================================================================================================

#if FEATURE_API
// Import API v1.0 functions (forked from SONDEHUB v2)

enum APIState { API_DISCONNECTED, API_CONNECTING, API_CONN_IDLE, API_CONN_APPENDING, API_CONN_WAITACK };

APIState apiState = API_DISCONNECTED;
time_t apiStart = 0;

void sondeapi_reply_handler(WiFiClient * client) {
  // sondehub handler for tasks to be done even if no data is to be sent:
  //   process response messages from sondehub
  //   request frequency list (if active)
#define MSG_SIZE 1000
  char rs_msg[MSG_SIZE];

  /* Nothing to drain and nothing to import when the API is switched off. This
     handler used to run on every pass whatever the config, which mattered a
     great deal while it shared a socket with the SondeHub uploader. */
  if (!sonde.config.sondeapi.active && !sonde.config.sondeapi.fiactive) return;

  if (apiImport == 1) { // we are waiting for a reply to a sondehub frequency import request
    // while we are waiting, we do nothing else with sondehub...
    int res = ImportAPI::handleReply(&apiclient);
    Serial.printf("ret: %d\n", res);
    // res==0 means more data is expected, res==1 means complete reply received (or error)
    if (res == 1) {
      apiImport = 2; // finished
      apiImportInterval = sonde.config.sondeapi.fiinterval * 60;
    }
  }
  else {
    // any reply here belongs to normal telemetry upload, lets just print it.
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
        if (apiState == API_CONN_WAITACK && cnt > 11 && strncmp(rs_msg, "HTTP/1", 6) == 0) {
          apiState = API_CONN_IDLE;
        }
        cnt = 0;
      }
      if (cnt >= MSG_SIZE - 1) {
        cnt = 0;
        Serial.println("(overlong line from network, ignoring)");
      }
    }
    if (cnt > 0) {
      /* was rs_msg[cnt + 1] = 0, which left rs_msg[cnt] holding whatever the
         previous line put there, so println() ran past the data looking for a
         terminator. */
      rs_msg[cnt] = 0;
      Serial.println(rs_msg);
    }
  }
  // send import requests if needed
  if (sonde.config.sondeapi.fiactive)  {
    if (apiImport == 2) {
      Serial.printf("next network frequency import in %d seconds\n", apiImportInterval);
      apiImportInterval --;
      if (apiImportInterval <= 0) {
        apiImport = 0;
      }
    }
    else if (apiImport == 0) {
      if (apiState == API_CONN_APPENDING || apiState == API_CONN_WAITACK)
        Serial.printf("Time to request next frequency import.... but still busy with upload request");
      else
        sondeapi_send_fimport(&apiclient);
    }
  }
}

void sondeapi_send_fimport(WiFiClient * client) {
  if (apiState == API_CONN_APPENDING || apiState == API_CONN_WAITACK) {
    // Currently busy with SondeHub data upload
    // So do nothing here.
    // sond_fimport will be re-sent later, when apiState becomes API_CONN_IDLE
    return;
  }
  // It's time to run, so check prerequisites
  float lat = sonde.config.rxlat, lon = sonde.config.rxlon;
  if (gpsPos.valid) {
    lat = gpsPos.lat;
    lon = gpsPos.lon;
  }

  int maxdist = sonde.config.sondeapi.fimaxdist;      // km
  int maxage = sonde.config.sondeapi.fimaxage * 60;   // fimaxage is hours, sendRequest uses minutes
  int fiinterval = sonde.config.sondeapi.fiinterval;
  Serial.printf("sh_imp : %f %f %d %d %d\n", lat, lon, maxdist, maxage, apiImportInterval);
  if ( !isnan(lat) && !isnan(lon) && maxdist > 0 && maxage > 0 && fiinterval > 0 ) {
    int res = ImportAPI::sendRequest(&apiclient, lat, lon, maxdist, maxage);
    if (res == 0) apiImport = 1; // Request OK: wait for response
    else apiImport = 2;        // Request failed: wait interval, then retry
  }
}

// in hours.... max allowed diff UTC <-> sonde time
#define SONDEAPI_TIME_THRESHOLD (3)
void sondeapi_send_data(WiFiClient * client, SondeInfo * s, struct st_sondeapi * conf) {
  Serial.println("sondeapi_send_data()");
  Serial.printf("apiState = %d\n", apiState);

  // max age of data in JSON request (in seconds)
#define SONDEAPI_MAXAGE 15

  char rs_msg[MSG_SIZE];
  char *w;
  struct tm ts;
  // config setting M10 and M20 will both decode both types, so use the real type that was decoded
  uint8_t realtype = sonde.realType(s);

  // For DFM, s->d.time is data from subframe DAT8 (gps date/hh/mm), and sec is from DAT1 (gps sec/usec)
  // For all others, sec should always be 0 and time the exact time in seconds
  time_t t = s->d.time;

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
  if (*s->d.ser == 0) return; // Don't send anything without serial number

  // ## 20220303 - DL2MF - change compare must be || (OR) not && (AND)
  if (((int)s->d.lat == 0) || ((int)s->d.lon == 0)) return; // Sometimes these values are zeroes. Don't send those to the sondehub
  if ((int)s->d.alt > 50000) return;  // If alt is too high don't send to SondeHub
  // M20 data does not include #sat information
  if ( realtype != STYPE_M20 && (int)s->d.sats < 4) return; // If not enough sats don't send to SondeHub

  // If not connected to sondehub, try reconnecting.
  // TODO: do this outside of main loop
  if (!client->connected()) {
    Serial.println("NO CONNECTION");
    apiState = API_DISCONNECTED;
    if (!client->connect(conf->host, 80)) {
      Serial.println("Connection FAILED");
      return;
    }
    client->Client::setTimeout(0);  // does this work?
    apiState = API_CONN_IDLE;
  }

  if ( apiState == API_CONN_WAITACK ) {
    Serial.println("Previous API-frame not yet ack'ed, not sending new data");
    return;
  }

  if ( abs(now - (time_t)s->d.time) > (3600 * SONDEAPI_TIME_THRESHOLD) ) {
    Serial.printf("Sonde time %d too far from current UTC time %ld", s->d.time, now);
    return;
  }

  //  DFM uses UTC. Most of the other radiosondes use GPS time
  // SondeHub expect datetime to be the same time sytem as the sonde transmits as time stamp
  // only where the sonde sent GPS time (RS41 0x7C, RS92, M20); RS41 X-series sends UTC
  if ( s->d.timeRef == TIMEREF_GPS ) {
    t += 18;  // convert back to GPS time from UTC time +18s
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
          version_name, version_id, stationCallsign(),
          timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday, timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec, (int)(tvnow.tv_usec / 1000),
          manufacturer_string[realtype], s->d.ser,
          ts.tm_year + 1900, ts.tm_mon + 1, ts.tm_mday, ts.tm_hour, ts.tm_min, ts.tm_sec, (int)(s->d.ms % 1000),   /* fraction kept (upstream #595) */
          (float)s->d.lat, (float)s->d.lon, (float)s->d.alt, (float)s->freq, (float)s->d.hs, (float)s->d.vs,
          (float)s->d.dir, -((float)s->rssi / 2), s->d.vframe, sondeTypeStrSH[realtype]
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

  if (apiState != API_CONN_APPENDING) {
    sondeapi_send_header(client, s, conf, &timeinfo);
    sondeapi_send_next(client, s, conf, rs_msg, strlen(rs_msg), 1);
    apiState = API_CONN_APPENDING;
    apiStart = now;
  } else {
    sondeapi_send_next(client, s, conf, rs_msg, strlen(rs_msg), 0);
  }
  if (now - apiStart > SONDEAPI_MAXAGE) { // after MAXAGE seconds
    sondeapi_send_last(client, s, conf);
    apiState = API_CONN_WAITACK;
    apiStart = 0;
  }


}

void sondeapi_finish_data(WiFiClient * client, SondeInfo * s, struct st_sondeapi * conf) {
  // If there is an "old" pending collection of JSON data sets, send it even if no now data is received
  if (apiState == API_CONN_APPENDING) {
    time_t now;
    time(&now);
    if (now - apiStart > SONDEAPI_MAXAGE + 3) { // after MAXAGE seconds
      sondeapi_send_last(client, s, conf);
      apiState = API_CONN_WAITACK;
      apiStart = 0;
    }
  }
}

static const char *API_DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
static const char *API_MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static void sondeapi_send_header(WiFiClient * client, SondeInfo * s, struct st_sondeapi * conf, struct tm * now) {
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
                  API_DAYS[now->tm_wday], now->tm_mday, API_MONTHS[now->tm_mon], now->tm_year + 1900,
                  now->tm_hour, now->tm_min, now->tm_sec);
    client->printf("Date: %s, %02d %s %04d %02d:%02d:%02d GMT\r\n",
                   API_DAYS[now->tm_wday], now->tm_mday, API_MONTHS[now->tm_mon], now->tm_year + 1900,
                   now->tm_hour, now->tm_min, now->tm_sec);
  }
  client->print("User-agent: ");
  client->print(version_name);
  client->print("/");
  client->println(version_id);
  client->println(""); // another cr lf as indication of end of header
}
static void sondeapi_send_next(WiFiClient * client, SondeInfo * s, struct st_sondeapi * conf, char *chunk, int chunklen, int first) {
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
static void sondeapi_send_last(WiFiClient * client, SondeInfo * s, struct st_sondeapi * conf) {
  // last chunk. just the closing "]" of the json request
  client->printf("1\r\n]\r\n0\r\n\r\n");
  Serial.printf("1\r\n]\r\n0\r\n\r\n");
}


// End of sondeapi v1 related codes
#endif
