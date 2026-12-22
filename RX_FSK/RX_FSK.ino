#include "features.h"
#include "version.h"

#include "axp20x.h"
#include "src/Pmu.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPAsyncWebServer.h>
#include <SPIFFS.h>
#include <SPI.h>
#include <Update.h>
#include <ESPmDNS.h>
#include <MicroNMEA.h>
#include <Ticker.h>
#include "esp_heap_caps.h"
#include "soc/rtc_wdt.h"

#include "src/SX1278FSK.h"
#include "src/Sonde.h"
#include "src/Display.h"
#include "src/Scanner.h"
#include "src/SondeStore.h"
#include "src/Tune.h"
#include "src/SysLoad.h"
#include "src/Watchdog.h"
#include "src/MySondy.h"
#include "src/geteph.h"
#include "src/rs92gps.h"
#include "src/import_api.h"
#include "src/RS41.h"
#include "src/GPSTask.h"
#include "src/InputKeys.h"
#include "src/MainState.h"
#include "src/WifiState.h"
#include "src/Uplink.h"
#include "src/FEATURE_API.h"
#include "src/FEATURE_SONDEHUB.h"
#include "src/WebUI.h"
#include "src/WifiMgr.h"
//#include "src/json.h"

#if FEATURE_MQTT
#include "src/mqtt.h"
#endif

//#define ESP_MEM_DEBUG 1
//int e;


static MainState mainState = ST_WIFISCAN; // ST_WIFISCAN;
const char *mainStateStr[5] = {"DECODER", "SPECTRUM", "WIFISCAN", "UPDATE", "TOUCHCALIB" };


AXP20X_Class axp;
#define PMU_IRQ             35
SemaphoreHandle_t axpSemaphore;
// 0: cleared; 1: set; 2: do not check, also query state of axp via i2c on each loop
uint8_t pmu_irq = 0;



#define LOCALUDPPORT 9002

// used by geteph.cpp
WiFiClient client;

/* One entry per enum SondeType (Sonde.h):
 * STYPE_API, STYPE_DFM, STYPE_RS41, STYPE_RS92, STYPE_M10M20, STYPE_M10, STYPE_M20, STYPE_MP3H, STYPE_IMET4
 * The list used to start at STYPE_DFM, so every uploaded type was shifted by one
 * and MP3H read past the end. Keep it aligned with manufacturer_string[]. */
const char *sondeTypeStrSH[NSondeTypes] = { "API"/*never sent*/, "DFM", "RS41", "RS92",
                                            "Mxx"/*never sent*/, "M10", "M20", "MRZ", "iMet-4" };


#if FEATURE_SONDEHUB
#define SONDEHUB_STATION_UPDATE_TIME (60*60*1000) // 60 min
#define SONDEHUB_MOBILE_STATION_UPDATE_TIME (30*1000) // 30 sec
WiFiClient shclient;	// Sondehub v2
int apiImportInterval = 0;
char apiImport = 0;
unsigned long time_last_update = 0;
#endif

/* The OpenWX upload/import API gets its own socket. It used to share shclient
   with the SondeHub uploader, and sondeapi_reply_handler() - which runs first
   and unconditionally - drained every byte off it, so the "HTTP/1.1 200"
   that releases SondeHub from SH_CONN_WAITACK was consumed by the wrong
   handler and the uploader sat in WAITACK dropping frames. */
WiFiClient apiclient;

// JSON over TCP for communicating with the rdzwx-go Android app
WiFiServer rdzserver(14570);
WiFiClient rdzclient;

#if FEATURE_MQTT
unsigned long lastMqttStatus = 0;
unsigned long lastMqttAwtrix = 0;
boolean mqttEnabled;
MQTT mqttclient;
#endif

#if FEATURE_OPENWX
#define OWX_TIMEOUT (60)  // 60 sec

#if !FEATURE_SONDEHUB
WiFiClient shclient;      // we need WLAN
int apiImportInterval = 0;
char apiImport = 0;
unsigned long time_last_update = 0;
#endif
#endif

boolean forceReloadScreenConfig = false;

// Frames decoded successfully since boot (reported in live.json)
unsigned long totalFrames = 0;
/* Frames since 00:00 UTC. The receiver's clock is UTC (WifiMgr configures NTP
   with a zero offset), and so is every other time this project deals with -
   sonde timestamps, SondeHub, GPX - so the day rolls at UTC midnight. Counted
   here rather than in the browser because a page opened at noon has no way to
   know what happened before it was opened. */
unsigned long framesToday = 0;
static int framesTodayYday = -1;

/* Battery voltage, sampled here on the main loop task and read by live.json.
   The web handler used to call axp.getBattVoltage() itself, from the AsyncTCP
   task and without axpSemaphore - and an AXP register read is two separate
   Wire transactions with the bus lock released in between, so a poll landing
   inside handlePMUirq()'s readIRQ() could hand it a battery ADC byte as an
   interrupt status and fake a power-button press. */
float lastBattVoltage = -1;
extern bool pmu_found;      /* both defined further down this file */
static void sampleBattery() {
  static unsigned long last = 0;
  if (millis() - last < 5000) return;
  last = millis();
  if (pmu_found) {
    xSemaphoreTake(axpSemaphore, portMAX_DELAY);
    lastBattVoltage = pmuBattVoltage() * 0.001;
    xSemaphoreGive(axpSemaphore);
  } else if (sonde.config.batt_adc >= 0) {
    lastBattVoltage = (float)(analogRead(sonde.config.batt_adc)) / 4095 * 2 * 3.3 * 1.1;
  }
}



static int lastDisplay = 1;
static int currentDisplay = 1;

// timestamp when spectrum display was activated
static unsigned long specTimer;









