/*
 * WebUI.cpp
 * Async HTTP server: configuration UI, status/live JSON, KML/GPX export and
 * the SPIFFS file editor.
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <WiFi.h>
#include <SPIFFS.h>
#include <ESPAsyncWebServer.h>

#include "WebUI.h"
#include "MySondy.h"
#include <memory>
#include <esp_heap_caps.h>
#include "../features.h"
#include "VersionInfo.h"
#include "MainState.h"
#include "Uplink.h"
#include "Sonde.h"
#include "Display.h"
#include "RS41.h"
#include "geteph.h"
#include "JsonUtil.h"
#include "InputKeys.h"
#include "FleetApi.h"
#include "SondeStore.h"
#include "Tune.h"
#include "SysLoad.h"
#include "FEATURE_SONDEHUB.h"
#include "GPSTask.h"   /* lastnmea[] */
#include <axp20x.h>

extern AXP20X_Class axp;
extern bool pmu_found;

#define ACCEPT_MIN_FREE  16384
#define ACCEPT_MIN_BLOCK 4096
static uint32_t acceptRefused = 0;

GuardedWebServer::GuardedWebServer(uint16_t port) : AsyncWebServer(port) {
  _server.onClient([](void *s, AsyncClient *c) {
    if (c == NULL) return;
    size_t freeHeap = ESP.getFreeHeap();
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    AsyncWebServerRequest *r = NULL;
    if (freeHeap >= ACCEPT_MIN_FREE && largest >= ACCEPT_MIN_BLOCK) {
      c->setRxTimeout(3);
      r = new (std::nothrow) AsyncWebServerRequest((AsyncWebServer *)s, c);
    }
    if (r == NULL) {
      if ((acceptRefused++ % 10) == 0)
        Serial.printf("WebUI: connection refused, heap %u largest %u (#%u)\n",
                      (unsigned)freeHeap, (unsigned)largest, (unsigned)acceptRefused);
      c->close(true);
      c->free();
      delete c;
    }
  }, this);
}

GuardedWebServer server(80);

/* defined in RX_FSK.ino */
extern unsigned long totalFrames;
extern unsigned long framesToday;
extern float lastBattVoltage;
extern boolean forceReloadScreenConfig;
extern int currentDisplay;
extern void setCurrentDisplay(int value);

// Read line from file, independent of line termination (LF or CR LF)
String readLine(Stream &stream) {
  String s = stream.readStringUntil('\n');
  int len = s.length();
  if (len == 0) return s;
  if (s.charAt(len - 1) == '\r') s.remove(len - 1);
  return s;
}

// Read line from file, without using dynamic memory allocation (String class)
// returns length line.
int readLine(Stream &stream, char *buffer, int maxlen) {
  /* readBytesUntil fills up to maxlen bytes, so the terminator needs a byte of
     its own - a full-length line used to write buffer[maxlen]. */
  int n = stream.readBytesUntil('\n', buffer, maxlen - 1);
  buffer[n] = 0;
  if (n <= 0) return 0;
  if (buffer[n - 1] == '\r') {
    buffer[n - 1] = 0;
    n--;
  }
  return n;
}





//trying to work around
//"assertion "heap != NULL && "free() target pointer is outside heap areas"" failed:"
// which happens if request->send is called in createQRGForm!?!??
// Shared scratch buffer for all generated HTML forms.
// Size is overridable at build time (CI builds use a smaller value); the
// default is unchanged. NOTE: no bounds checking is done on this buffer.
char message[MESSAGE_BUFSZ]; //needs to be large enough for all forms (not checked in code)

unsigned long pendingReboot = 0;
volatile bool channelListReloadPending = false;
// QRG form is currently about 24kb with 100 entries

///////////////////////// Functions for Reading / Writing QRG list from/to qrg.txt

void setupChannelList() {
  File file = SPIFFS.open("/qrg.txt", "r");
  if (!file) {
    Serial.println("There was an error opening the file '/qrg.txt' for reading");
    return;
  }
  int i = 0;
  char launchsite[17] = "                ";
  sonde.clearSonde();
  Serial.println("Reading channel config:");
  while (file.available()) {
    String line = readLine(file);   //file.readStringUntil('\n');
    String sitename;
    if (line[0] == '#') continue;
    char *space = strchr(line.c_str(), ' ');
    if (!space) continue;
    *space = 0;
    float freq = atof(line.c_str());
    SondeType type;
    if (space[1] == '4') {
      type = STYPE_RS41;
    } else if (space[1] == 'R') {
      type = STYPE_RS92;
    }
    else if (space[1] == 'D' || space[1] == '9' || space[1] == '6') {
      type = STYPE_DFM;
    }
    else if (space[1] == 'M') {
      type = STYPE_M10M20;
    }
    else if (space[1] == '2') {
      type = STYPE_M10M20;
    }
    else if (space[1] == '3') {
      type = STYPE_MP3H;
    }
    else if (space[1] == 'I') {
      type = STYPE_IMET4;
    }
    else continue;
    int active = space[3] == '+' ? 1 : 0;
    if (space[4] == ' ') {
      memset(launchsite, ' ', 16);
      strncpy(launchsite, space + 5, 16);
      if (sonde.config.debug == 1) {
        Serial.printf("Add %f - sondetype: %d (on/off: %d) - site #%d - name: %s\n ", freq, type, active, i, launchsite);
      }
    }
    sonde.addSonde(freq, type, active, launchsite);
    i++;
  }
  file.close();
}

const char *HTMLHEAD = "<html><head> <meta charset=\"UTF-8\"> <link rel=\"stylesheet\" type=\"text/css\" href=\"style.css?v=2\"><link rel=\"stylesheet\" href=\"https://maxcdn.bootstrapcdn.com/font-awesome/4.7.0/css/font-awesome.min.css\">";
void HTMLBODY(char *ptr, const char *which) {
  strcat(ptr, "<body class=\"owx-page\"><form class=\"wrapper\" action=\"");
  strcat(ptr, which);
  strcat(ptr, "\" method=\"post\"><div class=\"content\">");
}
void HTMLBODYEND(char *ptr) {
  strcat(ptr, "</div></form></body></html>");
}

const char *createQRGForm() {
  char *ptr = message;
  strcpy(ptr, HTMLHEAD);
#if FEATURE_API
  strcat(ptr, "<script src=\"owxapi.js\"></script></head>");
#else
  strcat(ptr, "<script src=\"rdz.js\"></script></head>");
#endif

  HTMLBODY(ptr, "qrg.html");
  //strcat(ptr, "<body><form class=\"wrapper\" action=\"qrg.html\" method=\"post\"><div class=\"content\"><table><tr><th>CH</th><th>Active</th><th>Frequency</th><th>Launchsite</th><th>Decoder</th></tr>");
  strcat(ptr, "<script>\nvar qrgs = [];\n");
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    SondeInfo *si = &sonde.sondeList[i];
    sprintf(ptr + strlen(ptr), "qrgs.push([%d, \"%.3f\", \"%s\", \"%c\"]);\n", si->active, si->freq, si->launchsite, sondeTypeChar[si->type] );
  }
  strcat(ptr, "</script>\n");
  strcat(ptr, "<div class=\"owx-card owx-compact\">"
              "<div class=\"owx-card-title\">Scan list <span class=\"owx-sub\">frequencies and decoders</span>"
              "<input type=\"submit\" class=\"save owx-head-save\" value=\"Save changes\"/></div>"
              "<div id=\"divTable\"></div></div>");
  strcat(ptr, "<script> qrgTable() </script>\n");
  /* no footer button here: the submit sits in the card header.
     HTMLBODYEND emits the </div> that closes .content. */
  HTMLBODYEND(ptr);
  Serial.printf("QRG form: size=%d bytes\n", strlen(message));
  return message;
}

static const char *createQRGWait() {
  char *ptr = message;
  strcpy(ptr, HTMLHEAD);
  strcat(ptr, "<meta http-equiv=\"refresh\" content=\"1;url=qrg.html\"></head>"
              "<body><div class=\"owx-card owx-compact\"><div class=\"owx-card-title\">"
              "Scan list saved <span class=\"owx-sub\">applying...</span></div></div></body></html>");
  return message;
}

const char *handleQRGPost(AsyncWebServerRequest * request) {
  char label[10];
  // parameters: a_i, f_1, t_i  (active/frequency/type)
  File file = SPIFFS.open("/qrg.txt", "w");
  if (!file) {
    Serial.println("Error while opening '/qrg.txt' for writing");
    return "Error while opening '/qrg.txt' for writing";
  }
  Serial.println("Handling post request");
#if 0
  int params = request->params();
  for (int i = 0; i < params; i++) {
    String pname = request->getParam(i)->name();
    Serial.println(pname.c_str());
  }
#endif
  for (int i = 1; i <= sonde.config.maxsonde; i++) {
    snprintf(label, 10, "A%d", i);
    AsyncWebParameter *active = request->getParam(label, true);
    snprintf(label, 10, "F%d", i);
    AsyncWebParameter *freq = request->getParam(label, true);
    snprintf(label, 10, "S%d", i);
    AsyncWebParameter *launchsite = request->getParam(label, true);
    if (!freq || !launchsite) continue;
    snprintf(label, 10, "T%d", i);
    AsyncWebParameter *type = request->getParam(label, true);
    if (!type) continue;
    String fstring = freq->value();
    String tstring = type->value();
    String sstring = launchsite->value();
    const char *fstr = fstring.c_str();
    const char *tstr = tstring.c_str();
    const char *sstr = sstring.c_str();
    if (*tstr == '6' || *tstr == '9') tstr = "D";
    Serial.printf("Processing a=%s, f=%s, t=%s, site=%s\n", active ? "YES" : "NO", fstr, tstr, sstr);
    char typech = tstr[0];
    file.printf("%3.3f %c %c %s\n", atof(fstr), typech, active ? '+' : '-', sstr);
  }
  file.close();

  Serial.println("Channel setup finished\n");
  channelListReloadPending = true;   /* loop() applies it, see WebUI.h */
  return "";
}


/////////////////// Functions for reading/writing Wifi networks from networks.txt

int nNetworks;
struct WifiNetwork networks[MAX_WIFI];

