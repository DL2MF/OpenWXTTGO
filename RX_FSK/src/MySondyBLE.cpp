/*
 * MySondyBLE.cpp
 * BLE transport for the MySondy Go protocol, over the Nordic UART service the
 * app expects (BLE, not classic Bluetooth, as the API document states).
 *
 * Built on NimBLE-Arduino (h2zero/NimBLE-Arduino), NOT the Bluedroid stack
 * bundled with the ESP32 core: Bluedroid was measured at +717 kB of flash on
 * this firmware, which is 109 % of the 1.875 MB app partition and does not
 * link. Install NimBLE-Arduino through the Arduino Library Manager and set
 * FEATURE_MYSONDY_BLE to 1 in features.h.
 *
 * Heap is the thing to watch, not flash: free heap while decoding is around
 * 75 kB on a TTGO with WiFi and MQTT up, and it is already fragmented enough
 * that a 24 kB contiguous request fails. mysondyBleSetup() therefore refuses
 * to start the stack below MYSONDY_BLE_MINHEAP and says so, rather than
 * bringing the receiver down with a failed allocation.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include "MySondy.h"

#if FEATURE_MYSONDY && FEATURE_MYSONDY_BLE

#if !defined(__has_include) || !__has_include(<NimBLEDevice.h>)

/* Guard the whole implementation, so a missing library produces this one
   sentence instead of a hundred follow-on errors about undeclared types. */
#error "FEATURE_MYSONDY_BLE=1 needs the NimBLE-Arduino library, which is not installed. \
Arduino IDE: Tools > Manage Libraries, search \"NimBLE-Arduino\" (h2zero) and install a \
1.4.x version - the 2.x line targets ESP32 core 3.x and changes the callback API this \
file uses. PlatformIO: add h2zero/NimBLE-Arduino@^1.4.2 to lib_deps. \
Or set FEATURE_MYSONDY_BLE back to 0 in features.h to build without BLE."

#else

#include <NimBLEDevice.h>
#include "Sonde.h"

/* Nordic UART service: the de-facto "serial over BLE". The MySondy API
   document says only "Serial over BLE" and names no UUIDs, so we serve two
   profiles at once and let the app pick whichever it looks for:
     - Nordic UART (6E400001...), what the arduino-esp32 BLE_uart example uses
     - the HM-10 / JDY "BLE serial" profile (FFE0/FFE1), the other common one
   Both carry exactly the same bytes. An app that wants one simply ignores the
   other, so this costs a few hundred bytes and removes a guess. */
#define NUS_SVC "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_RX  "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"   /* app -> receiver */
#define NUS_TX  "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"   /* receiver -> app */
#define HM10_SVC  "FFE0"
#define HM10_CHAR "FFE1"    /* one characteristic, both directions */

/* Refuse to start below this much free heap. NimBLE needs roughly 25-30 kB;
   the margin leaves room for the web server and an MQTT TLS session. */
#define MYSONDY_BLE_MINHEAP 60000

static NimBLEServer *srv = NULL;
static NimBLECharacteristic *txc = NULL;   /* NUS TX, notify */
static NimBLECharacteristic *hmc = NULL;   /* FFE1, notify + write */
static volatile bool connected = false;
static volatile bool subscribed = false;
static bool started = false;
static unsigned long lastTx = 0;
static unsigned long txCount = 0;
static char line[MYSONDY_LINEBUF];
static MySondyRx bleRx;      /* own framing buffer: see MySondyRx in MySondy.h */

/* Every diagnostic goes through this. With mysondy.active=1 the serial
   takeover has already nulled the UART handle, so these are no-ops and cost
   nothing; set mysondy.active=0 to watch a connection attempt. */
#define BLELOG(...) Serial.printf("MySondy BLE: " __VA_ARGS__)

static void sendLine(const char *buf, int n) {
  if (n <= 0) return;
  if (txc) { txc->setValue((uint8_t *)buf, n); txc->notify(); }
  if (hmc) { hmc->setValue((uint8_t *)buf, n); hmc->notify(); }
  txCount++;
  if (txCount <= 3) BLELOG("sent (%d bytes) %.*s", n, n, buf);
}