const char *getStateStr(int what) {
  if (what < 0 || what >= (sizeof(mainStateStr) / sizeof(const char *)))
    return "--";
  else
    return mainStateStr[what];
}

void sx1278Task(void *parameter) {
  /* new strategy:
      background tasks handles all interactions with sx1278.
      implementation is decoder specific.
      This task is a simple infinit loop that
       (a) initially and after frequency or mode change calls <decoder>.setup()
       (b) then repeatedly calls <decoder>.receive() which should
           (1) update data in the Sonde structure (additional updates may be done later in main loop/waitRXcomplete)
           (2) set output flag receiveResult (success/error/timeout and keybord events)

  */
  watchdogAddTask();
  while (1) {
    watchdogFeed();
    if (rxtask.activate >= 128) {
      // activating sx1278 background task...
      Serial.printf("RXtask: start DECODER for sonde %d (was %s)\n", rxtask.activate & 0x7f, getStateStr(rxtask.mainState));
      rxtask.mainState = ST_DECODER;
      rxtask.currentSonde = rxtask.activate & 0x7F;
      sonde.setup();
    } else if (rxtask.activate != -1) {
      Serial.printf("RXtask: start %s (was %s)\n", getStateStr(rxtask.activate), getStateStr(rxtask.mainState));
      rxtask.mainState = rxtask.activate;
    }
    rxtask.activate = -1;
    /* only if mainState is ST_DECODER */
    if (rxtask.mainState != ST_DECODER) {
      delay(100);
      continue;
    }
    sonde.receive();
    delay(20);
  }
}



#define SSD1306_ADDRESS 0x3c
bool ssd1306_found = false;
bool pmu_found = false;

int scanI2Cdevice(void)
{
  byte err, addr;
  int nDevices = 0;
  for (addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    err = Wire.endTransmission();
    if (err == 0) {
      Serial.print("I2C device found at address 0x");
      if (addr < 16)
        Serial.print("0");
      Serial.print(addr, HEX);
      Serial.println(" !");
      nDevices++;

      if (addr == SSD1306_ADDRESS) {
        ssd1306_found = true;
        Serial.println("ssd1306 display found");
      }
      if (addr == AXP192_SLAVE_ADDRESS) {
        pmu_found = true;
        Serial.println("AXP PMU found");
      }
    } else if (err == 4) {
      Serial.print("Unknow error at address 0x");
      if (addr < 16)
        Serial.print("0");
      Serial.println(addr, HEX);
    }
  }
  if (nDevices == 0)
    Serial.println("No I2C devices found\n");
  else
    Serial.println("done\n");
  return nDevices;
}

extern int initlevels[40];

extern xSemaphoreHandle globalLock;

#ifdef ESP_MEM_DEBUG
typedef void (*esp_alloc_failed_hook_t) (size_t size, uint32_t caps, const char * function_name);
extern esp_err_t heap_caps_register_failed_alloc_callback(esp_alloc_failed_hook_t callback);

void heap_caps_alloc_failed_hook(size_t requested_size, uint32_t caps, const char *function_name)
{
  printf("%s was called but failed to allocate %d bytes with 0x%X capabilities. \n", function_name, requested_size, caps);
}
#endif


