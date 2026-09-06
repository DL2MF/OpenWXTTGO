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
#include "WifiMgr.h"

/* The UUIDs and the advertised name come from the official MySondyGO v4.1
   firmware image, and the role of each was then read off a real receiver:
   a third TTGO flashed with MySondyGO 3.10, inspected with nRF Connect.

     service  53797269-614d-6972-6b6f-44616c6d6f6e
       RX     53797268-614d-6972-6b6f-44616c6d6f7e  WRITE, WRITE_NR
       TX     53797267-614d-6972-6b6f-44616c6d6f8e  NOTIFY, READ, WRITE_NR

   Note which is which. The three strings sit in the image in the order 69,
   68, 67, and that IS the declaration order - service, RX, TX - not the
   reverse. Guessing the other way round made ...6f8e the service and ...6f6e
   the TX characteristic, so the apps connected, failed to find a service with
   the UUID they wanted, and dropped the link without issuing a single ATT
   request. nRF Connect never noticed, because it does not look for a
   particular UUID. Do not "tidy" these into ascending order. */
#define MYS_SVC "53797269-614d-6972-6b6f-44616c6d6f6e"
#define MYS_RX  "53797268-614d-6972-6b6f-44616c6d6f7e"   /* app -> receiver */
#define MYS_TX  "53797267-614d-6972-6b6f-44616c6d6f8e"   /* receiver -> app */

/* Nordic UART, available as a second unadvertised service so a generic BLE
   terminal (nRF Connect's UART tab) can watch the same stream without an app.
   Off unless mysondy.nus=1: the original receiver does not have it, and a
   client that walks the whole GATT table rather than looking services up by
   UUID may not cope with one that is not on the real hardware. */
#define NUS_SVC "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_RX  "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_TX  "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

/* What actually decides whether the stack comes up is the largest CONTIGUOUS
   block, not the total: NimBLE's host allocation is one big request and the
   heap is fragmented by then. Gating on the total was measuring the wrong
   number - an M5 with 54.8 kB free, comfortably enough, was refused by a
   60 kB total gate.

   Note the ~50 kB of Bluetooth controller DRAM does not appear in these
   figures at all when mysondy.ble=1: it is reserved before the heap is set
   up, so a receiver with BLE enabled always looks poorer than the same board
   with it off. Do not read a low total here as "no room for BLE". */
#define MYSONDY_BLE_MINHEAP  45000   /* total free */
#define MYSONDY_BLE_MINBLOCK 26000   /* largest contiguous block */

/* A failed start is recoverable now (WiFi comes straight back), so a marginal
   heap is worth one more try a little later rather than an immediate
   lockout until reboot. */
#define MYSONDY_BLE_TRIES     2
#define MYSONDY_BLE_RETRY_MS  45000UL

static NimBLEServer *srv = NULL;
static NimBLECharacteristic *mysTx = NULL, *mysRx = NULL, *nusTx = NULL;
static volatile bool bleConnected = false;
/* Which characteristics the peer actually subscribed to. Notifying one it did
   not ask for is not merely wasteful: with the line split into chunks, a peer
   listening on two characteristics receives chunk1(A) chunk1(B) chunk2(A)...
   and reassembles nonsense. Send only where somebody is listening. */
static volatile bool subTx = false, subRx = false, subNus = false;
static volatile uint16_t connMtu = 23;      /* until the peer negotiates up */
static unsigned long connectedAt = 0;
static bool quietWarned = false;
static volatile uint16_t connHandle = 0;
static bool started = false;
static unsigned long lastTx = 0;
static unsigned long txCount = 0;
static char line[MYSONDY_LINEBUF];
static char pending[MYSONDY_LINEBUF];       /* reply queued by a BLE callback */
static volatile bool pendingSet = false;
static char bleName[24];
static MySondyRx bleRx;      /* own framing buffer: see MySondyRx in MySondy.h */

/* Every diagnostic goes through this. With mysondy.active=1 the serial
   takeover has already nulled the UART handle, so these are no-ops and cost
   nothing; set mysondy.active=0 to watch a connection attempt. */
#define BLELOG(...) Serial.printf("MySondy BLE: " __VA_ARGS__)