// FIXME: For now, we don't uspport wifi networks that contain newline or null characters
// ... would require a more sophisicated file format (currently one line SSID; one line Password
void setupWifiList() {
  File file = SPIFFS.open("/networks.txt", "r");
  if (!file) {
    Serial.println("There was an error opening the file '/networks.txt' for reading");
    networks[0].id = "RDZsonde";
    networks[0].pw = "RDZsonde";
    return;
  }
  int i = 0;

  /* networks[] holds MAX_WIFI entries; a longer networks.txt used to run past
     the end of the array and corrupt the heap. */
  while (file.available() && i < MAX_WIFI) {
    String line = readLine(file);  //file.readStringUntil('\n');
    if (!file.available()) break;
    networks[i].id = line;
    networks[i].pw = readLine(file); // file.readStringUntil('\n');
    i++;
  }
  if (file.available()) Serial.printf("networks.txt: more than %d entries, ignoring the rest\n", MAX_WIFI);
  nNetworks = i;
  Serial.print(i); Serial.println(" networks in networks.txt\n");
  for (int j = 0; j < i; j++) {
    Serial.println(networks[j].id);   /* never the password */
  }
}


/* Escape a string for use inside an HTML double-quoted attribute. */
static const char *htmlattr(const char *src, char *buf, size_t buflen) {
  size_t o = 0;
  if (!src) src = "";
  while (*src && o + 7 < buflen) {
    switch (*src) {
      case '"':  memcpy(buf + o, "&quot;", 6); o += 6; break;
      case '&':  memcpy(buf + o, "&amp;", 5);  o += 5; break;
      case '<':  memcpy(buf + o, "&lt;", 4);   o += 4; break;
      case '>':  memcpy(buf + o, "&gt;", 4);   o += 4; break;
      default:   buf[o++] = *src;
    }
    src++;
  }
  buf[o] = 0;
  return buf;
}

const char *createWIFIForm() {
  char *ptr = message;
  char esc[100];
  strcpy(ptr, HTMLHEAD); strcat(ptr, "</head>");
  HTMLBODY(ptr, "wifi.html");
  strcat(ptr, "<div class=\"owx-card owx-compact\">"
              "<div class=\"owx-card-title\">WiFi networks <span class=\"owx-sub\">access point and known stations</span>"
              "<input type=\"submit\" class=\"save owx-head-save\" value=\"Save changes\"/></div>"
              "<table class=\"owx-table owx-wifi\">"
              "<tr><th>Nr</th><th>SSID</th><th>Password</th></tr>");
  for (int i = 0; i < MAX_WIFI; i++) {
    strcat(ptr, "<tr><td class=\"owx-ch\">");
    if (i == 0) strcat(ptr, "<span class=\"owx-badge\">AP</span>");
    else sprintf(ptr + strlen(ptr), "%d", i);
    sprintf(ptr + strlen(ptr),
            "</td><td><input name=\"S%d\" type=\"text\" autocomplete=\"off\" spellcheck=\"false\" "
            "placeholder=\"%s\" value=\"%s\"/></td>",
            i + 1, i == 0 ? "access point name" : "network name",
            i < nNetworks ? htmlattr(networks[i].id.c_str(), esc, sizeof(esc)) : "");
    sprintf(ptr + strlen(ptr),
            "<td><input name=\"P%d\" type=\"text\" autocomplete=\"off\" spellcheck=\"false\" "
            "placeholder=\"open\" value=\"%s\"/></td></tr>",
            i + 1, i < nNetworks ? htmlattr(networks[i].pw.c_str(), esc, sizeof(esc)) : "");
  }
  strcat(ptr, "</table>"
              "<div class=\"owx-note\">Row <b>AP</b> is the receiver's own access point, used when no "
              "known network is in range. The other rows are tried in order. Leave a row empty to skip it. "
              "Changes take effect after a reboot.</div>"
              "</div>");
  /* the submit button sits in the card header; HTMLBODYEND closes .content */
  HTMLBODYEND(ptr);
  Serial.printf("WIFI form: size=%d bytes\n", strlen(message));
  return message;
}

const char *createSondeHubMap() {
  SondeInfo *s = &sonde.sondeList[0];
  char *ptr = message;
  strcpy(ptr, HTMLHEAD); strcat(ptr, "</head>");
  HTMLBODY(ptr, "map.html");
#if FEATURE_OPENWX
  sprintf(ptr + strlen(ptr), "<iframe src=\"http://mqtt.openwx.de\" style=\"border:0px solid #00A3D3;border-radius:0px;height:100vh\"></iframe>");
#else
  if (!sonde.config.sondehub.active) {
    strcat(ptr, "<div class=\"warning\">NOTE: SondeHub uploading is not enabled, detected sonde will not be visable on map</div>");
    if ((*s->d.ser == 0) && ( !isnan(sonde.config.rxlat))) {
      sprintf(ptr + strlen(ptr), "<iframe src=\"https://sondehub.org/#!mc=%f,%f&mz=8\" style=\"border:1px solid #00A3D3;border-radius:20px;height:95vh\"></iframe>", sonde.config.rxlat, sonde.config.rxlon);
    } else {
      sprintf(ptr + strlen(ptr), "<iframe src=\"https://sondehub.org/%s\" style=\"border:1px solid #00A3D3;border-radius:20px;height:95vh\"></iframe>", s->d.ser);
    }
  } else {
    if ((*s->d.ser == 0) && (!isnan(sonde.config.rxlat))) {
      sprintf(ptr, "<iframe src=\"https://sondehub.org/#!mc=%f,%f&mz=8\" style=\"border:1px solid #00A3D3;border-radius:20px;height:98vh;width:100%%\"></iframe>", sonde.config.rxlat, sonde.config.rxlon);
    } else {
      sprintf(ptr, "<iframe src=\"https://sondehub.org/%s\" style=\"border:1px solid #00A3D3;border-radius:20px;height:98vh;width:100%%\"></iframe>", s->d.ser);
    }
  }
#endif
  HTMLBODYEND(ptr);
  return message;
}

const char *handleWIFIPost(AsyncWebServerRequest * request) {
  char label[10];
  // parameters: a_i, f_1, t_i  (active/frequency/type)
#if 1
  File f = SPIFFS.open("/networks.txt", "w");
  if (!f) {
    Serial.println("Error while opening '/networks.txt' for writing");
    return "Error while opening '/networks.txt' for writing";
  }
#endif
  Serial.println("Handling post request");
#if 0
  int params = request->params();
  for (int i = 0; i < params; i++) {
    String param = request->getParam(i)->name();
    Serial.println(param.c_str());
  }
#endif
  for (int i = 1; i <= MAX_WIFI; i++) {
    snprintf(label, 10, "S%d", i);
    AsyncWebParameter *ssid = request->getParam(label, true);
    if (!ssid) continue;
    snprintf(label, 10, "P%d", i);
    AsyncWebParameter *pw = request->getParam(label, true);
    if (!pw) continue;
    String sstring = ssid->value();
    String pstring = pw->value();
    const char *sstr = sstring.c_str();
    const char *pstr = pstring.c_str();
    if (strlen(sstr) == 0) continue;
    Serial.printf("Processing S=%s, P=%s\n", sstr, pstr);
    f.printf("%s\n%s\n", sstr, pstr);
  }
  f.close();
  setupWifiList();
  return "";
}

// Show current status
void addSondeStatus(char *ptr, int i)
{
  struct tm ts;
  SondeInfo *s = &sonde.sondeList[i];
  SondeType t = sonde.realType(s);
  const char *badge = "owx-none";
  switch (t) {
    case STYPE_RS41: badge = "owx-rs41"; break;
    case STYPE_RS92: badge = "owx-rs92"; break;
    case STYPE_DFM:  badge = "owx-dfm";  break;
    case STYPE_M10:  badge = "owx-m10";  break;
    case STYPE_M20:  case STYPE_M10M20: badge = "owx-m20"; break;
    case STYPE_MP3H: badge = "owx-mp3h"; break;
    case STYPE_IMET4: badge = "owx-imet"; break;
    default: break;
  }
  bool live = s->d.validID;

  sprintf(ptr + strlen(ptr), "<div class=\"owx-sonde%s\">", live ? "" : " owx-idle");
  sprintf(ptr + strlen(ptr), "<div class=\"owx-sonde-head\"><span class=\"owx-freq\">%3.3f MHz</span>"
          "<span class=\"owx-badge %s\">%s</span></div>",
          s->freq, badge, sondeTypeLongStr[t]);

  strcat(ptr, "<div class=\"owx-grid\">");
  sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Sonde ID</span><span class=\"v\">%s</span></div>",
          live ? s->d.id : "&mdash;");
  if (live && strcmp(s->d.id, s->d.ser) != 0 && (TYPE_IS_DFM(s->type) || TYPE_IS_METEO(s->type) || s->type == STYPE_MP3H || s->type == STYPE_IMET4))
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Serial</span><span class=\"v\">%s</span></div>", s->d.ser);
  sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Launch site</span><span class=\"v\">%s</span></div>",
          *s->launchsite ? s->launchsite : "&mdash;");
  if (VALIDPOS(s->d.validPos))
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Position</span><span class=\"v\">%.6f, %.6f</span></div>",
            s->d.lat, s->d.lon);
  else
    strcat(ptr, "<div class=\"owx-kv\"><span class=\"k\">Position</span><span class=\"v\">&mdash;</span></div>");
  if (VALIDALT(s->d.validPos))
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Altitude</span><span class=\"v\">%.0f m</span></div>", s->d.alt);
  sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">RSSI</span><span class=\"v\">%d dBm</span></div>", -s->rssi / 2);
  sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Frame</span><span class=\"v\">%u</span></div>", s->d.frame);
  sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Satellites</span><span class=\"v\">%d</span></div>", s->d.sats);
  if (s->d.validTime) {
    const time_t tt = s->d.time;
    ts = *gmtime(&tt);
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">GPS time</span><span class=\"v\">%04d-%02d-%02d %02d:%02d:%02d</span></div>",
            ts.tm_year + 1900, ts.tm_mon + 1, ts.tm_mday, ts.tm_hour, ts.tm_min, ts.tm_sec);
  }
  if (s->type == STYPE_RS41 && live) {
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Burst / launch KT</span><span class=\"v\">%d / %d</span></div>",
            s->d.burstKT, s->d.launchKT);
    sprintf(ptr + strlen(ptr), "<div class=\"owx-kv\"><span class=\"k\">Countdown</span><span class=\"v\">%d s (%ds ago)</span></div>",
            s->d.countKT, ((uint16_t)s->d.frame - s->d.crefKT));
  }
  strcat(ptr, "</div>");

  if (live) {
    strcat(ptr, "<div class=\"owx-links\">");
    sprintf(ptr + strlen(ptr), "<a href=\"dashboard.html?sonde=%s\" target=\"_top\">Dashboard</a>", s->d.id);
    if (VALIDPOS(s->d.validPos))
      sprintf(ptr + strlen(ptr), "<a target=\"_empty\" href=\"geo:%.6f,%.6f\">GEO-App</a>", s->d.lat, s->d.lon);
#if FEATURE_OPENWX
    sprintf(ptr + strlen(ptr), "<a target=\"_empty\" href=\"https://v2.openwx.de/start.php?sonde=%s\">OpenWX</a>", s->d.id);
    sprintf(ptr + strlen(ptr), "<a target=\"_empty\" href=\"https://v2.openwx.de/archive.php?debug=%s\">OWX Archive</a>", s->d.id);
#else
    sprintf(ptr + strlen(ptr), "<a target=\"_empty\" href=\"https://radiosondy.info/sonde_archive.php?sondenumber=%s\">radiosondy.info</a>", s->d.id);
    sprintf(ptr + strlen(ptr), "<a target=\"_empty\" href=\"https://tracker.sondehub.org/%s\">SondeHub</a>", s->d.ser);
#endif
    strcat(ptr, "</div>");
  }
  strcat(ptr, "</div>\n");
}