void setup()
{
  char buf[12];
  // Open serial communications and wait for port to open:
  /* The default 256 byte TX buffer makes Serial.print block for ~22 ms at
     115200 baud once it fills. The web handlers run on the AsyncTCP task, so
     that stall drops concurrent requests. */
  Serial.setTxBufferSize(2048);
  Serial.begin(/*921600 */115200);
  for (int i = 0; i < 39; i++) {
    int v = gpio_get_level((gpio_num_t)i);
    Serial.printf("%d:%d ", i, v);
  }
  Serial.printf("Test%1$s%1$s\n", "hello");
#ifdef ESP_MEM_DEBUG
  esp_err_t error = heap_caps_register_failed_alloc_callback(heap_caps_alloc_failed_hook);
#endif
  axpSemaphore = xSemaphoreCreateBinary();
  xSemaphoreGive(axpSemaphore);

  for (int i = 0; i < 39; i++) {
    Serial.printf("%d:%d ", i, initlevels[i]);
  }
  Serial.println(" (before setup)");
  {
    /* Why did we start? The ROM line "rst:0x1 POWERON_RESET" cannot tell a
       real power loss from the EN pin (serial monitor, reset key). */
    static const char *const why[] = { "unknown", "power on / EN pin", "external pin", "software restart",
      "crash (panic)", "interrupt watchdog", "task watchdog", "other watchdog", "deep sleep",
      "brownout (supply too low)", "SDIO" };
    int r = (int)esp_reset_reason();
    Serial.printf("Reset reason: %d = %s\n", r, (r >= 0 && r <= 10) ? why[r] : "?");
  }
  sonde.defaultConfig();  // including autoconfiguration

  Serial.println("Initializing SPIFFS");
  // Initialize SPIFFS
  if (!SPIFFS.begin(true)) {
    Serial.println("An Error has occurred while mounting SPIFFS");
    return;
  }

  Serial.println("Reading initial configuration");
  sysLoadSetup();       // idle hooks, before anything else creates load
  setupConfigData();    // configuration must be read first due to OLED ports!!!

  // 20220927 - DL2MF - from DL9RDZ issue # 315
  WiFi.setHostname(sonde.config.mdnsname);

  // NOT TTGO v1 (fingerprint 64) or Heltec v1/v2 board (fingerprint 4)
  // and NOT TTGO Lora32 v2.1_1.6 (fingerprint 31/63)
  if ( ( (sonde.fingerprint & (64 + 31)) != 31) && ((sonde.fingerprint & 16) == 16) ) {
    // FOr T-Beam 1.0
    for (int i = 0; i < 10; i++) { // try multiple times
      Wire.begin(21, 22);
      // Make sure the whole thing powers up!?!?!?!?!?
      U8X8 *u8x8 = new U8X8_SSD1306_128X64_NONAME_HW_I2C(0, 22, 21);
      u8x8->initDisplay();
      delay(500);

      scanI2Cdevice();
      if (pmuDetect() == PMU_AXP2101) {
        /* T-Beam 1.2: the AXP202X library cannot drive it (its begin() fails
           on the chip ID and every read returns 0), and the AXP192 register
           map below does not apply. */
        pmuInitAXP2101(sonde.config.button2_axp);
      } else {
      if (!axp.begin(Wire, AXP192_SLAVE_ADDRESS)) {
        Serial.println("AXP192 Begin PASS");
      } else {
        Serial.println("AXP192 Begin FAIL");
      }
      axp.setPowerOutPut(AXP192_LDO2, AXP202_ON);
      if (sonde.config.type == TYPE_M5_CORE2) {
        // Display backlight on M5 Core2
        axp.setPowerOutPut(AXP192_DCDC3, AXP202_ON);
        axp.setDCDC3Voltage(3300);
        // SetBusPowerMode(0):
        // #define AXP192_GPIO0_CTL                        (0x90)
        // #define AXP192_GPIO0_VOL                        (0x91)
        // #define AXP202_LDO234_DC23_CTL                  (0x12)

        // The axp class lacks a functino to set GPIO0 VDO to 3.3V (as is done by original M5Stack software)
        // so do this manually (default value 2.8V did not have the expected effect :))
        // data = Read8bit(0x91);
        // write1Byte(0x91, (data & 0X0F) | 0XF0);
        uint8_t reg;
        Wire.beginTransmission((uint8_t)AXP192_SLAVE_ADDRESS);
        Wire.write(AXP192_GPIO0_VOL);
        Wire.endTransmission();
        Wire.requestFrom(AXP192_SLAVE_ADDRESS, 1);
        reg = Wire.read();
        reg = (reg & 0x0F) | 0xF0;
        Wire.beginTransmission((uint8_t)AXP192_SLAVE_ADDRESS);
        Wire.write(AXP192_GPIO0_VOL);
        Wire.write(reg);
        Wire.endTransmission();
        // data = Read8bit(0x90);
        // Write1Byte(0x90, (data & 0XF8) | 0X02)
        axp.setGPIOMode(AXP_GPIO_0, AXP_IO_LDO_MODE);  // disable AXP supply from VBUS
        pmu_irq = 2; // IRQ pin is not connected on Core2
        // data = Read8bit(0x12);         //read reg 0x12
        // Write1Byte(0x12, data | 0x40);    // enable 3,3V => 5V booster
        // this is done below anyway: axp.setPowerOutPut(AXP192_EXTEN, AXP202_ON);

        axp.adc1Enable(AXP202_ACIN_VOL_ADC1, 1);
        axp.adc1Enable(AXP202_ACIN_CUR_ADC1, 1);
      } else {
        // GPS on T-Beam, buzzer on M5 Core2
        axp.setPowerOutPut(AXP192_LDO3, AXP202_ON);
        axp.adc1Enable(AXP202_VBUS_VOL_ADC1, 1);
        axp.adc1Enable(AXP202_VBUS_CUR_ADC1, 1);
      }
      axp.setPowerOutPut(AXP192_DCDC2, AXP202_ON);
      axp.setPowerOutPut(AXP192_EXTEN, AXP202_ON);
      axp.setPowerOutPut(AXP192_DCDC1, AXP202_ON);
      axp.setDCDC1Voltage(3300);
      axp.adc1Enable(AXP202_BATT_CUR_ADC1, 1);
      if (sonde.config.button2_axp ) {
        if (pmu_irq != 2) {
          pinMode(PMU_IRQ, INPUT_PULLUP);
          attachInterrupt(PMU_IRQ, [] {
            pmu_irq = 1;
          }, FALLING);
        }
        //axp.enableIRQ(AXP202_VBUS_REMOVED_IRQ | AXP202_VBUS_CONNECT_IRQ | AXP202_BATT_REMOVED_IRQ | AXP202_BATT_CONNECT_IRQ, 1);
        axp.enableIRQ( AXP202_PEK_LONGPRESS_IRQ | AXP202_PEK_SHORTPRESS_IRQ, 1 );
        axp.clearIRQ();
      }
      }  /* AXP192 */
      int ndevices = scanI2Cdevice();
      if (sonde.fingerprint != 17 || ndevices > 0) break; // only retry for fingerprint 17 (startup problems of new t-beam with oled)
      delay(500);
    }
  }
  if (sonde.config.batt_adc >= 0) {
    pinMode(sonde.config.batt_adc, INPUT);
  }
  if (sonde.config.power_pout >= 0) { // for a heltec v2, pull GPIO21 low for display power
    pinMode(sonde.config.power_pout & 127, OUTPUT);
    digitalWrite(sonde.config.power_pout & 127, sonde.config.power_pout & 128 ? 1 : 0);
  }

  if (sonde.config.led_pout >= 0) {
    pinMode(sonde.config.led_pout, OUTPUT);
    flashLed(1000); // testing
  }

  button1.pin = sonde.config.button_pin;
  button2.pin = sonde.config.button2_pin;
  if (button1.pin != 0xff) {
    if ( (button1.pin & 0x80) == 0 && button1.pin < 34 ) {
      Serial.println("Button 1 configured as input with pullup");
      pinMode(button1.pin, INPUT_PULLUP);
    } else if ((button1.pin & 0x80) == 0)
      pinMode(button1.pin, INPUT);  // GPIO 34-39: input only, no pullup; touch pins (+128) need no pinMode
  }
  if (button2.pin != 0xff) {
    if ( (button2.pin & 0x80) == 0 && button2.pin < 34 ) {
      Serial.println("Button 2 configured as input with pullup");
      pinMode(button2.pin, INPUT_PULLUP);
    } else if ((button2.pin & 0x80) == 0)
      pinMode(button2.pin, INPUT);  // GPIO 34-39: input only, no pullup; touch pins (+128) need no pinMode
  }
  // Handle button press
  if ( (button1.pin & 0x80) == 0) {
    attachInterrupt( button1.pin, buttonISR, CHANGE);
    Serial.printf("button1.pin is %d, attaching interrupt\n", button1.pin);
  }
  // Handle button press
  if ( (button2.pin & 0x80) == 0) {
    attachInterrupt( button2.pin, button2ISR, CHANGE);
    Serial.printf("button2.pin is %d, attaching interrupt\n", button2.pin);
  }
  initTouch();

  disp.init();
  delay(100);
  Serial.println("Showing welcome display");
  /* Leave the logo up. Every path that wants the screen - the config dump
     below, enterMode() for the spectrum, the WiFi scan, the decoder - clears
     it first, so there is nothing to clear here, and clearing meant ten-odd
     seconds of black while WiFi came up. */
  disp.rdis->welcome();

  setupWifiList();
  Serial.printf("before disp.initFromFile... layouts is %p\n", disp.layouts);

  disp.initFromFile(sonde.config.screenfile);
  Serial.printf("disp.initFromFile... layouts is %p", disp.layouts);

  /* Which layout each entry of config.display actually selects. Entry 0 is the
     "scanner" screen the double keypress and the No-RX timeout return to, and
     it needs to be a layout whose timer= line has short RX/NORX timeouts;
     entry 1 is the receiver screen shown while a sonde is decoding. Getting
     these wrong looks like "it never goes back to scanning", so name them. */
  Serial.println();
  for (int i = 0; i < 30 && sonde.config.display[i] != -1; i++) {
    int l = sonde.config.display[i];
    const char *what = (i == 0) ? "scanner" : (i == 1) ? "receiver" : "alternate";
    if (l < 0 || l >= disp.nLayouts)
      Serial.printf("display[%d] (%s) = %d -- OUT OF RANGE, only %d layouts\n", i, what, l, disp.nLayouts);
    else
      Serial.printf("display[%d] (%s) = %d %s (timers rx=%d norx=%d ms)\n", i, what, l,
                    disp.layouts[l].label, disp.layouts[l].timeouts[1], disp.layouts[l].timeouts[2]);
  }


  // == show initial values from config.txt ========================= //
  if (sonde.config.debug == 1) {
    disp.rdis->setFont(FONT_SMALL);
    disp.rdis->drawString(0, 0, "Config:");

    delay(500);
    itoa(sonde.config.oled_sda, buf, 10);
    disp.rdis->drawString(0, 1, " SDA:");
    disp.rdis->drawString(6, 1, buf);

    delay(500);
    itoa(sonde.config.oled_scl, buf, 10);
    disp.rdis->drawString(0, 2, " SCL:");
    disp.rdis->drawString(6, 2, buf);

    delay(500);
    itoa(sonde.config.oled_rst, buf, 10);
    disp.rdis->drawString(0, 3, " RST:");
    disp.rdis->drawString(6, 3, buf);

    delay(1000);
    itoa(sonde.config.led_pout, buf, 10);
    disp.rdis->drawString(0, 4, " LED:");
    disp.rdis->drawString(6, 4, buf);

    delay(500);
    itoa(sonde.config.spectrum, buf, 10);
    disp.rdis->drawString(0, 5, " SPEC:");
    disp.rdis->drawString(6, 5, buf);

    delay(500);
    itoa(sonde.config.maxsonde, buf, 10);
    disp.rdis->drawString(0, 6, " MAX:");
    disp.rdis->drawString(6, 6, buf);

    delay(5000);
    sonde.clearDisplay();
  }
  // == show initial values from config.txt ========================= //

#if 1

  /* No SPI.begin() here. It used to run before sx1278.setup() with the default
     VSPI pins, and on the TTGO pinout the default SCK (GPIO18) is the SX1278
     NSS line - so the bus grabbed NSS, and tearing it down again left NSS as a
     floating input. sx1278.setup() opens the bus on the configured sx1278_*
     pins, which is correct for every board type including the M5 Core2. */
#if FEATURE_M5
  if (sonde.config.type == TYPE_M5_CORE) {
    /* Core Basic/Gray: the LoRa module's reset is wired to GPIO26 and the chip
       does not answer on SPI until it has been pulsed. */
    pinMode(26, OUTPUT);
    digitalWrite(26, 0); delay(5);
    digitalWrite(26, 1); delay(5);
  }
#endif
  sx1278.setup(globalLock);

  int i = 0;
  while (++i < 3) {
    delay(500);
    // == check the radio chip by setting default frequency =========== //
    /* REG_VERSION reads 0x12 on a healthy SX1276/78. 0x00 or 0xff means the
       chip is not answering at all - wrong SPI pins, or no power - and every
       symptom after this point (freq 0.00, gain -999, an all-zero spectrum)
       is just that one fact repeating. */
    uint8_t chipver = sx1278.readRegister(0x42);
    Serial.printf("SX1278 chip id (REG_VERSION) = 0x%02x %s\n", chipver,
                  chipver == 0x12 ? "(ok)" : "(NOT RESPONDING - check sx1278_* pins and power)");

    /* SPI self-test. The boot log shows a correct first read (0x12) followed by
       values that are wrong but plausible, identically on every boot. That is
       not signal noise - it is deterministic - so measure the two things that
       matter instead of guessing: are repeated reads stable, and do writes
       stick? REG_VERSION is read-only, REG_OP_MODE (0x01) is read/write. */
    if (i == 1) {
      Serial.print("SPI self-test, REG_VERSION x8:");
      for (int k = 0; k < 8; k++) Serial.printf(" %02x", sx1278.readRegister(0x42));
      Serial.println(sx1278.readRegister(0x42) == 0x12 ? "   <- stable reads" : "   <- READS UNSTABLE");

      Serial.println("SPI self-test, REG_OP_MODE write/read-back:");
      const uint8_t probe[] = { 0x00, 0x01, 0x09, 0x0b, 0x01 };
      for (unsigned k = 0; k < sizeof(probe); k++) {
        sx1278.writeRegister(0x01, probe[k]);
        delay(10);
        uint8_t rb = sx1278.readRegister(0x01);
        Serial.printf("   wrote 0x%02x -> read 0x%02x %s\n", probe[k], rb,
                      rb == probe[k] ? "ok" : "MISMATCH");
      }
    }
    sx1278.ON();
    if (sx1278.setFrequency(402700000) == 0) {
      Serial.println(F("Setting freq: SUCCESS "));
    } else {
      Serial.println(F("Setting freq: ERROR "));
    }
    float f = sx1278.getFrequency();
    Serial.print("Set frequency to: ");
    Serial.println(f);
    // == check the radio chip by setting default frequency =========== //
  }
#endif

  //sx1278.setLNAGain(-48);
  if (sonde.config.rxgain == 0) {
    //sx1278.setLNAGain(0);
	  sx1278.writeRegister(0X0C, 0b00100011);	 // high LNA gain for best sensivity
  } else {
    // 20221006 - DL2MF - gain enabled with value == 1 ... 6 !!
    Serial.print("Config setting RX LNA Gain is (0/auto  1...6/max...low): ");
    Serial.println(sonde.config.rxgain);
    sx1278.setLNAGain(sonde.config.rxgain);
  }

  int gain = sx1278.getLNAGain();
  Serial.print("RX LNA Gain is ");
  Serial.println(gain);

  // Print a success message
  Serial.println(F("SX1278 configuration finished"));

  Serial.println("Setup finished");
  /* last, because the serial transport takes the USB port away from the log */
  /* BLE is not started here. It needs about 47 kB of heap that WiFi, the async
     web server and MQTT are using, so mysondyBleTakeover() in loop() shuts them
     down first - after mysondy.bledelay seconds, which leaves a window to reach
     the WebUI and change the setting back. */
  mysondyBleReleaseUnusedMemory();
  mysondySetup();
  Serial.println();
  // int returnValue = pthread_create(&wifithread, NULL, wifiloop, (void *)0);

  //  if (returnValue) {
  //     Serial.println("An error has occurred");
  //  }
  //   xTaskCreate(mainloop, "MainServer", 10240, NULL, 10, NULL);


  // == setup default channel list if qrg.txt read fails =========== //
  sonde.clearSonde();
  setupChannelList();
  sondeStoreLoad();
  /// not here, done by sonde.setup(): rs41.setup();
  // == setup default channel list if qrg.txt read fails =========== //
  /* Armed here, before the rx task starts, so that task can subscribe
     itself; the rest of setup() is only a few seconds. */
  watchdogSetup();
#ifndef DISABLE_SX1278
  xTaskCreate( sx1278Task, "sx1278Task",
               10000, /* stack size */
               NULL, /* paramter */
               1, /* priority */
               NULL);  /* task handle*/
#endif
  sonde.setup();
  initGPS();

  WiFi.onEvent(WiFiEvent);

  /* Last thing in setup(), and deliberately before loopWifiBackground() can
     bring the WiFi driver up: BLE needs one large contiguous block and only
     gets it while the heap is still whole. */
  mysondyBleBootDirect();

  getKeyPress();    // clear key buffer
}