/* A notification carries MTU-3 bytes, and a peer that never runs an MTU
   exchange leaves that at 20 - a quarter of one telemetry line, which is what
   an app sees as a dead link. Asking for a bigger MTU is not enough on its
   own: the exchange is the client's to start, and not every client does. So
   split the line and send it as consecutive notifications; the "/o\r\n"
   terminator is what lets the app put the pieces back together, which is
   presumably why the protocol has one. Works at MTU 23 and at 247 alike.
   Called only from mysondyBleLoop(), i.e. from loopTask - never from a NimBLE
   callback, where a delay() would stall the host task. */
/* Keep the characteristic values current whether or not anyone has
   subscribed. A GATT client is entitled to simply read them, and until now
   they held nothing at all: sendStatus() ran only once a peer had subscribed,
   so a client that reads first and subscribes second found an empty value and
   had every reason to conclude the receiver had nothing to say. */
static void publish(const char *buf, int n) {
  if (n <= 0) return;
  if (mysTx) mysTx->setValue((uint8_t *)buf, n);
  if (mysRx) mysRx->setValue((uint8_t *)buf, n);
  if (nusTx) nusTx->setValue((uint8_t *)buf, n);
}

/* Push one buffer out as consecutive notifications of at most MTU-3 bytes. */
static void notifyRaw(const char *buf, int n) {
  size_t chunk = (connMtu > 23) ? (size_t)connMtu - 3 : 20;
  for (int off = 0; off < n; off += chunk) {
    size_t len = (size_t)(n - off) < chunk ? (size_t)(n - off) : chunk;
    if (subTx  && mysTx) { mysTx->setValue((uint8_t *)buf + off, len); mysTx->notify(); }
    if (subRx  && mysRx) { mysRx->setValue((uint8_t *)buf + off, len); mysRx->notify(); }
    if (subNus && nusTx) { nusTx->setValue((uint8_t *)buf + off, len); nusTx->notify(); }
    if ((size_t)(off + (int)chunk) < (size_t)n) delay(8);   /* let the stack drain */
  }
}

static void sendLine(const char *buf, int n) {
  if (n <= 0) return;

  /* The line terminator goes in its OWN notification, and the payload must not
     carry it. Trova la Sonda splits each notification on "/" and rejects the
     message unless the last field is exactly "o":

         val campi = msg.split("/")
         if (campi[campi.size-1] != "o") { ...manca terminatore messaggio; return }

     With "\r\n" appended to the same packet that field is "o\r\n" and every
     message we send is dropped - which is why the app could set a frequency
     (that direction is ours to parse) but showed no channel, no sonde detail
     and a settings screen that never finished. The real receiver sends the
     CRLF separately; the app has an explicit `if (v != "\r\n")` guard for it,
     and MySondy GO still sees the CRLF arrive. */
  int body = n;
  while (body > 0 && (buf[body - 1] == '\n' || buf[body - 1] == '\r')) body--;
  if (body <= 0) return;

  notifyRaw(buf, body);
  publish(buf, body);           /* a reader gets the line, terminator excluded */
  if (body < n) { delay(8); notifyRaw(buf + body, n - body); }

  txCount++;
  if (txCount <= 3) BLELOG("sent %d bytes + terminator: %.*s\n", body, body, buf);
}

static int buildStatus() {
  int n = mysondyStatusLine(line, sizeof(line));
  if (n > (int)sizeof(line) - 1) n = sizeof(line) - 1;   /* snprintf returns want */
  return n;
}

class SrvCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, ble_gap_conn_desc *desc) {
    bleConnected = true;
    connHandle = desc->conn_handle;
    connMtu = s->getPeerMTU(desc->conn_handle);
    connectedAt = millis();
    quietWarned = false;
    BLELOG("connected to %s, handle %d, interval %d, mtu %d\n",
           NimBLEAddress(desc->peer_ota_addr).toString().c_str(),
           desc->conn_handle, desc->conn_itvl, connMtu);
    /* Deliberately quiet from here until the peer has finished discovery.
       We used to start an MTU exchange of our own and restart advertising
       right here. Both are things the original receiver does not do, and the
       log showed the cost: a client that runs its own MTU exchange (the apps
       do; nRF Connect does not) ended up with two ATT transactions in flight
       on the same bearer, and Android's discoverServices() then gave up
       silently - connect, MTU, eleven seconds of nothing, disconnect. The
       chunking in sendLine() already copes with an MTU of 23, so there is
       nothing to gain by asking. Advertising resumes on disconnect. */
  }
  void onDisconnect(NimBLEServer *s) {
    bleConnected = false;
    subTx = subRx = subNus = false;
    connMtu = 23;
    BLELOG("disconnected after %lu notifications; advertising again\n", txCount);
    txCount = 0;
    NimBLEDevice::startAdvertising();
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc *desc) {
    connMtu = mtu;
    BLELOG("MTU negotiated to %d\n", mtu);
  }
};

class ChrCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c) {
    std::string v = c->getValue();
    BLELOG("app wrote %u bytes: %.*s\n", (unsigned)v.size(), (int)v.size(), v.c_str());
    /* Feed byte by byte through the same framing the serial port uses, so
       both transports accept exactly the same commands. The reply is handed
       to the loop rather than sent here: this runs in the NimBLE host task. */
    for (size_t i = 0; i < v.size(); i++) {
      const char *reply = mysondyFeed(&bleRx, v[i]);
      if (reply && *reply) {
        strncpy(pending, reply, sizeof(pending) - 1);
        pending[sizeof(pending) - 1] = 0;
        pendingSet = true;
      }
    }
  }
  void onRead(NimBLECharacteristic *c) {
    BLELOG("app read %s (%u bytes available)\n", c->getUUID().toString().c_str(),
           (unsigned)c->getValue().length());
  }
  void onSubscribe(NimBLECharacteristic *c, ble_gap_conn_desc *desc, uint16_t subValue) {
    BLELOG("app subscribed to %s (value %d, mtu %d)\n",
           c->getUUID().toString().c_str(), subValue, connMtu);
    bool on = subValue != 0;
    if (c == mysTx)      subTx  = on;
    else if (c == mysRx) subRx  = on;
    else if (c == nusTx) subNus = on;
    if (on) lastTx = millis() - 1000;   /* answer on the next pass, not in 1 s */
  }
};

static ChrCB chrcb;

