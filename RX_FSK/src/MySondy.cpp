/*
 * MySondy.cpp
 * MySondy Go v4.1 protocol core, plus the serial transport.
 *
 * Output strings, input commands and the appendix tables follow
 * "MySondy Go API v4.1 (build 45)". Fields this receiver has no equivalent for
 * are reported honestly rather than faked: BUZMUTE is -1 (no buzzer fitted),
 * the reserved fields are 0.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <axp20x.h>
#include <esp_bt.h>
#include "MySondy.h"

#if FEATURE_MYSONDY

#include "Sonde.h"
#include "VersionInfo.h"

extern AXP20X_Class axp;
extern bool axp192_found;
extern SemaphoreHandle_t axpSemaphore;

bool mysondyPinned = false;

/* UART1 remapped onto the USB bridge pins once UART0 has released them. */
#define MYSONDY_TX_PIN 1
#define MYSONDY_RX_PIN 3
#define MYSONDY_BAUD   9600

static bool serialActive = false;
static unsigned long lastTx = 0;
static char line[MYSONDY_LINEBUF];
static MySondyRx serialRx = { {0}, 0, 1, {0} };   /* serial = 1 */

/* --------------------------------------------------------------- helpers */

/* Appendix 4 probe numbers <-> our SondeType. PILOT (4) has no decoder here,
   and RS92/MP3H have no MySondy number; those keep their own name in TYPE so
   the app shows what is really being decoded instead of a wrong label. */
static const char *mysondyTypeStr(SondeInfo *si) {
  switch (sonde.realType(si)) {
    case STYPE_RS41: return "RS41";
    case STYPE_M20:  return "M20";
    case STYPE_M10:  return "M10";
    case STYPE_M10M20: return "M10";
    case STYPE_DFM:  return "DFM";
    default: return sondeTypeName(sonde.realType(si));
  }
}

static int mysondyTypeFromNum(int n, SondeType *out) {
  switch (n) {
    case 1: *out = STYPE_RS41; return 1;
    case 2: *out = STYPE_M20;  return 1;
    case 3: *out = STYPE_M10;  return 1;
    case 5: *out = STYPE_DFM;  return 1;
    default: return 0;   /* 4 = PILOT: no decoder, refuse rather than mistune */
  }
}

/* Appendix 2 bandwidth table, in Hz, index 0..19. */
static const long mysondyBw[20] = {
  2600, 3100, 3900, 5200, 6300, 7800, 10400, 12500, 15600, 20800,
  25000, 31300, 41700, 50000, 62500, 83300, 100000, 125000, 166700, 200000
};
static int mysondyBwIndex(int hz) {
  for (int i = 0; i < 20; i++) if (mysondyBw[i] == hz) return i;
  return 7;   /* 12.5 kHz, the protocol default for most types */
}

/* Battery in mV, and a percentage over the MySondy default 2950..4180 window.
   Without an AXP the receiver cannot measure it: report 0 mV and 0 %. */
/* A cell this receiver could be running from is somewhere in 2.5-4.5 V. The
   AXP192 answers even with no battery attached - a board on USB alone reported
   40049 mV over BLE - and an app that scales that against BAT-MIN/BAT-MAX draws
   nonsense. Anything outside the plausible range is reported as "no battery",
   which is what BAT-PIN=0 already tells the app. */
#define BATT_MV_MIN 2500
#define BATT_MV_MAX 4500

static int battMv() {
  if (!axp192_found) return 0;
  xSemaphoreTake(axpSemaphore, portMAX_DELAY);
  int mv = (int)axp.getBattVoltage();
  xSemaphoreGive(axpSemaphore);
  if (mv < BATT_MV_MIN || mv > BATT_MV_MAX) return 0;
  return mv;
}
static int battPercent(int mv) {
  /* No cell: the reference receiver reports 100 with BATV 0, and the apps are
     built against that. Captured from MySondyGO 3.10:
     "0/RS41/405.700/127.5/100/0/-1/3.10/o" */
  if (mv <= 0) return 100;
  if (mv <= 2950) return 0;
  if (mv >= 4180) return 100;
  return (int)((mv - 2950) * 100.0 / (4180 - 2950) + 0.5);
}

/* --------------------------------------------------------------- output */