void enterMode(int mode) {
  Serial.printf("enterMode(%d)\n", mode);
  // Backround RX task should only be active in mode ST_DECODER for now
  // (future changes might use RX background task for spectrum display as well)
  if (mode != ST_DECODER) {
    rxtask.activate = mode;
    while (rxtask.activate == mode) {
      delay(10);  // until cleared by RXtask -- rx task is deactivated
    }
  }
  mainState = (MainState)mode;
  if (mainState == ST_SPECTRUM) {
    Serial.println("Entering ST_SPECTRUM mode");
    sonde.clearDisplay();
    disp.rdis->setFont(FONT_SMALL);
    specTimer = millis();
    //scanner.init();
  } else if (mainState == ST_WIFISCAN) {
    sonde.clearDisplay();
  }
  if (mode == ST_DECODER) {
    // trigger activation of background task
    // currentSonde should be set before enterMode()
    rxtask.activate = ACT_SONDE(sonde.currentSonde);
    //
    Serial.println("clearing and updating display");
    sonde.clearDisplay();
    sonde.updateDisplay();
  }
  printf("enterMode ok\n");
}

/* Park the rx task between two receive() calls, so the main loop can change
   the channel list without a decoder writing into an entry that is being
   freed or cleared. Returns whether it was decoding (then call rxResume()).
   A request can be lost if the rx task overwrites rxtask.activate at the
   same moment, so it is re-issued until the task reports another state. */