const char *createStatusForm() {
  char *ptr = message;
  strcpy(ptr, HTMLHEAD);
  strcat(ptr, "<meta http-equiv=\"refresh\" content=\"5\"></head><body class=\"owx-page\">");

  /* One card is roughly 2 kB. The form buffer is shared and unbounded elsewhere,
   * so stop before it can overflow rather than corrupting the heap. */
  const size_t RESERVE = 2600;
  int shown = 0, skipped = 0;
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    int snum = (i + sonde.currentSonde) % sonde.config.maxsonde;
    if (!sonde.sondeList[snum].active) continue;
    if (strlen(message) + RESERVE >= MESSAGE_BUFSZ) { skipped++; continue; }
    addSondeStatus(ptr, snum);
    shown++;
  }
  if (skipped)
    sprintf(ptr + strlen(ptr), "<div class=\"owx-empty\">%d further channel%s not shown: page limit reached.</div>",
            skipped, skipped == 1 ? "" : "s");
  if (!shown) strcat(ptr, "<div class=\"owx-empty\">No channel is active. Enable one on the QRG page.</div>");
  strcat(ptr, "</body></html>");
  Serial.printf("Status form: size=%d bytes\n", strlen(message));
  return message;
}

/* -1 = not built in or switched off, 0 = configured but not up, 1 = up.
   The live map turns these into the MQTT and SondeHub rows of System Health. */
#if FEATURE_MQTT
#include "mqtt.h"
extern MQTT mqttclient;        /* RX_FSK.ino */
extern boolean mqttEnabled;    /* RX_FSK.ino */
#endif

static int mqttHealth() {
#if FEATURE_MQTT
  if (!sonde.config.mqtt.active || !mqttEnabled) return -1;
  return mqttclient.mqttClient.connected() ? 1 : 0;
#else
  return -1;
#endif
}
/* -1 = feature off, 0 = enabled but the connection is down, 1 = uploading.
   "Enabled" alone said nothing about whether frames were reaching SondeHub,
   which is exactly the failure this row exists to show. */
static int sondehubHealth() {
#if FEATURE_SONDEHUB
  if (!sonde.config.sondehub.active) return -1;
  return sondehubState() == 0 /* SH_DISCONNECTED */ ? 0 : 1;
#else
  return -1;
#endif
}
/* "active, 249/249 sent, no lost, no t/o" - enough to tell a healthy uploader
   from one that is dropping frames, without opening the serial console. The
   internal FSM state is not what this row is asking: idle between batches is
   as healthy as mid-batch, so both read "active". */
static const char *sondehubDetail() {
  static char buf[72];
#if FEATURE_SONDEHUB
  const struct ShStats *st = sondehubStats();
  char lost[16], tout[16];
  if (st->dropped) snprintf(lost, sizeof(lost), "%lu lost", (unsigned long)st->dropped);
  else             strcpy(lost, "no lost");
  if (st->timeouts) snprintf(tout, sizeof(tout), "%lu t/o", (unsigned long)st->timeouts);
  else              strcpy(tout, "no t/o");
  snprintf(buf, sizeof(buf), "%s, %lu/%lu sent, %s, %s",
           sondehubState() == 0 /* SH_DISCONNECTED */ ? "offline" : "active",
           (unsigned long)st->uploaded, (unsigned long)st->offered, lost, tout);
#else
  buf[0] = 0;
#endif
  return buf;
}