void mysondyBleSetup() {
  if (!sonde.config.mysondy.ble) return;
  /* mysondy.ble was 0 at boot, so setup() handed the Bluetooth controller's
     DRAM back to the heap. That is one-way: esp_bt_controller_init() now
     fails with ESP_ERR_NO_MEM whatever the free heap says. Switching the
     setting on in the WebUI therefore only takes effect after a reboot. */
  if (btMemReleased) {
    Serial.println("MySondy BLE: not starting - the Bluetooth controller memory was "
                   "released at boot because mysondy.ble was 0 then.");
    Serial.println("MySondy BLE: the setting is saved; reboot the receiver to activate BLE.");
    return;
  }
  size_t heap  = ESP.getFreeHeap();
  size_t block = ESP.getMaxAllocHeap();     /* largest contiguous block */
  Serial.printf("MySondy BLE: heap %u free, largest block %u (need %u / %u)\n",
                (unsigned)heap, (unsigned)block,
                (unsigned)MYSONDY_BLE_MINHEAP, (unsigned)MYSONDY_BLE_MINBLOCK);
  if (heap < MYSONDY_BLE_MINHEAP || block < MYSONDY_BLE_MINBLOCK) {
    Serial.println("MySondy BLE: not enough room; not starting");
    return;
  }

  /* The apps look for this exact shape - it is the template in the original
     firmware - so the name is derived from the chip id, not from
     mysondy.call. The call sign is a protocol field (MYCALL), not the BLE
     name. */
  uint64_t mac = ESP.getEfuseMac();

  /* Android keeps a per-address cache of a device's attribute table, in
     /data/misc/bluetooth/gatt_cache_<address>, and for an unbonded peer it
     has no way to learn the table changed: Service Changed indications only
     reach bonded peers. Turning Bluetooth off and on does not delete those
     files. So a phone that saw this receiver when it served Nordic UART goes
     on being handed that table, finds no MySondy service in it, and gives up
     - which is exactly the log we have, and exactly why nRF Connect still
     works: it calls the hidden BluetoothGatt.refresh() and the apps do not.
     Bumping mysondy.blegen changes the advertised address, so every phone
     treats this as a device it has never seen. */
  if (sonde.config.mysondy.blegen) mac ^= (uint64_t)(sonde.config.mysondy.blegen & 0xff);
  snprintf(bleName, sizeof(bleName), "MySondyGO-%04X%08X",
           (uint16_t)(mac >> 32), (uint32_t)mac);

  NimBLEDevice::init(bleName);
  if (sonde.config.mysondy.blegen) {
    uint8_t rnd[6];
    for (int i = 0; i < 6; i++) rnd[i] = (uint8_t)(mac >> (8 * i));
    rnd[5] |= 0xC0;                  /* a static random address, per the spec */
    int rc = ble_hs_id_set_rnd(rnd);
    if (rc == 0) NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RANDOM);
    Serial.printf("MySondy BLE: address generation %d, %s\n",
                  sonde.config.mysondy.blegen,
                  rc == 0 ? "using a fresh static random address"
                          : "could not set it, staying on the chip address");
  }
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);   /* modest TX power, less coex noise */
  NimBLEDevice::setMTU(247);                /* the most we will agree to */

  static SrvCB srvcb;          /* static: a live swap restarts this repeatedly */
  srv = NimBLEDevice::createServer();
  srv->setCallbacks(&srvcb);

  /* RX first, then TX, with exactly the properties the real receiver
     publishes - read off nRF Connect against a TTGO running MySondyGO 3.10. */
  NimBLEService *svc = srv->createService(MYS_SVC);
  mysRx = svc->createCharacteristic(MYS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  mysTx = svc->createCharacteristic(MYS_TX, NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ |
                                            NIMBLE_PROPERTY::WRITE_NR);
  mysTx->setCallbacks(&chrcb);
  mysRx->setCallbacks(&chrcb);
  svc->start();

  if (sonde.config.mysondy.nus) {
    NimBLEService *nsvc = srv->createService(NUS_SVC);
    nusTx = nsvc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::NOTIFY);
    nusTx->setCallbacks(&chrcb);
    NimBLECharacteristic *nusRx =
        nsvc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    nusRx->setCallbacks(&chrcb);
    nsvc->start();
  }

  /* Only the MySondy service goes in the advertisement: a 128-bit UUID costs
     18 of the 31 bytes, so two would not fit. The name rides in the scan
     response, and the Nordic service is still there after connecting. */
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(MYS_SVC);
  adv->setScanResponse(true);
  adv->start();

  /* Which "3/..." variant the "?" command answers with over BLE. The API
     document says BLE gets 21 fields and serial 25, and that is the default -
     but the same document calls SIGN "dBm" when the hardware sends a positive
     half-integer, so it is not above being wrong. mysondy.blefull=1 sends the
     25-field variant here too, for an app that expects it. */
  bleRx.serial = sonde.config.mysondy.blefull ? 1 : 0;

  started = true;
  publish(line, buildStatus());   /* never advertise with an empty value */
  Serial.printf("MySondy BLE: advertising as \"%s\", service %s%s, "
                "%u bytes of heap left\n", bleName, MYS_SVC,
                sonde.config.mysondy.nus ? " (+ Nordic UART for debugging)" : "",
                (unsigned)ESP.getFreeHeap());
}

bool mysondyBleActive() { return started; }

/* Tear the stack down so WiFi can have the heap back. The Bluetooth
   controller DRAM is deliberately NOT released here:
   esp_bt_controller_mem_release() is one-way, and BLE has to be able to start
   again on the next decoded sonde. That is the price of the live swap - the
   network runs about 37 kB poorer than it would with BLE compiled out. */