static bool rxPause() {
  if (rxtask.mainState != ST_DECODER) return false;
  while (rxtask.mainState == ST_DECODER || rxtask.activate != -1) {
    if (rxtask.activate == -1 && rxtask.mainState == ST_DECODER)
      rxtask.activate = ST_WIFISCAN;   /* any state but ST_DECODER parks it */
    delay(10);
  }
  return true;
}

static void rxResume() {
  rxtask.activate = ACT_SONDE(sonde.currentSonde);
}

void applyChannelListReload() {
  if (!channelListReloadPending) return;
  channelListReloadPending = false;
  bool wasDecoding = rxPause();
  setupChannelList();
  if (wasDecoding) rxResume();
}

static char text[40];
static const char *action2text(uint8_t action) {
  if (action == ACT_DISPLAY_DEFAULT) return "Default Display";
  if (action == ACT_DISPLAY_SPECTRUM) return "Spectrum Display";
  if (action == ACT_DISPLAY_WIFI) return "Wifi Scan Display";
  if (action == ACT_NEXTSONDE) return "Go to next sonde";
  if (action == ACT_PREVSONDE) return "presonde (not implemented)";
  if (action == ACT_NONE) return "none";
  if (action >= 128) {
    snprintf(text, 40, "Sonde=%d", action & 127);
  } else {
    snprintf(text, 40, "Display=%d", action);
  }
  return text;
}