int mysondyStatusLine(char *buf, size_t n) {
  SondeInfo *si = sonde.si();
  int mv = battMv();
  int pct = battPercent(mv);
  /* SIGN as the reference receiver sends it: the raw RSSI register halved,
     positive, one decimal - MySondyGO 3.10 idles at "127.5" (255/2). The API
     document calls the field "Reception signal dBm", which invites a negative
     integer; the hardware does not send one, and the apps follow the hardware. */
  float sign = si->rssi / 2.0f;
  const char *ty = mysondyTypeStr(si);
  /* Configurable, because the apps read VER as the firmware version they are
     talking to and at least one of them appears to switch behaviour on it. */
  const char *ver = mysondyVer();

  if (!si->d.validID) {
    /* Appendix 1 state 0: nothing being received */
    return snprintf(buf, n, "0/%s/%.3f/%.1f/%d/%d/%d/%s/o\r\n",
                    ty, si->freq, sign, pct, mv, -1, ver);
  }
  if (!VALIDPOS(si->d.validPos)) {
    /* state 2: decoding, name known, no coordinates */
    return snprintf(buf, n, "2/%s/%.3f/%s/%.1f/%d/%d/%d/%d/%s/o\r\n",
                    ty, si->freq, si->d.ser, sign, pct, (int)si->afc, mv, -1, ver);
  }
  /* state 1: decoding with a position. HVEL is km/h, VVEL m/s (our hs is m/s).
     BK/BKTIME come from the RS41 subframe; burstKT is 0xffff when unknown. */
  int bk = (si->d.burstKT != 0xffff && si->d.burstKT != 0) ? 1 : 0;
  int bkt = (si->d.burstKT == 0xffff) ? 0 : (int)si->d.burstKT;
  return snprintf(buf, n,
                  "1/%s/%.3f/%s/%.5f/%.5f/%.1f/%.1f/%.1f/%.1f/%d/%d/%d/%d/%d/%d/%.0f/0/0/%s/o\r\n",
                  ty, si->freq, si->d.ser,
                  si->d.lat, si->d.lon,
                  VALIDALT(si->d.validPos) ? si->d.alt : 0.0,
                  VALIDHS(si->d.validPos) ? si->d.hs * 3.6 : 0.0,
                  VALIDVS(si->d.validPos) ? si->d.vs : 0.0,
                  sign, pct, (int)si->afc, bk, bkt, mv, -1,
                  VALIDDIR(si->d.validPos) ? si->d.dir : 0.0,
                  ver);
}

/* The spec gives no pin a negative value: 0 is how "not installed" is spelled,
   and it is what hides the matching icon in the app. This receiver stores -1
   for an absent LED or battery divider, which is not something the app can
   parse. */
static int pinOrNone(int pin) { return pin > 0 ? pin : 0; }

const char *mysondyVer() {
  return sonde.config.mysondy.ver[0] ? sonde.config.mysondy.ver : MYSONDY_VER;
}

int mysondySettingsLine(char *buf, size_t n, bool serial) {
  /* Pin fields describe MySondy's own hardware model (OLED on I2C, an LED and
     a buzzer pin). We report what this receiver actually has, and 0 for the
     things it does not, so the app shows the icons that make sense. */
  char call[9];                       /* MYCALL is max 8 characters per spec */
  strncpy(call, sonde.config.mysondy.call, sizeof(call) - 1);
  call[sizeof(call) - 1] = 0;
  int len = snprintf(buf, n,
                     "3/%s/%.3f/%d/%d/%d/%d/%d/%d/%d/%d/%d/%s/%d/%d/%d/%d/%d/%d/%d/%d/%s",
                     mysondyTypeStr(sonde.si()), sonde.si()->freq,
                     pinOrNone(sonde.config.oled_sda), pinOrNone(sonde.config.oled_scl),
                     pinOrNone(sonde.config.oled_rst), pinOrNone(sonde.config.led_pout),
                     mysondyBwIndex(sonde.config.rs41.rxbw),
                     mysondyBwIndex(sonde.config.m10m20.rxbw),
                     mysondyBwIndex(sonde.config.m10m20.rxbw),
                     7,                                   /* PILOT: not decoded */
                     mysondyBwIndex(sonde.config.dfm.rxbw),
                     call,
                     sonde.config.freqofs,
                     pinOrNone(sonde.config.batt_adc),
                     2950, 4180, 1,                        /* MySondy defaults */
                     ISOLED(sonde.config) ? 0 : 1,         /* LCD-TYPE */
                     0,                                    /* NAME-TYPE: serial */
                     0,                                    /* BUZ-PIN: none */
                     mysondyVer());
  if (serial && len > 0 && (size_t)len < n)
    len += snprintf(buf + len, n - len, "/%d/%d/%d/%d",
                    1,                                    /* LCDON */
                    sonde.config.mysondy.ble ? 1 : 0,     /* BLUON */
                    0,                                    /* COM: tx 1 rx 3 */
                    1);                                   /* BAUD: 9600 */
  if (len > 0 && (size_t)len < n)
    len += snprintf(buf + len, n - len, "/o\r\n");
  return len;
}