static void mysondyBleStop() {
  if (!started) return;
  unsigned before = ESP.getFreeHeap();
  NimBLEDevice::deinit(true);
  srv = NULL; mysTx = mysRx = nusTx = NULL;
  started = false; bleConnected = false;
  subTx = subRx = subNus = false;
  connMtu = 23; txCount = 0;
  Serial.printf("MySondy BLE: stopped, heap %u -> %u\n",
                before, (unsigned)ESP.getFreeHeap());
}

/* The WebUI toggle. Runtime only - config.txt is not rewritten, so a reboot
   returns to whatever mysondy.ble says there. */
void mysondyBleSetEnabled(bool on) {
  sonde.config.mysondy.ble = on ? 1 : 0;
  if (!on && started) { mysondyBleStop(); restartNetworkAfterBle(); }
}

/* ---------------------------------------------------------------- boot path

   Free heap is not what decides whether NimBLE comes up - the largest
   contiguous block is, and once the WiFi driver, lwIP, AsyncTCP and an HTTPS
   session have run, the heap is confetti. Measured on an M5 Core Basic:

     after shutting the whole network down again:  54756 free, largest 21492
     45 s later, same board:                       54740 free, largest 10228

   Stopping WiFi hands the bytes back but not the contiguity, and it gets
   worse the longer the receiver has been up. So a live swap into BLE cannot
   be made to work by lowering a threshold: BLE has to start before WiFi has
   ever run.

   That fights the bledelay window, which exists so a receiver that boots
   into BLE can still be reached over the WebUI to turn it off again. Both are
   kept by rebooting: the window runs as before with WiFi up, and when it
   expires the firmware sets an RTC flag and restarts. On that next boot BLE
   starts in setup(), on a whole heap, and WiFi is never brought up.

   RTC_NOINIT_ATTR survives a software reset but not a power cycle, and the
   flag is only honoured on ESP_RST_SW, so pulling the plug is the escape
   hatch: the receiver comes back with WiFi and the WebUI. */
#define BLE_DIRECT_MAGIC 0x5B1EC0DEUL
RTC_NOINIT_ATTR static uint32_t bleDirectFlag;

/* Without this the one-shot path retried every loop and the live path retried
   on every decoded sonde, each time tearing WiFi down first - so a receiver
   that cannot start BLE ended up with neither radio, permanently. */
static bool bleGaveUp = false;
static int  bleTries = 0;
static unsigned long bleNextTry = 0;

/* Bring the network back after a failed start. Retry once more later in case
   the heap was momentarily tight (a SondeHub upload, a web client); after
   that stop trying until the next reboot. */
static void bleFailed(const char *why) {
  restartNetworkAfterBle();
  if (++bleTries >= MYSONDY_BLE_TRIES) {
    bleGaveUp = true;
    Serial.printf("MySondy BLE: %s - giving up until the next reboot\n", why);
  } else {
    bleNextTry = millis() + MYSONDY_BLE_RETRY_MS;
    Serial.printf("MySondy BLE: %s - WiFi is back, trying once more in %lu s\n",
                  why, MYSONDY_BLE_RETRY_MS / 1000UL);
  }
}

void mysondyBleBootDirect() {
  if (!sonde.config.mysondy.ble || sonde.config.mysondy.blelive) return;
  /* Only a restart we asked for. A power-on leaves this RTC word undefined,
     and the reset-reason test keeps a reset button from counting either. */
  if (esp_reset_reason() != ESP_RST_SW) return;
  if (bleDirectFlag != BLE_DIRECT_MAGIC) return;
  bleDirectFlag = 0;                       /* one boot only */

  Serial.println("MySondy BLE: rebooted to start BLE on an unfragmented heap");
  suppressNetworkForBle();
  mysondyBleSetup();
  if (!started) {
    /* Do not reboot into this again - that would be a loop. */
    bleGaveUp = true;
    Serial.println("MySondy BLE: even a fresh heap was not enough; bringing WiFi up instead");
    restartNetworkAfterBle();
  }
}

/* The one-shot delay has expired. Ask for the reboot described above rather
   than swapping in place, which the heap cannot support. */
static void bleRebootIntoBle() {
  bleDirectFlag = BLE_DIRECT_MAGIC;
  Serial.println("MySondy BLE: restarting to start BLE with the whole heap available.");
  Serial.println("MySondy BLE: WiFi will stay off; power-cycle the receiver to get the WebUI back.");
  Serial.flush();
  delay(200);
  ESP.restart();
}