#define RDZ_DATA_LEN 128

void parseGpsJson(char *data) {
  char *key = NULL;
  char *value = NULL;
  // very simple json parser: look for ", then key, then ", then :, then number, then , or } or \0
  for (int i = 0; i < RDZ_DATA_LEN; i++) {
    if (key == NULL) {
      if (data[i] != '"') continue;
      key = data + i + 1;
      i += 2;
      continue;
    }
    if (value == NULL) {
      if (data[i] != ':') continue;
      value = data + i + 1;
      i += 2;
      continue;
    }
    if (data[i] == ',' || data[i] == '}' || data[i] == 0) {
      // get value
      double val = strtod(value, NULL);
      // get data
      if (strncmp(key, "lat", 3) == 0) {
        gpsPos.lat = val;
      }
      else if (strncmp(key, "lon", 3) == 0) {
        gpsPos.lon = val;
      }
      else if (strncmp(key, "alt", 3) == 0) {
        gpsPos.alt = (int)val;
      }
      else if (strncmp(key, "course", 6) == 0) {
        gpsPos.course = (int)val;
      }
      gpsPos.valid = true;

      // next item:
      if (data[i] != ',') break;
      key = NULL;
      value = NULL;
    }
  }
  if (gpsPos.lat == 0 && gpsPos.lon == 0) gpsPos.valid = false;
  Serial.printf("Parse result: lat=%f, lon=%f, alt=%d, valid=%d\n", gpsPos.lat, gpsPos.lon, gpsPos.alt, gpsPos.valid);
}

static char rdzData[RDZ_DATA_LEN];
static int rdzDataPos = 0;