/* ---------------------------------------------------------------- input */

/* A frequency command must not be applied from whichever task delivered it:
   BLE writes arrive on the NimBLE host task, and the receiver state belongs to
   the main loop. Record it and let mysondyLoop() apply it - the same deferral
   the spectrum API and the reboot button already use. */
/* Which transport the frame being handled arrived on; see the "?" command. */
static bool cmdSerial = true;

static volatile bool pendingPin = false;
static double        pendingPinFreq = 0;
static SondeType     pendingPinType = STYPE_RS41;
static bool          pendingPinHasType = false;
static int           pinnedSlot = -1;

static void requestPin(double mhz, int haveType, SondeType type) {
  if (mhz < 400.0 || mhz > 406.0) return;   /* the band this receiver covers */
  pendingPinFreq = mhz;
  pendingPinHasType = haveType;
  if (haveType) pendingPinType = type;
  pendingPin = true;
}

/* Apply a pending pin. Main loop task only. */
static void applyPin() {
  if (!pendingPin) return;
  pendingPin = false;

  /* Use a slot past the channels read from qrg.txt, so a pin never overwrites
     one of the user's own frequencies. Only when the list is completely full
     do we fall back to the last slot, which is what nextRxFreq() uses. */
  if (pinnedSlot < 0)
    pinnedSlot = (sonde.nSonde < sonde.config.maxsonde) ? sonde.nSonde
                                                        : sonde.config.maxsonde - 1;
  if (pinnedSlot < 0) return;

  SondeInfo *si = &sonde.sondeList[pinnedSlot];
  si->active = 1;
  si->freq = pendingPinFreq;
  if (pendingPinHasType) si->type = pendingPinType;
  strncpy(si->launchsite, "MySondy", sizeof(si->launchsite) - 1);
  si->launchsite[sizeof(si->launchsite) - 1] = 0;

  sonde.currentSonde = pinnedSlot;
  rxtask.currentSonde = pinnedSlot;
  /* -1 means the rx task has consumed the previous request; anything else is a
     transition still in flight, and overwriting it would lose that one. */
  if (rxtask.activate == -1) rxtask.activate = ACT_SONDE(pinnedSlot);
  mysondyPinned = true;
}

/* Per-frame state. "Always first the frequency then the type", and either may
   also arrive alone, so both are collected and applied when the frame ends
   rather than as each token is seen. */
static double    frameFreq;
static int       frameHasFreq;
static SondeType frameType;
static int       frameHasType;

static void oneCommand(const char *k, const char *v, int haveV,
                       char *reply, size_t replyLen) {
  if (!strcmp(k, "f")) {
    frameFreq = atof(v); frameHasFreq = 1;
  } else if (!strcmp(k, "tipo")) {
    SondeType t;
    if (mysondyTypeFromNum(atoi(v), &t)) { frameType = t; frameHasType = 1; }
  } else if (!strcmp(k, "?")) {
    /* The serial variant carries four fields the BLE one does not, and an app
       that expects 21 and is handed 25 never finishes parsing. */
    mysondySettingsLine(reply, replyLen, cmdSerial);
  } else if (!strcmp(k, "re")) {
    ESP.restart();
  } else if (!strcmp(k, "freqofs")) {
    int o = atoi(v);
    if (o > -100000 && o < 100000) sonde.config.freqofs = o;
  } else if (!strcmp(k, "myCall")) {
    strncpy(sonde.config.mysondy.call, haveV ? v : "",
            sizeof(sonde.config.mysondy.call) - 1);
    sonde.config.mysondy.call[sizeof(sonde.config.mysondy.call) - 1] = 0;
  } else if (!strcmp(k, "rs41.rxbw")) {
    int i = atoi(v); if (i >= 0 && i < 20) sonde.config.rs41.rxbw = mysondyBw[i];
  } else if (!strcmp(k, "m20.rxbw") || !strcmp(k, "m10.rxbw")) {
    int i = atoi(v); if (i >= 0 && i < 20) sonde.config.m10m20.rxbw = mysondyBw[i];
  } else if (!strcmp(k, "dfm.rxbw")) {
    int i = atoi(v); if (i >= 0 && i < 20) sonde.config.dfm.rxbw = mysondyBw[i];
  } else if (!strcmp(k, "sleep")) {
    uint64_t secs = haveV ? (uint64_t)strtoul(v, NULL, 10) : 0;
    if (secs) esp_sleep_enable_timer_wakeup(secs * 1000000ULL);
    esp_deep_sleep_start();
  }
  /* Deliberately accepted and ignored, because they describe MySondy's own
     hardware and applying them here would misconfigure this board:
     lcd, lcdOn, blu, baud, com, oled_*, led_pout, buz_pin, battery, vBat*,
     aprsName, mute. "Re" (factory reset) is not honoured either: it would drop
     the WiFi and MQTT settings this receiver needs to stay reachable. */
}