void mysondyBleTakeover() {
  static bool announced = false;
  static unsigned long lastLive = 0;

  if (!sonde.config.mysondy.ble) { if (started) { mysondyBleStop(); restartNetworkAfterBle(); } return; }
  if (bleGaveUp) return;
  if (bleTries && !started && millis() < bleNextTry) return;   /* waiting to retry */

  /* Known-hopeless case: check it before touching WiFi, so the WebUI stays up
     and can show why nothing happened. */
  if (btMemReleased) {
    if (!announced) {
      announced = true;
      Serial.println("MySondy BLE: enabled, but the controller memory was released at "
                     "boot (mysondy.ble was 0 then). Reboot to activate BLE; "
                     "WiFi is left running.");
    }
    bleGaveUp = true;
    return;
  }

  /* --- live swap: WiFi is the normal state, BLE runs while a sonde does --- */
  if (sonde.config.mysondy.blelive) {
    bool live = sonde.si()->d.validID;
    if (live) lastLive = millis();
    if (!announced) {
      announced = true;
      Serial.printf("MySondy BLE: live mode - WiFi stays up, BLE starts on the "
                    "first decoded sonde and hands back after %d s idle\n",
                    sonde.config.mysondy.bleidle);
    }
    if (!started) {
      if (live) {
        shutdownNetworkForBle();
        mysondyBleSetup();
        if (!started) bleFailed("the stack refused to start even with WiFi down");
      }
      return;
    }
    /* Keep the link while a phone is actually connected, however quiet the
       band is - dropping it mid-flight is worse than a late WebUI. */
    if (bleConnected) { lastLive = millis(); return; }
    unsigned long idle = (unsigned long)(sonde.config.mysondy.bleidle > 0 ?
                                         sonde.config.mysondy.bleidle : 60) * 1000UL;
    if (millis() - lastLive > idle) {
      Serial.println("MySondy BLE: no sonde and no client - handing the radio back to WiFi");
      mysondyBleStop();
      restartNetworkAfterBle();
    }
    return;
  }

  /* --- one-shot: BLE takes over for good once bledelay has passed --- */
  if (started) return;
  unsigned long due = (unsigned long)sonde.config.mysondy.bledelay * 1000UL;
  if (!announced) {
    announced = true;
    Serial.printf("MySondy BLE: WiFi and the WebUI stay up for %d s, then the "
                  "receiver reboots into BLE; set mysondy.ble=0 there if you "
                  "want to keep WiFi\n",
                  sonde.config.mysondy.bledelay);
  }
  if (millis() < due) return;
  bleRebootIntoBle();
}

void mysondyBleLoop() {
  if (!started) return;
  if (bleConnected && pendingSet) {
    pendingSet = false;
    sendLine(pending, strlen(pending));
    /* Give the answer a clean window. A client that treats the notifications
       following its request as the reply must not find a periodic status line
       mixed in, so the next one is a full interval away rather than possibly
       the very next thing on the wire. */
    lastTx = millis();
  }
  if (millis() - lastTx < 1000) return;
  lastTx = millis();

  int n = buildStatus();
  publish(line, n);        /* always readable, connection or not */
  if (!bleConnected) return;
  /* A peer that connects and then never writes a CCCD has failed at service
     discovery, not at reading our data. Say so, rather than leaving a silent
     link that looks identical to a working one. */
  if (!subTx && !subRx && !subNus) {
    if (millis() - connectedAt > 5000 && !quietWarned) {
      quietWarned = true;
      BLELOG("connected for 5 s and the peer has subscribed to nothing.\n");
      BLELOG("  nRF Connect discovers this same table and streams from it, at "
             "this heap and at a never-before-seen address, so the server is "
             "not the problem - capture an HCI snoop log on the phone to see "
             "what its GATT client actually asks for.\n");
    }
    return;
  }
  sendLine(line, n);
}

#endif /* __has_include(<NimBLEDevice.h>) */
#endif /* FEATURE_MYSONDY && FEATURE_MYSONDY_BLE */