void loopDecoder() {
  // sonde knows the current type and frequency, and delegates to the right decoder
  uint16_t res = sonde.waitRXcomplete();
  int action;
  //Serial.printf("waitRX result is %x\n", (int)res);
  action = (int)(res >> 8);
  // TODO: update displayed sonde?

#if 0
  static int i = 0;
  if (i++ > 20) {
    i = 0;
    rtc_wdt_protect_off();
    rtc_wdt_disable();
    // Requires serial speed 921600, otherweise interrupt wdt will occur
    heap_caps_dump(MALLOC_CAP_8BIT);
  }
#endif

  if (action != ACT_NONE) {
    int newact = sonde.updateState(action);
    Serial.printf("MAIN: loopDecoder: action %02x (%s) => %d  [current: main=%d, rxtask=%d]\n", action, action2text(action), newact, sonde.currentSonde, rxtask.currentSonde);
    action = newact;
    if (action != 255) {
      if (action == ACT_DISPLAY_SPECTRUM) {
        enterMode(ST_SPECTRUM);
        return;
      }
      else if (action == ACT_DISPLAY_WIFI) {
        enterMode(ST_WIFISCAN);
        return;
      }
    }
  }

  if (rdzserver.hasClient()) {
    Serial.println("TCP JSON socket: new connection");
    rdzclient.stop();
    rdzclient = rdzserver.available();
  }
  if (rdzclient.available()) {
    Serial.print("RDZ JSON socket: received ");
    while (rdzclient.available()) {
      char c = (char)rdzclient.read();
      Serial.print(c);
      /* Leave room for c and the terminator: at rdzDataPos == RDZ_DATA_LEN
         this used to write rdzData[128], one past the end, and the buffer
         was never terminated for parseGpsJson()'s strtod(). */
      if (c == '\n' || c == '}' || rdzDataPos >= RDZ_DATA_LEN - 2) {
        // parse GPS position from phone
        rdzData[rdzDataPos++] = c;
        rdzData[rdzDataPos] = 0;
        if (rdzDataPos > 3) parseGpsJson(rdzData);
        rdzDataPos = 0;
      }
      else {
        rdzData[rdzDataPos++] = c;
      }
    }
    Serial.println("");
  }


#if FEATURE_API
  sondeapi_reply_handler(&apiclient);
#endif

#if FEATURE_SONDEHUB
  sondehub_reply_handler(&shclient);
#endif

  // network active => forward the decoded frame
  SondeInfo *s = &sonde.sondeList[rxtask.receiveSonde];
  if ((res & 0xff) == 0) {
    totalFrames++;
    {
      time_t now;
      time(&now);
      struct tm t;
      gmtime_r(&now, &t);
      if (t.tm_year > (2016 - 1900)) {          /* clock set */
        if (t.tm_yday != framesTodayYday) { framesTodayYday = t.tm_yday; framesToday = 0; }
        framesToday++;
      }
    }
    s->rxCount++;
    /* Keep the last known position of this sonde across a reboot. RAM only
       here; sondeStoreFlush() writes at most once every few minutes. */
    if (s->d.validID && VALIDPOS(s->d.validPos))
      sondeStoreUpdate(s->d.ser, sondeTypeName(sonde.realType(s)),
                       s->d.lat, s->d.lon,
                       VALIDALT(s->d.validPos) ? s->d.alt : 0,
                       s->freq, s->d.time,
                       VALIDVS(s->d.validPos) ? s->d.vs : 0,
                       VALIDHS(s->d.validPos) ? s->d.hs : 0);
  }
  if ((res & 0xff) == 0 && connected) {
#if FEATURE_SONDEHUB
    if (sonde.config.sondehub.active) {
      sondehub_send_data(&shclient, s, &sonde.config.sondehub);
    }
#endif

#if FEATURE_API
    if (sonde.config.sondeapi.active) {
      sondeapi_send_data(&apiclient, s, &sonde.config.sondeapi);
    }
#endif

#if FEATURE_MQTT
    // send to MQTT if enabledson
    if (connected && mqttEnabled) {
      Serial.println("Sending sonde info via MQTT");
      mqttclient.publishPacket(s);
#if FEATURE_AWTRIX
    delay(100); 	
    int data_now = millis();
    if (mqttEnabled && (lastMqttAwtrix == 0 || (lastMqttAwtrix + 30000 < data_now) || (lastMqttAwtrix > data_now))) {
      if (s->d.alt < sonde.config.iot.info_alt) {
        Serial.println("Sending AWTRIX info via MQTT to pixelclock");
        mqttclient.publishAwtrix(s, sonde.config.mqtt.username, sonde.config.iot.prefix);
        lastMqttAwtrix = data_now;
      }
     }
#endif      
    }
#endif
  } else {
    /* was #if FEATURE_SONDEAPI, a macro nothing defines - features.h calls it
       FEATURE_API - so the OpenWX uploader's flush-on-idle path never ran and
       a part-filled batch sat open until the next frame. */
#if FEATURE_API
    if (sonde.config.sondeapi.active)
      sondeapi_finish_data(&apiclient, s, &sonde.config.sondeapi);
#endif
#if FEATURE_SONDEHUB
    sondehub_finish_data(&shclient, s, &sonde.config.sondehub);
#endif
  }
  // always send data, even if not valid....
  if (rdzclient.connected()) {
    Serial.println("Sending position via TCP as rdzJSON");
    char raw[1024];
    char gps[128];
    const char *typestr = s->d.typestr;
    if (*typestr == 0) typestr = sondeTypeName(sonde.realType(s));
    // TODO: only if GPS is valid...
    if (gpsPos.valid) {
      snprintf(gps, 128, ", \"gpslat\": %f,"
               "\"gpslon\": %f,"
               "\"gpsalt\": %d,"
               "\"gpsacc\": %d,"
               "\"gpsdir\": %d",
               gpsPos.lat, gpsPos.lon, gpsPos.alt, gpsPos.accuracy, gpsPos.course);
    } else {
      *gps = 0;
    }
    //maintain backwards compatibility
    float lat = isnan(s->d.lat) ? 0 : s->d.lat;
    float lon = isnan(s->d.lon) ? 0 : s->d.lon;
    float alt = isnan(s->d.alt) ? -1 : s->d.alt;
    float vs = isnan(s->d.vs) ? 0 : s->d.vs;
    float hs = isnan(s->d.hs) ? 0 : s->d.hs;
    float dir = isnan(s->d.dir) ? 0 : s->d.dir;

    //
    int len = snprintf(raw, 1024, "{"
                       "\"res\": %d,"
                       "\"type\": \"%s\","
                       "\"active\": %d,"
                       "\"freq\": %.2f,"
                       "\"id\": \"%s\","
                       "\"ser\": \"%s\","
                       "\"validId\": %d,"
                       "\"launchsite\": \"%s\","
                       "\"lat\": %.5f,"
                       "\"lon\": %.5f,"
                       "\"alt\": %.1f,"
                       "\"vs\": %.1f,"
                       "\"hs\": %.1f,"
                       "\"dir\": %.1f,"
                       "\"sats\": %d,"
                       "\"validPos\": %d,"
                       "\"time\": %d,"
                       "\"ms\": %d,"            /* milliseconds of time; time stays whole seconds */
                       "\"frame\": %d,"
                       "\"validTime\": %d,"
                       "\"rssi\": %d,"
                       "\"afc\": %d,"
                       "\"launchKT\": %d,"
                       "\"burstKT\": %d,"
                       "\"countKT\": %d,"
                       "\"crefKT\": %d"
                       "%s"
                       "}\n",
                       res & 0xff,
                       typestr,
                       (int)s->active,
                       s->freq,
                       s->d.id,
                       s->d.ser,
                       (int)s->d.validID,
                       s->launchsite,
                       lat,
                       lon,
                       alt,
                       vs,
                       hs,
                       dir,
                       s->d.sats,
                       s->d.validPos,
                       s->d.time,
                       (int)s->d.ms,
                       s->d.frame,
                       (int)s->d.validTime,
                       s->rssi,
                       s->afc,
                       s->d.launchKT,
                       s->d.burstKT,
                       s->d.countKT,
                       s->d.crefKT,
                       gps
                      );
    //Serial.println("Writing rdzclient...");
    if (len > 1024) len = 1024;
    int wlen = rdzclient.write(raw, len);
    if (wlen != len) {
      Serial.println("Writing rdzClient not OK, closing connection");
      rdzclient.stop();
    }
    //Serial.println("Writing rdzclient OK");
  }
  Serial.print("MAIN: updateDisplay started\n");
  if (forceReloadScreenConfig) {
    disp.initFromFile(sonde.config.screenfile);
    sonde.clearDisplay();
    forceReloadScreenConfig = false;
  }
  int t = millis();
  sonde.updateDisplay();
  Serial.printf("MAIN: updateDisplay done (after %d ms)\n", (int)(millis() - t));
}