void mysondyCommand(char *body, char *reply, size_t replyLen, bool serial) {
  cmdSerial = serial;
  if (reply && replyLen) reply[0] = 0;
  frameHasFreq = frameHasType = 0;
  char *save = NULL;
  for (char *tok = strtok_r(body, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
    char *eq = strchr(tok, '=');
    if (eq) { *eq = 0; oneCommand(tok, eq + 1, 1, reply, replyLen); }
    else oneCommand(tok, "", 0, reply, replyLen);
  }
  /* "o{f=404.2}o", "o{tipo=2}o" and "o{f=404.35/tipo=1}o" are all valid. */
  if (frameHasFreq || frameHasType)
    requestPin(frameHasFreq ? frameFreq : sonde.si()->freq, frameHasType, frameType);
}

/* Byte-wise framing: everything between "o{" and "}o". Anything else is
   dropped, as the spec requires, and an over-long frame resets the buffer
   instead of running past its end. */
const char *mysondyFeed(struct MySondyRx *ctx, char c) {
  if (ctx->len == 0 && c != 'o') return NULL;
  if (ctx->len == 1 && c != '{') { ctx->len = 0; return NULL; }
  if (ctx->len >= (int)sizeof(ctx->buf) - 1) { ctx->len = 0; return NULL; }
  ctx->buf[ctx->len++] = c;
  if (c == 'o' && ctx->len >= 4 && ctx->buf[ctx->len - 2] == '}') {
    ctx->buf[ctx->len - 2] = 0;
    ctx->len = 0;
    mysondyCommand(ctx->buf + 2, ctx->reply, sizeof(ctx->reply), ctx->serial != 0);
    return ctx->reply[0] ? ctx->reply : NULL;
  }
  return NULL;
}

/* The ESP32 reserves DRAM for the Bluetooth controller whenever BT is enabled
   in the SDK, and it is only handed to the heap if the application explicitly
   releases it. With NimBLE linked but never started - FEATURE_MYSONDY_BLE=1
   and mysondy.ble=0 - that memory is simply lost: free heap after the web
   server comes up dropped from about 73 kB to 23 kB.

   Releasing is one-way until the next reboot, which costs nothing here because
   turning BLE on already requires a reboot. Called before mysondyBleSetup(),
   so the enabled path keeps its memory. */
void mysondyBleReleaseUnusedMemory() {
#if FEATURE_MYSONDY_BLE
  if (sonde.config.mysondy.ble) return;      /* BLE will start; it needs this */
#endif
  size_t before = ESP.getFreeHeap();
  esp_err_t r = esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
  size_t after = ESP.getFreeHeap();
  if (r == ESP_OK)
    Serial.printf("BLE off: released the Bluetooth controller memory, heap %u -> %u\n",
                  (unsigned)before, (unsigned)after);
}

/* ------------------------------------------------------ serial transport */

void mysondySetup() {
  if (!sonde.config.mysondy.active) return;
  Serial.printf("MySondy: taking over the USB port at %d baud; "
                "firmware serial output stops here\n", MYSONDY_BAUD);
  Serial.flush();
  delay(50);
  /* end() detaches GPIO1/GPIO3 and nulls the port handle, so every later
     Serial.print in the firmware is discarded by the driver. */
  Serial.end();
  Serial1.begin(MYSONDY_BAUD, SERIAL_8N1, MYSONDY_RX_PIN, MYSONDY_TX_PIN);
  serialActive = true;
}

void mysondyLoop() {
  /* Runs even when the serial transport is off: a BLE command also lands here
     to be applied on the main loop task. */
  applyPin();
  if (!serialActive) return;
  while (Serial1.available()) {
    const char *reply = mysondyFeed(&serialRx, (char)Serial1.read());
    if (reply) Serial1.write((const uint8_t *)reply, strlen(reply));
  }
  if (millis() - lastTx < 1000) return;
  lastTx = millis();
  int n = mysondyStatusLine(line, sizeof(line));
  if (n > 0) Serial1.write((const uint8_t *)line, n > (int)sizeof(line) - 1 ? sizeof(line) - 1 : n);
}

#endif /* FEATURE_MYSONDY */
