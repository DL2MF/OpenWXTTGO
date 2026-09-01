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

/* Nordic UART service: the de-facto "serial over BLE" the app connects to. */
#define NUS_SVC "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_RX  "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"   /* app -> receiver */
#define NUS_TX  "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"   /* receiver -> app */

/* Refuse to start below this much free heap. NimBLE needs roughly 25-30 kB;
   the margin leaves room for the web server and an MQTT TLS session. */
#define MYSONDY_BLE_MINHEAP 60000

static NimBLEServer *srv = NULL;
static NimBLECharacteristic *txc = NULL;
static volatile bool connected = false;
static bool started = false;
static unsigned long lastTx = 0;
static char line[MYSONDY_LINEBUF];
static MySondyRx bleRx;      /* own framing buffer: see MySondyRx in MySondy.h */

class SrvCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s) { connected = true; }
  void onDisconnect(NimBLEServer *s) {
    connected = false;
    NimBLEDevice::startAdvertising();   /* let the app reconnect */
  }
};

class RxCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c) {
    std::string v = c->getValue();
    /* Feed byte by byte through the same framing the serial port uses, so
       both transports accept exactly the same commands. */
    for (size_t i = 0; i < v.size(); i++) {
      const char *reply = mysondyFeed(&bleRx, v[i]);
      if (reply && txc && connected) {
        txc->setValue((uint8_t *)reply, strlen(reply));
        txc->notify();
      }
    }
  }
};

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

  srv = NimBLEDevice::createServer();
  srv->setCallbacks(new SrvCB());

  NimBLEService *svc = srv->createService(NUS_SVC);
  txc = svc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *rxc =
      svc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rxc->setCallbacks(new RxCB());
  svc->start();

  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(NUS_SVC);
  adv->setScanResponse(true);
  adv->start();

  started = true;
  Serial.printf("MySondy BLE: advertising as \"%s\", %u bytes of heap left\n",
                name, (unsigned)ESP.getFreeHeap());
}

void mysondyBleLoop() {
  if (!started || !connected || !txc) return;
  if (millis() - lastTx < 1000) return;
  lastTx = millis();
  int n = mysondyStatusLine(line, sizeof(line));
  if (n <= 0) return;
  if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;   /* snprintf returns want */
  /* One notification per line. The default 23-byte ATT MTU would fragment a
     telemetry line; NimBLE negotiates a larger MTU with the app on connect,
     and a line is at most ~120 bytes. */
  txc->setValue((uint8_t *)line, n);
  txc->notify();
}

#endif /* __has_include(<NimBLEDevice.h>) */
#endif /* FEATURE_MYSONDY && FEATURE_MYSONDY_BLE */