void setCurrentDisplay(int value) {
  Serial.printf("setCurrentDisplay: setting index %d, entry %d\b", value, sonde.config.display[value]);
  currentDisplay = sonde.config.display[value];
}

void loopSpectrum() {
  /* getDispSize() returns (height, width, lineskip, colskip) - the last two
     were swapped here, the same mistake WifiMgr.cpp had. Harmless on the OLED
     where both are 1, wrong on the TFT where they are 18 and 13. */
  uint8_t dispw, disph, dispxs, dispys;
  disp.rdis->getDispSize(&disph, &dispw, &dispys, &dispxs);

  switch (getKeyPress()) {
    case KP_SHORT: /* move selection of peak, TODO */
      sonde.nextConfig(); // TODO: Should be set specific frequency
      enterMode(ST_DECODER);
      return;
    case KP_MID: /* restart, TODO */ break;
    case KP_LONG:
      Serial.println("loopSpectrum: KP_LONG");
      enterMode(ST_WIFISCAN);
      return;
    case KP_DOUBLE:
      setCurrentDisplay(0);
      enterMode(ST_DECODER);
      return;
    default: break;
  }

  /* Work out the countdown before plotting, so plotResult() can draw it
     after the tiles - on the TFT anything drawn before them is painted over. */
  int remaining = sonde.config.spectrum > 0
                  ? sonde.config.spectrum - (int)((millis() - specTimer) / 1000)
                  : -1;
  scanner.setCountdown(remaining);
  scanner.scan();
  scanner.plotResult();

  /*
    if(globalClient != NULL && globalClient->status() == WS_CONNECTED){
        String randomNumber = String(random(0,20));
        globalClient->text(randomNumber);
     }
  */

  if (sonde.config.spectrum > 0 && remaining <= 0) {
    setCurrentDisplay(0);
    enterMode(ST_DECODER);
  }

}

void startSpectrumDisplay() {
  sonde.clearDisplay();
  disp.rdis->setFont(FONT_SMALL);
  disp.rdis->drawString(0, 0, "Spectrum Scan...");
  delay(500);
  enterMode(ST_SPECTRUM);
}


void loopTouchCalib() {
  uint8_t dispw, disph, dispxs, dispys;
  disp.rdis->clear();
  disp.rdis->getDispSize(&disph, &dispw, &dispxs, &dispys);
  char num[10];

  while (1) {
    int t1 = touchRead(button1.pin & 0x7f);
    int t2 = touchRead(button2.pin & 0x7f);
    disp.rdis->setFont(FONT_LARGE);
    disp.rdis->drawString(0, 0, "Touch calib.");
    disp.rdis->drawString(0, 3 * dispys, "Touch1: ");
    snprintf(num, 10, "%d  ", t1);
    disp.rdis->drawString(8 * dispxs, 3 * dispys, num);
    disp.rdis->drawString(0, 6 * dispys, "Touch2: ");
    snprintf(num, 10, "%d  ", t2);
    disp.rdis->drawString(8 * dispxs, 6 * dispys, num);
    delay(300);
  }
}






void loop() {
  watchdogTick();
  Serial.printf("\nMAIN: Running loop in state %d [currentDisp:%d, lastDisp:%d]. free heap: %d (largest %u, min %u), unused stack: %d\n",
                mainState, currentDisplay, lastDisplay, ESP.getFreeHeap(),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned)ESP.getMinFreeHeap(),
                uxTaskGetStackHighWaterMark(0));
  /* One spectrum sweep asked for by /api/spectrum?scan=1. It needs the radio
     for about a second, so it runs here rather than in the web callback, and
     only when the decoder (not the OTA or wifi mode) owns the receiver. */
  if (apiSpectrumRequest && mainState == ST_DECODER) {
    Serial.println("API: running one spectrum sweep");
    scanner.scan();
    apiSpectrumRequest = 0;
    enterMode(ST_DECODER);   /* re-tune for the current channel */
  }

  /* reboot requested by the control page, once the reply has gone out */
  if (pendingReboot && (long)(millis() - pendingReboot) >= 0) {
    Serial.println("Reboot requested via web interface");
    Serial.flush();
    ESP.restart();
  }
  mysondyLoop();
  mysondyBleTakeover();
  mysondyBleLoop();

  switch (mainState) {
    case ST_DECODER:
#ifndef DISABLE_MAINRX
      loopDecoder();
#else
      delay(1000);
#endif
      break;
    case ST_SPECTRUM: loopSpectrum(); break;
    case ST_WIFISCAN: loopWifiScan(); break;
    case ST_TOUCHCALIB: loopTouchCalib(); break;
  }
#if 0
  int rssi = sx1278.getRSSI();
  Serial.print("  RSSI: ");
  Serial.print(rssi);

  int gain = sx1278.getLNAGain();
  Serial.print(" LNA Gain: "),
               Serial.println(gain);
#endif
  /* Apply a pending manual tune (map dialog or MySondy app command) here, on
     the main loop task, where touching the rx task's state is safe. */
  rxTuneApply();
  applyChannelListReload();
  sysLoadTick();
  sampleBattery();
  sondeStoreTick();
  sondeStoreFlush();
  loopWifiBackground();
  if (currentDisplay != lastDisplay && (mainState == ST_DECODER)) {
    disp.setLayout(currentDisplay);
    sonde.clearDisplay();
    sonde.updateDisplay();
    lastDisplay = currentDisplay;
  }

#if FEATURE_MQTT
  int now = millis();
  if (mqttEnabled && (lastMqttStatus == 0 || (lastMqttStatus + 60000 < now) || (lastMqttStatus > now))) {
    mqttclient.publishStatus();
    lastMqttStatus = now;
  }
#endif

}