const char *createLiveJson() {
  char *ptr = message;
  strcpy(ptr, "{");

  char jbuf[192];
  SondeInfo *s = &sonde.sondeList[sonde.currentSonde];
  sprintf(ptr + strlen(ptr), "\"sonde\": {\"rssi\": %d, \"vframe\": %d, \"time\": %d,\"id\": \"%s\", \"freq\": %3.3f, \"type\": \"%s\"",
          s->rssi, s->d.vframe, s->d.time, jsonstr(s->d.id, jbuf, sizeof(jbuf)), s->freq, sondeTypeName(sonde.realType(s)));

  if ( !isnan(s->d.lat) && !isnan(s->d.lon) )
    sprintf(ptr + strlen(ptr), ", \"lat\": %.6f, \"lon\": %.6f", s->d.lat, s->d.lon);
  if ( !isnan(s->d.alt) )
    sprintf(ptr + strlen(ptr), ", \"alt\": %.0f", s->d.alt);
  if ( !isnan(s->d.dir) )
    sprintf(ptr + strlen(ptr), ", \"dir\": %.0f", s->d.dir);
  if ( !isnan(s->d.vs) )
    sprintf(ptr + strlen(ptr), ", \"climb\": %.1f", s->d.vs);
  if ( !isnan(s->d.hs) )
    sprintf(ptr + strlen(ptr), ", \"speed\": %.1f", s->d.hs);

  sprintf(ptr + strlen(ptr), ", \"launchsite\": \"%s\", \"res\": %d }", jsonstr(s->launchsite, jbuf, sizeof(jbuf)), s->rxStat[0]);

  if (gpsPos.valid) {
    sprintf(ptr + strlen(ptr), ", \"gps\": {\"lat\": %g, \"lon\": %g, \"alt\": %d, \"sat\": %d, \"speed\": %g, \"dir\": %d, \"hdop\": %d }", gpsPos.lat, gpsPos.lon, gpsPos.alt, gpsPos.sat, gpsPos.speed, gpsPos.course, gpsPos.hdop);
    //}
  } else {
    // no GPS position, but maybe a fixed position
    if ((!isnan(sonde.config.rxlat)) && (!isnan(sonde.config.rxlon))) {
      int alt = isnan(sonde.config.rxalt) ? 0 : (int)sonde.config.rxalt;
      sprintf(ptr + strlen(ptr), ", \"gps\": {\"lat\": %g, \"lon\": %g, \"alt\": %d, \"sat\": 0, \"speed\": 0, \"dir\": 0, \"hdop\": 0 }", sonde.config.rxlat, sonde.config.rxlon, alt);
    }

  }

  /* Receiver status, used by the livemap sidebar and the gateway popup */
  {
    /* Sampled by loop() under axpSemaphore; reading the PMU from this task
       would interleave with the interrupt handler's register reads. */
    float batt = lastBattVoltage;

    const char *call = stationCallsign();
    const char *board = hardwareName(sonde.config.board, sonde.fingerprint, fingerprintValue, fingerprintText);
    const char *antenna = "";
    /* one buffer per argument: they are all evaluated before the call, so
       reusing jbuf made two fields print the same string */
    char jbuf2[192], jbuf3[192], jbuf4[192], jbuf5[192];
#if FEATURE_OPENWX
    antenna = sonde.config.openwx.antenna;
#elif FEATURE_SONDEHUB
    antenna = sonde.config.sondehub.antenna;
#endif
    sprintf(ptr + strlen(ptr), ", \"rx\": {\"name\": \"%s\", \"version\": \"%s\", \"fs\": \"%c%d\", \"call\": \"%s\", \"board\": \"%s\", \"antenna\": \"%s\", \"radio\": \"SX1276/78 FSK\", \"uptime\": %lu, \"heap\": %u, \"ip\": \"%s\", \"ap\": %d, \"wifirssi\": %d, \"nsonde\": %d, \"current\": %d, \"frames\": %lu, \"eph\": \"%s\", \"host\": \"%s\", \"map\": \"%s\", \"batt\": %.2f, \"nmea\": \"%s\", \"sw\": \"%s %s\", \"mqtt\": %d, \"shub\": %d, \"shubinfo\": \"%s\", \"fstotal\": %u, \"fsused\": %u, \"heapsize\": %u, \"cpu\": %d, \"today\": %lu}",
            version_name, version_id, SPIFFS_MAJOR + 'A' - 1, SPIFFS_MINOR,
            jsonstr(call, jbuf, sizeof(jbuf)),
            jsonstr(board, jbuf2, sizeof(jbuf2)),
            jsonstr(antenna, jbuf3, sizeof(jbuf3)),
            (unsigned long)(millis() / 1000), (unsigned)ESP.getFreeHeap(),
            sonde.ipaddr.c_str(), sonde.isAP ? 1 : 0, (int)WiFi.RSSI(),
            sonde.config.maxsonde, sonde.currentSonde, totalFrames, ephtxt[ephstate],
            jsonstr(sonde.config.mdnsname, jbuf4, sizeof(jbuf4)), map_name,
            batt, jsonstr(lastnmea, jbuf5, sizeof(jbuf5)),
            version_name, version_short,
            mqttHealth(), sondehubHealth(), sondehubDetail(),
            (unsigned)SPIFFS.totalBytes(), (unsigned)SPIFFS.usedBytes(),
            (unsigned)ESP.getHeapSize(), sysLoadCpuPercent(), framesToday);
  }

  /* Full scan list, so the map can show every channel and not just the tuned one */
  strcat(ptr, ", \"sondes\": [");
  /* A fully populated channel is about 350 bytes, so at a large maxsonde this
     list alone can outgrow the shared buffer. Stop while a complete entry plus
     the closing brackets still fit, rather than truncating the JSON into
     something the map cannot parse. */
  const size_t LJ_RESERVE = 420;
  int first = 1, ljskipped = 0;
  for (int i = 0; i < sonde.config.maxsonde; i++) {
    SondeInfo *si = &sonde.sondeList[i];
    if (!si->active) continue;
    if (strlen(message) + LJ_RESERVE >= MESSAGE_BUFSZ) { ljskipped++; continue; }
    ptr = message + strlen(message);
    sprintf(ptr, "%s{\"ch\": %d, \"freq\": %3.3f, \"type\": \"%s\", \"launchsite\": \"%s\", \"rssi\": %d, \"res\": %d, \"tuned\": %d",
            first ? "" : ",", i, si->freq, sondeTypeName(sonde.realType(si)),
            jsonstr(si->launchsite, jbuf, sizeof(jbuf)), si->rssi, si->rxStat[0],
            i == sonde.currentSonde ? 1 : 0);
    first = 0;
    if (si->d.validID)
    {
      char jb2[64];
      sprintf(ptr + strlen(ptr), ", \"id\": \"%s\", \"ser\": \"%s\"",
              jsonstr(si->d.id, jbuf, sizeof(jbuf)), jsonstr(si->d.ser, jb2, sizeof(jb2)));
    }
    if (VALIDPOS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"lat\": %.6f, \"lon\": %.6f", si->d.lat, si->d.lon);
    if (VALIDALT(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"alt\": %.0f", si->d.alt);
    if (VALIDVS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"climb\": %.1f", si->d.vs);
    if (VALIDHS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"speed\": %.1f", si->d.hs);
    if (VALIDDIR(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"dir\": %.0f", si->d.dir);
    if (VALIDSATS(si->d.validPos))
      sprintf(ptr + strlen(ptr), ", \"sats\": %d", si->d.sats);
    if (!isnan(si->d.temperature))
      sprintf(ptr + strlen(ptr), ", \"temp\": %.1f", si->d.temperature);
    if (!isnan(si->d.relativeHumidity))
      sprintf(ptr + strlen(ptr), ", \"hum\": %.1f", si->d.relativeHumidity);
    if (!isnan(si->d.pressure))
      sprintf(ptr + strlen(ptr), ", \"pressure\": %.2f", si->d.pressure);
    if (!isnan(si->d.batteryVoltage) && si->d.batteryVoltage > 0)
      sprintf(ptr + strlen(ptr), ", \"batt\": %.2f", si->d.batteryVoltage);
    /* state: -1 never tuned, 0 no signal, 1 receiving; "since" = seconds in that state */
    sprintf(ptr + strlen(ptr), ", \"time\": %u, \"frame\": %u, \"state\": %d",
            (unsigned)si->d.time, (unsigned)si->d.frame, (int)si->lastState);
    if (si->lastState >= 0)
      sprintf(ptr + strlen(ptr), ", \"since\": %lu",
              (unsigned long)((millis() - (si->lastState == 1 ? si->rxStart : si->norxStart)) / 1000));
    strcat(ptr, "}");
  }
  strcat(message, "]");
  if (ljskipped)
    Serial.printf("live.json: %d channel(s) omitted, buffer limit reached\n", ljskipped);

  strcat(message, "}");
  return message;
}
///////////////////// Config form


void setupConfigData() {
  File file = SPIFFS.open("/config.txt", "r");
  if (!file) {
    Serial.println("There was an error opening the file '/config.txt' for reading");
    return;
  }
  while (file.available()) {
    String line = readLine(file);  //file.readStringUntil('\n');
    sonde.setConfig(line.c_str());
  }
  sonde.checkConfig(); // eliminate invalid entries
#if FEATURE_SONDEHUB || FEATURE_API
  apiImportInterval = 15;   // refresh now in 5 seconds ## DL2MF -> changed to 15 sec!!
#endif
}


struct st_configitems config_list[] = {
  /* General config settings */
  {"wifi", 0, &sonde.config.wifi},
  {"debug", 0, &sonde.config.debug},
  {"maxsonde", 0, &sonde.config.maxsonde},
  {"rxlat", -7, &sonde.config.rxlat},
  {"rxlon", -7, &sonde.config.rxlon},
  {"rxalt", -7, &sonde.config.rxalt},
  {"screenfile", 0, &sonde.config.screenfile},
  {"owxscreens", 0, &sonde.config.owxscreens},
  {"display", -6, sonde.config.display},
  /* Spectrum display settings */
  {"spectrum", 0, &sonde.config.spectrum},
  {"startfreq", 0, &sonde.config.startfreq},
  {"channelbw", 0, &sonde.config.channelbw},
  {"marker", 0, &sonde.config.marker},
  {"noisefloor", 0, &sonde.config.noisefloor},
  /* decoder settings */
  {"freqofs", 0, &sonde.config.freqofs},
  {"rxgain", 0, &sonde.config.rxgain},
  {"rs41.agcbw", 0, &sonde.config.rs41.agcbw},
  {"rs41.rxbw", 0, &sonde.config.rs41.rxbw},
  {"rs92.rxbw", 0, &sonde.config.rs92.rxbw},
  {"rs92.alt2d", 0, &sonde.config.rs92.alt2d},
  {"dfm.agcbw", 0, &sonde.config.dfm.agcbw},
  {"dfm.rxbw", 0, &sonde.config.dfm.rxbw},
  {"m10m20.agcbw", 0, &sonde.config.m10m20.agcbw},
  {"m10m20.rxbw", 0, &sonde.config.m10m20.rxbw},
  {"mp3h.agcbw", 0, &sonde.config.mp3h.agcbw},
  {"mp3h.rxbw", 0, &sonde.config.mp3h.rxbw},
  {"imet4.agcbw", 0, &sonde.config.imet4.agcbw},
  {"imet4.rxbw", 0, &sonde.config.imet4.rxbw},
  {"ephftp", 79, &sonde.config.ephftp},
  /* Station identity and position */
  {"call", 15, &sonde.config.call},
  {"rxgps", -3, &sonde.config.rxgps},
#if FEATURE_MQTT
  /* MQTT */
  {"mqtt.active", -3, &sonde.config.mqtt.active},
  {"mqtt.id", 63, &sonde.config.mqtt.id},
  {"mqtt.host", 63, &sonde.config.mqtt.host},
  {"mqtt.port", 0, &sonde.config.mqtt.port},
  {"mqtt.username", 63, &sonde.config.mqtt.username},
  {"mqtt.password", 63, &sonde.config.mqtt.password},
  {"mqtt.prefix", 63, &sonde.config.mqtt.prefix},
#endif
#if FEATURE_OPENWX
  /* OpenWX */
  {"openwx.active", -3, &sonde.config.openwx.active},
  {"openwx.host", 63, &sonde.config.openwx.host},
  {"openwx.status", 0, &sonde.config.openwx.status},
  {"openwx.password", 63, &sonde.config.openwx.password},
  {"openwx.antenna", 63, &sonde.config.openwx.antenna},
  {"openwx.email", 63, &sonde.config.openwx.email},
#endif
#if FEATURE_AWTRIX
  {"iot.active", -3, &sonde.config.iot.active},
  {"iot.host", 63, &sonde.config.iot.host},
  {"iot.port", 0, &sonde.config.iot.port},
  {"iot.username", 63, &sonde.config.iot.username},
  {"iot.password", 63, &sonde.config.iot.password},
  {"iot.prefix", 63, &sonde.config.iot.prefix},
  {"iot.iconid", 0, &sonde.config.iot.iconid},  
  {"iot.iconmode", -3, &sonde.config.iot.iconmode},
  {"iot.repeat", -3, &sonde.config.iot.repeat},
  {"iot.hold", -3, &sonde.config.iot.hold},
  {"iot.lat1", -7, &sonde.config.iot.lat1},
  {"iot.lon1", -7, &sonde.config.iot.lon1},
  {"iot.lat2", -7, &sonde.config.iot.lat2},
  {"iot.lon2", -7, &sonde.config.iot.lon2},
  {"iot.info_alt", 0, &sonde.config.iot.info_alt},
  {"iot.alarm_alt", 0, &sonde.config.iot.alarm_alt},  
#endif
#if FEATURE_API
  /* Import API */
  {"sondeapi.active", -3, &sonde.config.sondeapi.active},
  {"sondeapi.host", 63, &sonde.config.sondeapi.host},
  {"sondeapi.fiactive", -3, &sonde.config.sondeapi.fiactive},
  {"sondeapi.fiinterval", 0, &sonde.config.sondeapi.fiinterval},
  {"sondeapi.fimaxdist", 0, &sonde.config.sondeapi.fimaxdist},
  {"sondeapi.fimaxage", -7, &sonde.config.sondeapi.fimaxage},
#endif
  /* Hardware dependeing settings */
  {"board", 0, &sonde.config.board},
  {"disptype", 0, &sonde.config.disptype},
  {"norx_timeout", 0, &sonde.config.norx_timeout},
  {"oled_sda", 0, &sonde.config.oled_sda},
  {"oled_scl", 0, &sonde.config.oled_scl},
  {"oled_rst", 0, &sonde.config.oled_rst},
  {"tft_rs", 0, &sonde.config.tft_rs},
  {"tft_cs", 0, &sonde.config.tft_cs},
  {"tft_orient", 0, &sonde.config.tft_orient},
  {"tft_spifreq", 0, &sonde.config.tft_spifreq},
  {"button_pin", -4, &sonde.config.button_pin},
  {"button2_pin", -4, &sonde.config.button2_pin},
  {"button2_axp", 0, &sonde.config.button2_axp},
  {"touch_thresh", 0, &sonde.config.touch_thresh},
  {"power_pout", 0, &sonde.config.power_pout},
  {"led_pout", 0, &sonde.config.led_pout},
  {"gps_rxd", 0, &sonde.config.gps_rxd},
  {"gps_txd", 0, &sonde.config.gps_txd},
  {"batt_adc", 0, &sonde.config.batt_adc},
#if 1
  {"sx1278_ss", 0, &sonde.config.sx1278_ss},
  {"sx1278_miso", 0, &sonde.config.sx1278_miso},
  {"sx1278_mosi", 0, &sonde.config.sx1278_mosi},
  {"sx1278_sck", 0, &sonde.config.sx1278_sck},
#endif
  {"mdnsname", 14, &sonde.config.mdnsname},

#if FEATURE_MYSONDY
  /* MySondy Go protocol */
  {"mysondy.active", -3, &sonde.config.mysondy.active},
  {"mysondy.ble", -3, &sonde.config.mysondy.ble},
  {"mysondy.nus", -3, &sonde.config.mysondy.nus},
  {"mysondy.blegen", -3, &sonde.config.mysondy.blegen},
  {"mysondy.bledelay", -3, &sonde.config.mysondy.bledelay},
  {"mysondy.call", 9, &sonde.config.mysondy.call},
  {"mysondy.ver", 7, &sonde.config.mysondy.ver},
  {"mysondy.blefull", -3, &sonde.config.mysondy.blefull},
  {"mysondy.blelive", -3, &sonde.config.mysondy.blelive},
  {"mysondy.bleidle", -3, &sonde.config.mysondy.bleidle},
#endif

#if FEATURE_SONDEHUB
  /* SondeHub settings */
  {"sondehub.active", -3, &sonde.config.sondehub.active},
  {"sondehub.chase", 0, &sonde.config.sondehub.chase},
  {"sondehub.host", 63, &sonde.config.sondehub.host},
  {"sondehub.software", 23, &sonde.config.sondehub.software},
  {"sondehub.swversion", 15, &sonde.config.sondehub.swversion},
  {"sondehub.callsign", 63, &sonde.config.sondehub.callsign},
  {"sondehub.antenna", 63, &sonde.config.sondehub.antenna},
  {"sondehub.email", 63, &sonde.config.sondehub.email},
#endif
};

const int N_CONFIG = (sizeof(config_list) / sizeof(struct st_configitems));

/* Cache key for the SPIFFS assets: changes with every firmware build and with
 * every SPIFFS image, so a long max-age never serves a stale file. */
static void assetVersion(char *ptr) {
  sprintf(ptr + strlen(ptr), "%s-%c%d", version_id, SPIFFS_MAJOR + 'A' - 1, SPIFFS_MINOR);
}

/* Configuration page.
 *
 * Rendered as an OpenWXSDR style modal: the firmware emits only the current
 * values, data/cfg.js supplies the sections, labels and control types. That
 * keeps this buffer at roughly 2 kB regardless of how rich the dialog is.
 */
/* embed: the page is being shown inside the live map's Configuration modal.
   It then drops its own card and header (the modal supplies both), keeps its
   POST inside the frame, and asks the parent to close instead of navigating
   the whole window to index.html - which is what the standalone Close does. */
const char *createConfigForm(int saved, int embed) {
  char *ptr = message;
  strcpy(ptr,
    "<!DOCTYPE html><html><head><meta charset=\"UTF-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<title>OpenWXTTGO Configuration</title>"
    "<link rel=\"stylesheet\" href=\"cfgbase.css\">"
    "<link href=\"https://cdn.jsdelivr.net/npm/bootstrap@5.3.0/dist/css/bootstrap.min.css\" rel=\"stylesheet\">"
    "<link rel=\"stylesheet\" href=\"https://cdn.jsdelivr.net/npm/bootstrap-icons@1.11.0/font/bootstrap-icons.css\">"
    "<link rel=\"stylesheet\" href=\"style.css?v=");
  assetVersion(ptr);
  strcat(ptr, "\"></head>");
  strcat(ptr, embed ? "<body class=\"owx-cfg owx-embed\">"
                      "<form action=\"config.html?embed=1\" method=\"post\" novalidate>"
                    : "<body class=\"owx-cfg\">"
                      "<form action=\"config.html\" method=\"post\" novalidate>");
  strcat(ptr, "<div class=\"modal-dialog modal-lg\"><div class=\"modal-content\">");
  if (!embed) strcat(ptr,
    "<div class=\"modal-header\">"
    "<h5 class=\"modal-title\"><i class=\"bi bi-gear-wide-connected\"></i> Configuration</h5>"
    "<a class=\"btn-close\" href=\"index.html\" aria-label=\"Close\" onclick=\"return cfClose()\"></a></div>");
  strcat(ptr,
    "<div class=\"modal-body p-0\">"
    "<div id=\"cfgMsg\" class=\"px-3 pt-3\"></div>"
    "<ul class=\"nav nav-tabs px-3 pt-3\" id=\"cfgTabs\" role=\"tablist\"></ul>"
    "<div class=\"tab-content p-3\" id=\"cfgPanes\"></div></div>"
    "<div class=\"modal-footer\">");
  strcat(ptr, embed
    ? "<a class=\"btn btn-secondary\" href=\"#\" onclick=\"return cfClose(1)\">Close</a>"
    : "<a class=\"btn btn-secondary\" href=\"index.html\" onclick=\"return cfClose()\">Close</a>");
  strcat(ptr,
    "<button type=\"submit\" class=\"btn btn-warning text-dark\" onclick=\"return cfSubmit(this)\">"
    "<i class=\"bi bi-save\"></i> Save changes</button></div>"
    "</div></div></form>\n<script>\n");

  sprintf(ptr + strlen(ptr), "var scr=\"Screen layouts in /DATA/screens%d.txt", Display::getScreenIndex(sonde.config.screenfile));
  for (int i = 0; i < disp.nLayouts; i++) {
    sprintf(ptr + strlen(ptr), "&nbsp; ▸ %d=%s", i, disp.layouts[i].label);
  }
  strcat(ptr, "\";\n");

  sprintf(ptr + strlen(ptr), "var cfsaved=%d;\nvar cf=new Map();\n", saved);
  for (int i = 0; i < N_CONFIG; i++) {
    sprintf(ptr + strlen(ptr), "cf.set(\"%s\", \"", config_list[i].name);
    switch (config_list[i].type) {
      case -4:
      case -3:
      case -2:
      case 0:
        sprintf(ptr + strlen(ptr), "%d", *(int *)config_list[i].data);
        break;
      case -6: // list
        {
          int8_t *l = (int8_t *)config_list[i].data;
          if (*l == -1) strcat(ptr, "0");
          else {
            sprintf(ptr + strlen(ptr), "%d", l[0]);
            l++;
          }
          while (*l != -1) {
            sprintf(ptr + strlen(ptr), ",%d", *l);
            l++;
          }
        }
        break;
      case -7: // double
        if (!isnan(*(double *)config_list[i].data))
          sprintf(ptr + strlen(ptr), "%g", *(double *)config_list[i].data);
        break;
      default: // string
        {
          char esc[130];
          strcat(ptr, jsonstr((char *)config_list[i].data, esc, sizeof(esc)));
        }
    }
    strcat(ptr, "\");\n");
  }
  strcat(ptr, "</script>\n<script src=\"cfg.js?v=");
  assetVersion(ptr);
  strcat(ptr, "\"></script>\n<script>try{configModal()}catch(e){"
              "document.getElementById('cfgMsg').innerHTML='<div class=\"alert alert-danger py-2 mb-0\">"
              "Could not load <code>cfg.js</code> from the receiver. "
              "<a href=\"config.html\">Reload</a></div>'}</script>\n</body></html>");
  Serial.printf("Config form: size=%d bytes\n", strlen(message));
  return message;
}

const char *handleConfigPost(AsyncWebServerRequest * request) {
  // parameters: a_i, f_1, t_i  (active/frequency/type)
  Serial.println("Handling post request");
#if 1
  File f = SPIFFS.open("/config.txt", "w");
  if (!f) {
    Serial.println("Error while opening '/config.txt' for writing");
    return "Error while opening '/config.txt' for writing";
  }
#endif
  Serial.println("File open for writing.");
  int params = request->params();
#if 0
  for (int i = 0; i < params; i++) {
    String param = request->getParam(i)->name();
    Serial.println(param.c_str());
  }
#endif
  for (int i = 0; i < params; i++) {
    String strlabel = request->getParam(i)->name();
    const char *label = strlabel.c_str();
    if (label[strlen(label) - 1] == '#') continue;
    AsyncWebParameter *value = request->getParam(label, true);
    if (!value) continue;
    String strvalue = value->value();
    if ( strcmp(label, "button_pin") == 0 ||
         strcmp(label, "button2_pin") == 0) {
      AsyncWebParameter *touch = request->getParam(strlabel + "#", true);
      if (touch) {
        int i = atoi(strvalue.c_str());
        if (i != -1 && i != 255) i += 128;
        strvalue = String(i);
      }
    }
    Serial.printf("Processing %s=%s\n", label, strvalue.c_str());
    //int wlen = f.printf("%s=%s\n", config_list[idx].name, strvalue.c_str());
    int wlen = f.printf("%s=%s\n", label, strvalue.c_str());
    Serial.printf("Written bytes: %d\n", wlen);
  }
  Serial.printf("Flushing file\n");
  f.flush();
  Serial.printf("Closing file\n");
  f.close();
  Serial.printf("Re-reading file file\n");
  setupConfigData();
  return "";
}

const char *ctrlid[] = {"rx", "scan", "spec", "wifi", "rx2", "scan2", "spec2", "wifi2", "reboot"};

const char *ctrllabel[] = {"Receiver / next freq.", "Scanner", "Spectrum", "WiFi",
                           "Next screen", "Button 2 double", "Button 2 medium", "Button 2 long",
                           "Reboot"
                          };

/* FontAwesome 4.7 glyph per action, in the same order as ctrlid[] */
const char *ctrlicon[] = {"fa-crosshairs", "fa-search", "fa-signal", "fa-wifi",
                          "fa-desktop", "fa-clone", "fa-hand-pointer-o", "fa-hourglass-half",
                          "fa-power-off"
                         };

const char *ctrlhint[] = {"short keypress", "double keypress", "medium keypress", "long keypress",
                          "short keypress", "double keypress", "medium keypress", "long keypress",
                          "restart the receiver"
                         };

static void ctrlButton(char *ptr, int i, const char *extra) {
  sprintf(ptr + strlen(ptr),
          "<button class=\"ctlbtn%s\" type=\"submit\" name=\"%s\" value=\"1\">"
          "<i class=\"fa %s\"></i><span class=\"cl\">%s</span><span class=\"ch\">%s</span></button>",
          extra, ctrlid[i], ctrlicon[i], ctrllabel[i], ctrlhint[i]);
}

const char *createControlForm() {
  char *ptr = message;
  strcpy(ptr, HTMLHEAD); strcat(ptr, "</head>");
  HTMLBODY(ptr, "control.html");

  strcat(ptr, "<div class=\"owx-card\"><div class=\"owx-card-title\">Button 1 "
              "<span class=\"owx-sub\">main button</span></div><div class=\"ctlgrid\">");
  for (int i = 0; i < 4; i++) ctrlButton(ptr, i, "");
  strcat(ptr, "</div></div>");

  strcat(ptr, "<div class=\"owx-card\"><div class=\"owx-card-title\">Button 2 "
              "<span class=\"owx-sub\">secondary button</span></div><div class=\"ctlgrid\">");
  for (int i = 4; i < 8; i++) ctrlButton(ptr, i, "");
  strcat(ptr, "</div></div>");

  strcat(ptr, "<div class=\"owx-card\"><div class=\"owx-card-title\">System</div><div class=\"ctlgrid ctlone\">");
  ctrlButton(ptr, 8, " ctldanger");
  strcat(ptr, "</div></div>");

  HTMLBODYEND(ptr);
  Serial.printf("Control form: size=%d bytes\n", strlen(message));
  return message;
}


const char *handleControlPost(AsyncWebServerRequest * request) {
  Serial.println("Handling post request");
  int params = request->params();
  for (int i = 0; i < params; i++) {
    String param = request->getParam(i)->name();
    Serial.println(param.c_str());
    if (param.equals("rx")) {
      Serial.println("equals rx");
      button1.pressed = KP_SHORT;
    }
    else if (param.equals("scan")) {
      Serial.println("equals scan");
      button1.pressed = KP_DOUBLE;
    }
    else if (param.equals("spec")) {
      Serial.println("equals spec");
      button1.pressed = KP_MID;
    }
    else if (param.equals("wifi")) {
      Serial.println("equals wifi");
      button1.pressed = KP_LONG;
    }
    else if (param.equals("rx2")) {
      Serial.println("equals rx2");
      button2.pressed = KP_SHORT;
    }
    else if (param.equals("scan2")) {
      Serial.println("equals scan2");
      button2.pressed = KP_DOUBLE;
    }
    else if (param.equals("spec2")) {
      Serial.println("equals spec2");
      button2.pressed = KP_MID;
    }
    else if (param.equals("wifi2")) {
      Serial.println("equals wifi2");
      button2.pressed = KP_LONG;
    }
    else if (param.equals("reboot")) {
      Serial.println("equals reboot");
      /* Restarting from inside the AsyncTCP callback kills the task before the
         response is flushed; loop() picks this up instead. */
      pendingReboot = millis() + 500;
    }
  }
  return "";
}

void handleUpload(AsyncWebServerRequest * request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
  static File file;
  if (!index) {
    Serial.printf("UploadStart: %s\n", filename.c_str());
    file = SPIFFS.open("/" + filename, "w");
    if (!file) {
      Serial.println("There was an error opening the file '/config.txt' for reading");
    }
  }
  if (!file) return;
  for (size_t i = 0; i < len; i++) {
    file.write(data[i]);
  }
  if (final) {
    Serial.printf("UploadEnd: %s, %u B\n", filename.c_str(), index + len);
    file.close();
  }
}


int streamEditForm(int &state, File & file, String filename, char *buffer, size_t maxlen, size_t index) {
  Serial.printf("streamEdit: state=%d  max:%d idx:%d\n", state, maxlen, index);
  int i = 0;
  switch (state) {
    case 0: // header
      {
        // we optimistically assume that on first invocation, maxlen is large enough to handle the header.....
        strncpy(buffer, "<html><head><title>Editor</title></head><body><p>Edit: ", maxlen);
        i = strlen(buffer);
        strncpy(buffer + i, filename.c_str(), maxlen - i);
        i += strlen(buffer + i);
        strncpy(buffer + i, "</p><form action=\"edit.html?file=", maxlen - i);
        i += strlen(buffer + i);
        strncpy(buffer + i, filename.c_str(), maxlen - i);
        i += strlen(buffer + i);
        strncpy(buffer + i, "\" method=\"post\" enctype=\"multipart/form-data\"><textarea name=\"text\" cols=\"80\" rows=\"40\">", maxlen - i);
        i += strlen(buffer + i);
        if (i >= maxlen) {
          strncpy(buffer, "Out of memory", maxlen);
          state = 3;
          return strlen(buffer);
        }
        state++;
        Serial.printf("Wrote %d bytes. Header finished", i);
        return i;
        break;
      }
    case 1: // file content
      while (file.available()) {
        int cnt = readLine(file, buffer + i, maxlen - i - 1);
        i += cnt;
        buffer[i++] = '\n';
        buffer[i] = 0;
        if (i + 256 > maxlen) break; // max line length in file 256 chars
      }
      if (i > 0) return i;
      file.close();
      state++;  // intentional fall-through
    case 2:  // footer
      Serial.println("Appending footer\n");
      strncpy(buffer, "</textarea><input type=\"submit\" value=\"Save\"></input></form></body></html>", maxlen);
      state++;
      return strlen(buffer);
    case 3:  // end
      return 0;
  }
  return 0;
}

// bad idea. prone to buffer overflow. use at your own risk...


const char *handleEditPost(AsyncWebServerRequest * request) {
  Serial.println("Handling post request");
  int params = request->params();
  Serial.printf("Post:, %d params\n", params);
  for (int i = 0; i < params; i++) {
    AsyncWebParameter* p = request->getParam(i);
    String name = p->name();
    String value = p->value();
    if (name.c_str() == NULL) {
      name = String("NULL");
    }
    if (value.c_str() == NULL) {
      value = String("NULL");
    }
    if (p->isFile()) {
      Serial.printf("_FILE[%s]: %s, size: %u\n", name.c_str(), value.c_str(), p->size());
    } else if (p->isPost()) {
      Serial.printf("_POST[%s]: %s\n", name.c_str(), value.c_str());
    } else {
      Serial.printf("_GET[%s]: %s\n", name.c_str(), value.c_str());
    }
  }

  AsyncWebParameter *filep = request->getParam("file");
  if (!filep) return NULL;
  String filename = filep->value();
  Serial.printf("Writing file <%s>\n", filename.c_str());
  AsyncWebParameter *textp = request->getParam("text", true);
  if (!textp) return NULL;
  Serial.printf("Parameter size is %d\n", textp->size());
  Serial.printf("Multipart: %d  contentlen=%d  \n",
                request->multipart(), request->contentLength());
  String content = textp->value();
  if (content.length() == 0) {
    Serial.println("File is empty. Not written.");
    return NULL;
  }
  File file = SPIFFS.open("/" + filename, "w");
  if (!file) {
    Serial.println("There was an error opening the file '/" + filename + "'for writing");
    return "";
  }
  Serial.printf("File is open for writing, content is %d bytes\n", content.length());
  int len = file.print(content);
  file.close();
  Serial.printf("Written: %d bytes\n", len);
  if (strncmp(filename.c_str(), "screens", 7) == 0) {
    // screens update => reload
    forceReloadScreenConfig = true;
  }
  return "";
}

const char *createKMLLive(const char *myIP) {
  char *ptr = message;

  strcpy(ptr, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><kml xmlns=\"http://www.opengis.net/kml/2.2\"><NetworkLink><name>loads dynamic.kml</name><Link><href>http://");
  strcat(ptr, myIP);
  strcat(ptr, "/dynamic.kml</href><refreshMode>onInterval</refreshMode><refreshInterval>10</refreshInterval></Link></NetworkLink></kml>");

  return message;
}

void addSondeStatusKML(char *ptr, int i)
{
  SondeInfo *s = &sonde.sondeList[i];

  if (!s->d.validID)
  {
    return;
  }

  sprintf(ptr + strlen(ptr), "<Placemark id=\"%s\"><name>%s</name><Point><altitudeMode>absolute</altitudeMode><coordinates>%.6f,%.6f,%.0f</coordinates></Point><description>%3.3f MHz, Type: %s, h=%.0fm</description></Placemark>",
          s->d.id, s->d.id,
          s->d.lon, s->d.lat, s->d.alt,
          s->freq, sondeTypeName(sonde.realType(s)), s->d.alt);
}

const char *createKMLDynamic() {
  char *ptr = message;

  strcpy(ptr, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>");

  for (int i = 0; i < sonde.config.maxsonde; i++) {
    int snum = (i + sonde.currentSonde) % sonde.config.maxsonde;
    if (sonde.sondeList[snum].active) {
      addSondeStatusKML(ptr, snum);
    }
  }

  strcat(ptr, "</Document></kml>");

  return message;
}


const char *sendGPX(AsyncWebServerRequest * request) {
  Serial.println("\n\n\n********GPX request\n\n");
  String url = request->url();
  int index = atoi(url.c_str() + 1);
  char *ptr = message;
  if (index < 0 || index >= MAXSONDE) {
    return "ERROR";
  }
  SondeInfo *si = &sonde.sondeList[index];
  /* (used to overwrite the live decoder data with test values here) */
  if (!VALIDPOS(si->d.validPos)) return "ERROR";
  snprintf(ptr, 10240, "<?xml version='1.0' encoding='UTF-8'?>\n"
           "<gpx version=\"1.1\" creator=\"http://rdzsonde.local\" xmlns=\"http://www.topografix.com/GPX/1/1\" "
           "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
           "xsi:schemaLocation=\"http://www.topografix.com/GPX/1/1 http://www.topografix.com/GPX/1/1/gpx.xsd\">\n"
           "<metadata>"
           "<name>Sonde #%d (%s)</name>\n"
           "<author>rdzTTGOsonde</author>\n"
           "</metadata>\n"
           "<wpt lat=\"%f\" lon=\"%f\">\n  <ele>%f</ele>\n  <name>%s</name>\n  <sym>Radio Beacon</sym><type>Sonde</type>\n"
           "</wpt></gpx>\n", index, si->d.id, si->d.lat, si->d.lon, si->d.alt, si->d.id);
  Serial.println(message);
  return message;
}


/* Send a generated body without going through AsyncBasicResponse.
 *
 * AsyncBasicResponse::_ack() splits its String on every TCP ack:
 *     String out = _content.substring(0, space);
 *     _content   = _content.substring(space);
 *     _writtenLength += request->client()->write(out.c_str(), space);
 * Neither substring() is checked. When the heap is tight - and it is: about
 * 72 kB free with WiFi, MQTT and the web server up - the allocation fails,
 * out comes back empty, and it still writes `space` bytes starting at that
 * empty String's one-byte buffer. Whatever follows it on the heap goes onto
 * the wire, which is why /api/spectrum occasionally returned AsyncTCP's
 * inbound request headers and fragments of earlier replies, and why simply
 * reloading fixed it.
 *
 * AsyncAbstractResponse (the chunked path) mallocs its packet buffer, checks
 * the result and retries on the next ack if it fails, so it degrades instead
 * of corrupting. The body is copied into a shared_ptr owned by the filler
 * lambda: the response holds the lambda, so the copy lives exactly as long as
 * the transfer and is freed with it - message[] may be rebuilt by the next
 * request while this one is still streaming.
 */
/* Heap guard for generated replies.
 *
 * A crash on 2026-11-11 (abort, bad_alloc) was decoded to
 * AsyncWebServerRequest::_parseReqHeader -> new AsyncWebHeader in the
 * async_tcp task: an HTTP request arrived while the heap was at ~10 kB.
 * The live map polls live.json every second; when a reply is slow, the
 * next polls overlap, each holding a ~3 kB copy plus up to 5.7 kB of lwIP
 * send buffer, and the heap runs dry. ESPAsyncWebServer 1.2.3 does not
 * catch a failed `new`, so the next request aborts the firmware.
 *
 * So: at most SENDBODY_MAX_INFLIGHT generated bodies on the wire at once,
 * and none at all when the free heap would drop below
 * SENDBODY_HEAP_RESERVE (lwIP, MQTT and the next request need it) or the
 * copy has no contiguous block to go into. Anything else gets a short 503 at once; the
 * browser simply retries on its next poll. sendBody() only runs in the
 * async_tcp task, and the deleter below runs there as well. */
#define SENDBODY_MAX_INFLIGHT 2
#define SENDBODY_HEAP_RESERVE 12288
static int sendBodyInflight = 0;
static uint32_t sendBodyRefused = 0;

/* SPIFFS files without a malloc per TCP segment.
 *
 * AsyncFileResponse (ESPAsyncWebServer 1.2.3) mallocs a buffer as large as the
 * TCP send window (5.7 kB) on every ACK. A browser opening index.html fetches
 * six files at once; on a board with ~50 kB free in client mode the largest
 * block fell to 1.5-4 kB, every malloc failed, and each transfer stalled until
 * the browser gave up (about.js/style.css NS_BINDING_ABORTED, then "selTab is
 * not defined"). This response reads the file into one static buffer (all
 * callbacks run in the single async_tcp task) and bounds what is in flight:
 * at most FILE_WINDOW bytes unacknowledged per connection (four segments, so
 * a lost one is resent by fast retransmit instead of a seconds-long timeout on
 * a weak link) and FILE_BUDGET over all file transfers together, so six
 * parallel downloads cannot take the heap. Generated pages (sendBody) go
 * through the same class and budget: as AsyncChunkedResponse they each
 * malloc'd 5.7 kB per ACK on top of their copy, which is what still took the
 * largest free block down to 0.5 kB with seven parallel requests. A pause on
 * a small heap block stalled transfers into timeouts and was dropped again. */
#define FILE_CHUNK  2872    /* read size: two TCP segments */
#define FILE_SEG    1436
#define FILE_WINDOW (4 * FILE_SEG)
#define FILE_BUDGET (6 * FILE_SEG)
static uint8_t fileChunkBuf[FILE_CHUNK];
static size_t fileInflightTotal = 0;

class LowMemFileResponse : public AsyncWebServerResponse {
  File _file;
  std::shared_ptr<char> _mem;   /* generated page (sendBody) instead of a file */
  String _head;
  size_t _counted = 0;    /* our share of fileInflightTotal */
  void _account() {
    size_t now = _writtenLength - _ackedLength;
    fileInflightTotal = fileInflightTotal - _counted + now;
    _counted = now;
  }
public:
  LowMemFileResponse(const String &path, const char *type) {
    _code = 200;
    _file = SPIFFS.open(path, "r");
    if (!_file || _file.isDirectory()) {
      _code = 404;
      _contentLength = 0;
    } else {
      _contentLength = _file.size();
    }
    _contentType = type;
    _sendContentLength = true;
    _chunked = false;
  }
  LowMemFileResponse(std::shared_ptr<char> mem, size_t len, const char *type) : _mem(mem) {
    _code = 200;
    _contentLength = len;
    _contentType = type;
    _sendContentLength = true;
    _chunked = false;
  }
  ~LowMemFileResponse() {
    fileInflightTotal -= _counted;
    if (_file) _file.close();
  }
  bool _sourceValid() const override { return true; }
  void _respond(AsyncWebServerRequest *request) override {
    addHeader("Connection", "close");
    /* 5 s without an ACK closed the connection mid-file on a weak link
       (style.css arrived truncated); retransmits need longer. */
    request->client()->setAckTimeout(20000);
    _head = _assembleHead(request->version());
    _state = RESPONSE_HEADERS;
    _ack(request, 0, 0);
  }
  size_t _ack(AsyncWebServerRequest *request, size_t len, uint32_t time) override {
    _ackedLength += len;
    AsyncClient *c = request->client();
    size_t sent = 0;
    if (_state == RESPONSE_HEADERS) {
      if (c->space() < _head.length()) return 0;   /* the next ACK or poll retries */
      size_t w = c->write(_head.c_str(), _head.length());
      if (w == 0) return 0;
      _writtenLength += w;
      sent += w;
      _head = String();
      _state = _contentLength ? RESPONSE_CONTENT : RESPONSE_WAIT_ACK;
    }
    _account();
    while (_state == RESPONSE_CONTENT) {
      size_t inflight = _writtenLength - _ackedLength;
      if (inflight >= FILE_WINDOW) break;
      size_t n = FILE_WINDOW - inflight;
      /* the shared budget, but one segment is always allowed so no
         transfer can starve */
      size_t others = fileInflightTotal - _counted;
      size_t room;
      if (inflight + others < FILE_BUDGET) room = FILE_BUDGET - others - inflight;
      else room = (fileInflightTotal == 0) ? FILE_SEG : 0;   /* never all idle */
      if (n > room) n = room;
      if (n > FILE_CHUNK) n = FILE_CHUNK;
      if (n > _contentLength - _sentLength) n = _contentLength - _sentLength;
      size_t space = c->space();
      if (n > space) n = space;
      if (n == 0) break;
      size_t r, w;
      if (_mem) {
        r = n;
        w = c->write(_mem.get() + _sentLength, n);
      } else {
        r = _file.read(fileChunkBuf, n);
        w = r ? c->write((const char *)fileChunkBuf, r) : 0;
        if (w < r) _file.seek(_sentLength + w);   /* no pbuf: resend later */
      }
      _sentLength += w;
      _writtenLength += w;
      sent += w;
      _account();
      if (r == 0 || _sentLength >= _contentLength) _state = RESPONSE_WAIT_ACK;
      if (w < r || w == 0) break;
    }
    if (_state == RESPONSE_WAIT_ACK && _ackedLength >= _writtenLength) _state = RESPONSE_END;
    return sent;
  }
};

static const char *fileType(const String &path) {
  if (path.endsWith(".js")) return "application/javascript";
  if (path.endsWith(".css")) return "text/css";
  if (path.endsWith(".png")) return "image/png";
  if (path.endsWith(".ico")) return "image/x-icon";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".txt")) return "text/plain";
  return "text/html";
}

static AsyncWebServerResponse *fileResponse(const String &path, const char *type) {
  return new LowMemFileResponse(path, type);
}

/* A 503 for a page in one of the WebUI's frames showed a bare "busy" and the
   tab stayed incomplete; for HTML the reply reloads itself after a second. */
static void sendBusy(AsyncWebServerRequest *request, const char *type) {
  if (strstr(type, "html")) {
    AsyncWebServerResponse *r = request->beginResponse(503, "text/html",
        "<html><head><meta http-equiv=\"refresh\" content=\"1\"></head><body>Loading...</body></html>");
    r->addHeader("Retry-After", "1");
    request->send(r);
  } else {
    request->send(503, "text/plain", "busy");
  }
}

static void sendBody(AsyncWebServerRequest *request, const char *type, const char *body) {
  size_t len = body ? strlen(body) : 0;
  if (!len) { request->send(200, type, ""); return; }

  size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  size_t freeHeap = ESP.getFreeHeap();
  if (sendBodyInflight >= SENDBODY_MAX_INFLIGHT || freeHeap < len + SENDBODY_HEAP_RESERVE
      || largest < len + 256) {
    if ((sendBodyRefused++ % 20) == 0)
      Serial.printf("sendBody: busy (%d in flight, largest block %u, free %u), 503 #%u\n",
          sendBodyInflight, (unsigned)largest, (unsigned)freeHeap, (unsigned)sendBodyRefused);
    sendBusy(request, type);
    return;
  }

  char *raw = (char *)malloc(len);
  if (!raw) {
    Serial.printf("sendBody: no memory for %u bytes\n", (unsigned)len);
    sendBusy(request, type);
    return;
  }
  sendBodyInflight++;
  /* freed with the response, after the last byte or when the client drops */
  std::shared_ptr<char> copy(raw, [](char *p) { free(p); sendBodyInflight--; });
  memcpy(copy.get(), body, len);

  request->send(new LowMemFileResponse(copy, len, type));
}

void SetupAsyncServer() {
  Serial.println("SetupAsyncServer()\n");
  server.reset();
  // Route for root / web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest * request) {
    request->send(fileResponse("/index.html", "text/html"));
  });

  server.on("/index.html", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/index.html", "text/html");
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });

  /* The list is rebuilt by loop() a moment after the POST, so until then
     the page would show the old one: answer with a short wait page that
     reloads itself instead. */
  server.on("/qrg.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", channelListReloadPending ? createQRGWait() : createQRGForm());
  });
  server.on("/qrg.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    handleQRGPost(request);
    sendBody(request, "text/html", createQRGWait());
  });

  server.on("/wifi.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", createWIFIForm());
  });
  server.on("/wifi.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    handleWIFIPost(request);
    sendBody(request, "text/html", createWIFIForm());
  });

  server.on("/map.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", createSondeHubMap());
  });
  server.on("/map.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    handleWIFIPost(request);
    sendBody(request, "text/html", createSondeHubMap());
  });

  server.on("/config.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", createConfigForm(0, request->hasParam("embed")));
  });
  server.on("/config.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    /* the flag rides in the query string, so it survives the POST */
    int embed = request->hasParam("embed");
    handleConfigPost(request);
    /* re-rendered from the values just re-read by setupConfigData(), and the
       page shows a save confirmation */
    sendBody(request, "text/html", createConfigForm(1, embed));
  });

  server.on("/status.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", createStatusForm());
  });
  /* Receiver status API for the OpenWXSDR Fleet Monitor (read only) */
  /* Quick BLE on/off for the navbar. GET reports state; "?set=0|1" changes it.
     Deliberately tiny and on every page's header rather than in config.html,
     which is slow to load and unreliable once the MySondy options are on. */
  server.on("/api/ble", HTTP_GET, [](AsyncWebServerRequest * request) {
#if FEATURE_MYSONDY && FEATURE_MYSONDY_BLE
    if (request->hasParam("set")) {
      mysondyBleSetEnabled(request->getParam("set")->value().toInt() != 0);
    }
    char b[128];
    snprintf(b, sizeof(b),
             "{\"supported\":1,\"enabled\":%d,\"active\":%d,\"live\":%d,\"heap\":%u}",
             sonde.config.mysondy.ble ? 1 : 0, mysondyBleActive() ? 1 : 0,
             sonde.config.mysondy.blelive ? 1 : 0, (unsigned)ESP.getFreeHeap());
    request->send(200, "application/json", b);
#else
    request->send(200, "application/json", "{\"supported\":0}");
#endif
  });

  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiStatus());
  });
  server.on("/api/health", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiHealth());
  });
  server.on("/api/devices", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiDevices());
  });
  server.on("/api/sondes", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiSondes());
  });
  server.on("/api/spectrum", HTTP_GET, [](AsyncWebServerRequest * request) {
    /* ?scan=1 asks loop() for one fresh sweep; the reply is the cached one */
    int rescan = request->hasParam("scan") && request->getParam("scan")->value() != "0";
    sendBody(request, "application/json", createApiSpectrum(rescan));
  });
  /* Manual tuning, the same thing a MySondy app does with o{f=...}o:
     /api/tune?f=405.700&type=RS41 pins the receiver, /api/tune?release=1
     hands it back to the scanner, no parameter just reports the state. */
  server.on("/api/tune", HTTP_GET, [](AsyncWebServerRequest * request) {
    if (request->hasParam("release")) {
      rxTuneRelease();
    } else if (request->hasParam("f")) {
      double f = request->getParam("f")->value().toDouble();
      int haveType = 0, type = 0;
      if (request->hasParam("type")) {
        String t = request->getParam("type")->value();
        t.trim();
        for (int i = 0; i < NSondeTypes; i++) {
          String n = sondeTypeStr[i];
          n.trim();
          if (n.equalsIgnoreCase(t)) { type = i; haveType = 1; break; }
        }
        /* A numeric type is accepted too, so the caller does not have to know
           the spelling of every name. */
        if (!haveType && t.length() && isdigit((unsigned char)t[0])) {
          int i = t.toInt();
          if (i >= 0 && i < NSondeTypes) { type = i; haveType = 1; }
        }
        if (!haveType) {
          sendBody(request, "application/json",
                   "{\"ok\": false, \"error\": \"unknown sonde type\"}");
          return;
        }
      }
      if (f < 400.0 || f > 406.0) {
        sendBody(request, "application/json",
                 "{\"ok\": false, \"error\": \"frequency outside 400-406 MHz\"}");
        return;
      }
      rxTuneRequest(f, haveType, type);
    }
    /* The request is applied by loop(), so report what was asked for rather
       than what is tuned right now - that is still one pass away. */
    static char buf[160];
    snprintf(buf, sizeof(buf),
             "{\"ok\": true, \"pinned\": %s, \"freq\": %.3f, \"type\": \"%s\"}",
             rxPinned ? "true" : "false", rxTunedFreq(),
             rxPinned ? sondeTypeName(rxTunedType()) : "");
    sendBody(request, "application/json", buf);
  });

  /* The front-panel buttons, over HTTP. control.html does the same thing but
     answers with a whole page; the map wants a one-line reply. */
  server.on("/api/rxcontrol", HTTP_GET, [](AsyncWebServerRequest * request) {
    String what = request->hasParam("do") ? request->getParam("do")->value() : "";
    if (what == "scan") {
      rxTuneRelease();            /* a manual pin would block the scan */
      button1.pressed = KP_DOUBLE;
    } else if (what == "rx") {
      button1.pressed = KP_SHORT;
    } else if (what == "spectrum") {
      button1.pressed = KP_MID;
    } else if (what == "reboot") {
      pendingReboot = millis() + 500;
    } else {
      sendBody(request, "application/json", "{\"ok\": false, \"error\": \"unknown action\"}");
      return;
    }
    sendBody(request, "application/json", "{\"ok\": true}");
  });

  server.on("/api/frequency_repository", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiFreqRepo());
  });
  /* One sonde's flight track, streamed straight off SPIFFS as CSV
     (lat,lon,alt,unixtime per line). It is far too big for the shared JSON
     buffer, and the map only needs it once per sonde. */
  server.on("/api/track", HTTP_GET, [](AsyncWebServerRequest * request) {
    if (!request->hasParam("ser")) { request->send(400, "text/plain", "ser missing"); return; }
    char path[40];
    sondeTrackPath(request->getParam("ser")->value().c_str(), path, sizeof(path));
    if (!path[0] || !SPIFFS.exists(path)) {
      /* Not an error: a sonde heard for a few frames has no track yet. */
      AsyncWebServerResponse *r = request->beginResponse(200, "text/csv", "");
      r->addHeader("Cache-Control", "no-store");
      request->send(r);
      return;
    }
    AsyncWebServerResponse *r = fileResponse(path, "text/csv");
    r->addHeader("Cache-Control", "no-store");
    request->send(r);
  });

  server.on("/api/lastsondes", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/json", createApiLastSondes());
  });
  server.on("/api/lastsondes", HTTP_POST, [](AsyncWebServerRequest * request) {
    /* remove one stored entry (the map's tile menu) */
    AsyncWebParameter *p = request->getParam("del", true);
    int ok = p ? sondeStoreRemove(p->value().c_str()) : 0;
    request->send(200, "application/json", ok ? "{\"removed\": 1}" : "{\"removed\": 0}");
  });

  server.on("/live.json", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/json", createLiveJson());
  });
  server.on("/livemap.html", HTTP_GET, [](AsyncWebServerRequest * request) {
    // Served WITHOUT the template processor: the page's CSS contains '%' (units)
    // and the %PLACEHOLDER% pass pairs '%' characters sequentially, which would
    // delete everything between them. The map centre comes from /live.json.
    AsyncWebServerResponse *response = fileResponse("/livemap.html", "text/html");
    /* The page shell must revalidate: its assets are versioned and cached for
       a day, but a stale shell would keep asking for the old ones. */
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });
  // Marker icons for the live map (also needed when the TTGO is a standalone AP)
  server.on("/balloon.png", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/balloon.png", "image/png");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });
  server.on("/chute.png", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/chute.png", "image/png");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // Local dashboard. Both files are served statically: their CSS contains '%'
  // units which the %PLACEHOLDER% pass would eat.
  server.on("/dashboard.html", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/dashboard.html", "text/html");
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });
  server.on("/dashboard.js", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/dashboard.js", "application/javascript");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });
  server.on("/livemap.js", HTTP_GET, [](AsyncWebServerRequest * request) {
    // No template processor here: the script contains '%' (modulo) and would be
    // mangled by the %PLACEHOLDER% substitution.
    AsyncWebServerResponse *response = fileResponse("/livemap.js", "application/javascript");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });
  server.on("/control.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    sendBody(request, "text/html", createControlForm());
  });
  server.on("/control.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    handleControlPost(request);
    sendBody(request, "text/html", createControlForm());
  });

  server.on("/file", HTTP_GET,  [](AsyncWebServerRequest * request) {
    String url = request->url();
    const char *filename = url.c_str() + 5;
    if (*filename == 0) {
      request->send(400, "error");
      return;
    }
    request->send(fileResponse(filename, "text/plain"));
  });
  server.on("/file", HTTP_POST,  [](AsyncWebServerRequest * request) {
    request->send(200);
  }, handleUpload);

  server.on("/edit.html", HTTP_GET,  [](AsyncWebServerRequest * request) {
    // new version:
    // Open file
    // store file object in request->_tempObject
    if (request->params() < 1) { request->send(400, "text/plain", "missing file name"); return; }
    const String filename = request->getParam(0)->value();
    File file = SPIFFS.open("/" + filename, "r");
    int state = 0;
    request->send("text/html", 0, [state, file, filename](uint8_t *buffer, size_t maxLen, size_t index) mutable -> size_t  {
      Serial.printf("******* send callback: %d %d %d\n", state, maxLen, index);
      return streamEditForm(state, file, filename, (char *)buffer, maxLen, index);
    });
  });
  server.on("/edit.html", HTTP_POST, [](AsyncWebServerRequest * request) {
    const char *ret = handleEditPost(request);
    if (ret == NULL)
      request->send(200, "text/html", "<html><head>ERROR</head><body><p>Something went wrong (probably ESP32 out of memory). Uploaded file is empty.</p></body></hhtml>");
    else {
      String f = request->getParam(0)->value();
      request->redirect("/edit.html?file=" + f);
    }
  },
  NULL,
  [](AsyncWebServerRequest * request, uint8_t *data, size_t len, size_t index, size_t total) {
    Serial.printf("post data: index=%d len=%d total=%d\n", index, len, total);
  });

  // Route to load style.css file
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/style.css", "text/css");
    // short lifetime: a SPIFFS upload has to become visible without a hard reload
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // Offline fallback layout for config.html, loaded before the Bootstrap CDN
  server.on("/cfgbase.css", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/cfgbase.css", "text/css");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // About dialog: strings and live.json rendering for index.html
  server.on("/about.js", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/about.js", "application/javascript");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // Configuration renderer: sections, labels and control types for config.html
  server.on("/cfg.js", HTTP_GET, [](AsyncWebServerRequest * request) {
    AsyncWebServerResponse *response = fileResponse("/cfg.js", "application/javascript");
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // Route to set GPIO to HIGH
  server.on("/test.php", HTTP_POST, [](AsyncWebServerRequest * request) {
    request->send(fileResponse("/index.html", "text/html"));
  });

  server.on("/live.kml", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/vnd.google-earth.kml+xml", createKMLLive(sonde.ipaddr.c_str()));
  });

  server.on("/dynamic.kml", HTTP_GET, [](AsyncWebServerRequest * request) {
    sendBody(request, "application/vnd.google-earth.kml+xml", createKMLDynamic());
  });

  server.onNotFound([](AsyncWebServerRequest * request) {
    if (request->method() == HTTP_OPTIONS) {
      request->send(200);
    } else {
      String url = request->url();
      if (url.endsWith(".gpx"))
        sendBody(request, "application/gpx+xml", sendGPX(request));
      else {
        // TODO: set correct type for .js
        if (SPIFFS.exists(url)) request->send(fileResponse(url, fileType(url)));
        else request->send(404);
        Serial.printf("URL is %s\n", url.c_str());
        //request->send(404);
      }
    }
  });

  // Start server
  server.begin();
}

int fetchWifiIndex(const char *id) {
  for (int i = 0; i < nNetworks; i++) {
    if (strcmp(id, networks[i].id.c_str()) == 0) {
      Serial.printf("Match for %s at %d\n", id, i);
      return i;
    }
    //Serial.printf("No match: '%s' vs '%s'\n", id, networks[i].id.c_str());
    const char *cfgid = networks[i].id.c_str();
    int len = strlen(cfgid);
    if (strlen(id) > len) len = strlen(id);
  }
  return -1;
}

const char *fetchWifiSSID(int i) {
  return networks[i].id.c_str();
}
const char *fetchWifiPw(int i) {
  return networks[i].pw.c_str();
}