static void sendStatus() {
  int n = mysondyStatusLine(line, sizeof(line));
  if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;   /* snprintf returns want */
  sendLine(line, n);
}

class SrvCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, ble_gap_conn_desc *desc) {
    connected = true;
    BLELOG("connected, handle %d, interval %d, mtu %d\n", desc->conn_handle,
           desc->conn_itvl, NimBLEDevice::getMTU());
    /* Do not stop advertising: some apps open a second link. */
    NimBLEDevice::startAdvertising();
  }
  void onDisconnect(NimBLEServer *s) {
    connected = false;
    subscribed = false;
    BLELOG("disconnected after %lu notifications; advertising again\n", txCount);
    txCount = 0;
    NimBLEDevice::startAdvertising();
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc *desc) {
    BLELOG("MTU negotiated to %d\n", mtu);
  }
};

class RxCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c) {
    std::string v = c->getValue();
    BLELOG("app wrote %u bytes: %.*s\n", (unsigned)v.size(), (int)v.size(), v.c_str());
    /* Feed byte by byte through the same framing the serial port uses, so
       both transports accept exactly the same commands. */
    for (size_t i = 0; i < v.size(); i++) {
      const char *reply = mysondyFeed(&bleRx, v[i]);
      if (reply && *reply) sendLine(reply, strlen(reply));
    }
  }
  void onSubscribe(NimBLECharacteristic *c, ble_gap_conn_desc *desc, uint16_t subValue) {
    BLELOG("app subscribed to %s (value %d)\n", c->getUUID().toString().c_str(), subValue);
    if (subValue) {
      subscribed = true;
      /* Answer straight away. An app that shows "disconnected" is usually
         waiting for a first line, and up to a second of silence is enough. */
      sendStatus();
      lastTx = millis();
    }
  }
};

static RxCB rxcb;

void mysondyBleSetup() {
  if (!sonde.config.mysondy.ble) return;
  size_t heap = ESP.getFreeHeap();
  if (heap < MYSONDY_BLE_MINHEAP) {
    Serial.printf("MySondy BLE: only %u bytes of heap free, need %u; not starting\n",
                  (unsigned)heap, (unsigned)MYSONDY_BLE_MINHEAP);
    return;
  }

  const char *name = sonde.config.mysondy.call[0] ? sonde.config.mysondy.call
                                                  : sonde.config.mdnsname;
  NimBLEDevice::init(name);
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);   /* modest TX power, less coex noise */
  /* NimBLE's default ATT MTU is 23, which leaves 20 payload bytes - a
     telemetry line is ~120 and would be silently truncated on every notify.
     Ask for a big one; the app's request is granted up to this value. */
  NimBLEDevice::setMTU(247);

  srv = NimBLEDevice::createServer();
  srv->setCallbacks(new SrvCB());

  NimBLEService *svc = srv->createService(NUS_SVC);
  txc = svc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::NOTIFY);
  txc->setCallbacks(&rxcb);                 /* for onSubscribe */
  NimBLECharacteristic *rxc =
      svc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rxc->setCallbacks(&rxcb);
  svc->start();

  NimBLEService *hsvc = srv->createService(HM10_SVC);
  hmc = hsvc->createCharacteristic(HM10_CHAR, NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ |
                                              NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  hmc->setCallbacks(&rxcb);
  hsvc->start();

  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(NUS_SVC);
  adv->addServiceUUID(HM10_SVC);
  adv->setScanResponse(true);               /* name goes in the scan response */
  adv->start();

  started = true;
  Serial.printf("MySondy BLE: advertising as \"%s\" with %s and %s, %u bytes of heap left\n",
                name, NUS_SVC, HM10_SVC, (unsigned)ESP.getFreeHeap());
}

void mysondyBleLoop() {
  if (!started || !connected) return;
  if (millis() - lastTx < 1000) return;
  lastTx = millis();
  if (!subscribed) return;      /* nothing is listening yet */
  sendStatus();
}

#endif /* __has_include(<NimBLEDevice.h>) */
#endif /* FEATURE_MYSONDY && FEATURE_MYSONDY_BLE */
