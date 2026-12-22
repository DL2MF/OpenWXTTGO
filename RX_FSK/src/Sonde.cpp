#include <U8x8lib.h>
#include <U8g2lib.h>

#include "Sonde.h"
#include "MySondy.h"
#include "Tune.h"
#include "RS41.h"
#include "RS92.h"
#include "DFM.h"
#include "M10M20.h"
#include "MP3H.h"
#include "IMET4.h"
#include "SX1278FSK.h"
#include "Display.h"
#include <Wire.h>

uint8_t debug = 255-8-16;

RXTask rxtask = { -1, -1, -1, 0xFFFF, 0 };

const char *evstring[]={"NONE", "KEY1S", "KEY1D", "KEY1M", "KEY1L", "KEY2S", "KEY2D", "KEY2M", "KEY2L",
                               "VIEWTO", "RXTO", "NORXTO", "(max)"};

const char *RXstr[]={"RX_OK", "RX_TIMEOUT", "RX_ERROR", "RX_UNKNOWN"};

// Dependency to enum SondeType
/* Bounds-checked name lookup. sondeTypeStr[] and friends are indexed by a
   SondeType that comes from qrg.txt, the import API or a decoder, and a bad
   index yields a garbage char* that only faults later inside printf. */
const char *sondeTypeName(int t) {
	if(t < 0 || t >= NSondeTypes) return "????";
	return sondeTypeStr[t];
}
const char *sondeTypeStr[NSondeTypes] = { "*API", "DFM ", "RS41", "RS92", "Mxx ", "M10 ", "M20 ", "MP3H", "iMet" };
const char *sondeTypeLongStr[NSondeTypes] = { "API-Import", "DFM (all)", "RS41", "RS92", "M10/M20", "M10 ", "M20 ", "MP3-H1", "iMet-4" };
const char sondeTypeChar[NSondeTypes] = { 'A', 'D', '4', 'R', 'M', 'M', '2', '3', 'I' };
const char *manufacturer_string[]={"OpenWX", "Graw", "Vaisala", "Vaisala", "Meteomodem", "Meteomodem", "Meteomodem", "Meteo-Radiy", "Intermet Systems"};
// The tiny newlib printf on the ESP32 does not support %n$ positional
// parameters, so only URLs with the arguments in order are supported.
//const char *DEFEPH="gssc.esa.int/gnss/data/daily/%1$04d/brdc/brdc%2$03d0.%3$02dn.gz";
const char *DEFEPH="gssc.esa.int/cddis/gnss/data/daily/%04d/brdc/brdc%03d0.%02dn.gz";

int fingerprintValue[]={ 17, 31, 64, 4, 55, 48, 23, 128+23, 119, 128+119, -1 };
const char *fingerprintText[]={
  "TTGO T-Beam (new version 1.0),  I2C not working after powerup, assuming 0.9\" OLED@21,22",
  "TTGO LORA32 v2.1_1.6 (0.9\" OLED@21,22)",
  "TTGO LORA v1.0 (0.9\" OLED@4,15)",
  "Heltec v1/v2 (0.9\"OLED@4,15)",
  "TTGO T-Beam (V0.7), 0.9\" OLED@21,22",
  "TTGO T-Beam (V0.7), SPI TFT@4,21,22",
  "TTGO T-Beam (V1.0), 0.9\" OLED@21,22",
  "TTGO T-Beam (V1.0), SPI TFT@4,13,14",
  "TTGO T-Beam (V1.1), 0.9\" OLED@21,22",
  "TTGO T-Beam (V1.1), SPI TFT@4,13,14",
};

/* global variables from RX_FSK.ino */
int getKeyPressEvent(); 
int handlePMUirq();
extern uint8_t pmu_irq;
extern SX1278FSK sx1278;

/* Task model:
 * There is a background task for all SX1278 interaction.
 *  - On startup and on each mode/frequency change (requested by setting requestNextSonde
 *    to an sonde index >=0) it calls Sonde::setup(), which will call the new decoder's
 *    setup function.  Setup will update the value currentSonde.
 *  - Periodically it calls Sonde::receive(), which calls the current decoder's receive()
 *    function. It should return control to the SX1278 main loop at least once per second.
 *    It will also set the internal variable receiveResult.  The decoder's receive function
 *    must make sure that there are no FIFO overflows in the SX1278.
 *  - the Arduino main loop will call the waitRXcomplete function, which should return as
 *    soon as there is some new data to display, or no later than after 1s, returning the
 *    value of receiveResult (or timeout, if receiveResult was not set within 1s). It
 *    should also return immediately if there is some keyboard input.
 */   
int initlevels[40];

Sonde::Sonde() {
	for (int i = 0; i < 39; i++) {
		initlevels[i] = gpio_get_level((gpio_num_t)i);
  	}
}

#if FEATURE_M5
/* Pin sets for the two supported M5Stack boards. Kept as functions so both
   the GPIO autodetection below and the manual "board" override in
   checkConfig() apply exactly the same values. */
void Sonde::applyM5Core2Config() {
	config.type = TYPE_M5_CORE2;
	config.button_pin = 255;
	config.button2_pin = 255;
	config.button2_axp = 1;
	config.disptype = 4;  // ILI9342
	config.oled_sda = 23;
	config.oled_scl = 18;
	config.oled_rst = -1;
	config.tft_rs = 15;
	config.tft_cs = 5;
	config.power_pout = -1;   // backlight comes from the AXP192, not a GPIO
	config.screenfile = 4;
	config.gps_rxd = 13;
	config.gps_txd = -1;  // 14
	config.sx1278_ss = 33;
	config.sx1278_miso = 38;
	config.sx1278_mosi = 23;
	config.sx1278_sck = 18;
}

/* M5Stack Core Basic / Core Gray. No PMU (an IP5306 sits at 0x75 and needs no
   driver), so the TFT backlight is a plain GPIO32 that must be driven high,
   and the SX1278 reset line is GPIO26 (pulsed in setup()). */
void Sonde::applyM5CoreGrayConfig() {
	config.type = TYPE_M5_CORE;
	config.button_pin = 39;
	config.button2_pin = 38;
	config.button2_axp = 0;
	config.disptype = 4;  // ILI9342
	config.oled_sda = 23;
	config.oled_scl = 18;
	config.oled_rst = 33;
	config.tft_rs = 27;
	config.tft_cs = 14;
	config.power_pout = 32 + 128;   // GPIO32 = TFT backlight, active high
	config.screenfile = 4;
	config.gps_rxd = 16;
	config.gps_txd = -1;  // 17
	config.sx1278_ss = 5;
	config.sx1278_miso = 19;
	config.sx1278_mosi = 23;
	config.sx1278_sck = 18;
}
#endif

const char *boardName(int board) {
	switch(board) {
	case BOARD_M5_CORE2:     return "M5Stack Core2";
	case BOARD_M5_CORE_GRAY: return "M5Stack Core Basic/Gray";
	case BOARD_TTGO_V1:      return "TTGO LoRa32 v1 / Heltec (OLED 4,15)";
	case BOARD_TTGO_V21:     return "TTGO LoRa32 v2.1 (OLED 21,22)";
	case BOARD_TBEAM_10_OLED: return "T-Beam v1.0/v1.1 (OLED 21,22)";
	case BOARD_TBEAM_10_TFT:  return "T-Beam v1.0/v1.1 (SPI TFT 4,13,14)";
	case BOARD_TBEAM_07_OLED: return "T-Beam v0.7 (OLED 21,22)";
	case BOARD_TBEAM_07_TFT:  return "T-Beam v0.7 (SPI TFT 4,21,22)";
	default: return "autodetect";
	}
}

/* ---------------------------------------------------------------- boards

   Autodetection reads seven GPIO levels at boot and turns them into a
   fingerprint. GPIO12 is one of them, and it is the ESP32's MTDI strapping
   pin: its level at reset is marginal by nature. A T-Beam that had been
   running for hours came back with fingerprint 55 instead of 151 - one bit,
   GPIO12, and nothing else - and that is enough to move the board from
   "T-Beam v1.0 with an SPI TFT on 4/13/14" to "T-Beam v0.7 with an OLED on
   21/22". The panel is then never driven (backlight on, no data: a white
   screen) while everything else - scan, decode, WebUI, MQTT - carries on, and
   GPIO13, the TFT's clock, gets touch-read as button 2 and reads as held down
   for ever.

   So the pin sets live in one place and the Board setting can pin any of
   them, not just the M5 boards. */
void Sonde::applyBoard(int board) {
	switch(board) {
#if FEATURE_M5
	case BOARD_M5_CORE2:      applyM5Core2Config();    return;
	case BOARD_M5_CORE_GRAY:  applyM5CoreGrayConfig(); return;
#endif
	case BOARD_TTGO_V1:            /* TTGO LoRa32 v1 / Heltec v1/v2 */
		config.type = TYPE_TTGO;
		config.disptype = 0;
		config.oled_sda = 4; config.oled_scl = 15; config.oled_rst = 16;
		config.button_pin = 0;
		config.button2_pin = 13 + 128;   /* GPIO13, touch T4 */
		config.power_pout = 21;          /* Heltec v2 display power */
		config.led_pout = 2;
		return;
	case BOARD_TTGO_V21:           /* TTGO LoRa32 v2.1_1.6 */
		config.type = TYPE_TTGO;
		config.disptype = 0;
		config.oled_sda = 21; config.oled_scl = 22; config.oled_rst = 16;
		config.button_pin = 2 + 128;
		config.button2_pin = 14 + 128;
		config.led_pout = 25;
		config.batt_adc = 35;
		return;
	case BOARD_TBEAM_10_OLED:
	case BOARD_TBEAM_10_TFT:
		config.type = TYPE_TTGO;
		config.button_pin = 38;
		config.button2_pin = 15 + 128;
		config.button2_axp = 1;
		config.gps_rxd = 34;
		config.gps_txd = 12;
		if(board == BOARD_TBEAM_10_OLED) {
			config.disptype = 0;
			config.oled_sda = 21; config.oled_scl = 22; config.oled_rst = 16;
		} else {
			/* CS=0, RST=14, RS=2, SDA=4, CLK=13 */
			config.disptype = 1;
			config.oled_sda = 4; config.oled_scl = 13; config.oled_rst = 14;
			config.tft_rs = 2; config.tft_cs = 0;
			config.spectrum = -1;
			config.screenfile = 2;
		}
		return;
	case BOARD_TBEAM_07_OLED:
	case BOARD_TBEAM_07_TFT:
		config.type = TYPE_TTGO;
		config.button_pin = 39;
		config.button2_pin = 13 + 128;
		config.gps_rxd = 12;
		if(board == BOARD_TBEAM_07_OLED) {
			config.disptype = 0;
			config.oled_sda = 21; config.oled_scl = 22; config.oled_rst = 16;
		} else {
			config.disptype = 1;
			config.oled_sda = 4; config.oled_scl = 21; config.oled_rst = 22;
			config.tft_rs = 2; config.tft_cs = 0;
			config.spectrum = -1;
			config.screenfile = 2;
		}
		return;
	default:
		return;                 /* 0 = autodetect, nothing to force */
	}
}

/* ---------------------------------------------------------------- display

   First-start display detection, as rdzTTGO does it, but checked on the bus
   rather than guessed from GPIO levels alone. The fingerprint gives the first
   guess; then each I2C OLED pin set is probed for an SSD1306/SH1106 at 0x3C
   or 0x3D:
     21/22          TTGO LoRa32 v2.x / LILYGO T3 v1.6.x, T-Beam OLED
     4/15, RST 16   TTGO LoRa32 v1 / T-Board v1.0 / Heltec v1/v2
   The old 0.96" boards only answer once their reset line (GPIO16) is high,
   and the Heltec v2 only once Vext (GPIO21, active low) is on, so both are
   set before the probe.

   ESP32-PICO-D4/V3 (LILYGO T3 v1.6.x): GPIO16 and GPIO17 belong to the
   embedded flash. Using GPIO16 as the OLED reset takes the flash away from
   the CPU, so on a PICO the reset pin is never 16 or 17. */
static bool isPicoChip() {
	return strstr(ESP.getChipModel(), "PICO") != NULL;
}

static bool flashPin(int pin) {
	return (pin == 16 || pin == 17) && isPicoChip();
}

/* One I2C probe, tried twice (the first transfer after power-up is
   sometimes lost). Leaves Wire started on sda/scl. */
static bool i2cPresent(int sda, int scl, uint8_t addr) {
	Wire.end();
	Wire.begin(sda, scl);
	for(int i = 0; i < 2; i++) {
		Wire.beginTransmission(addr);
		if(Wire.endTransmission() == 0) return true;
		delay(50);
	}
	return false;
}

/* SSD1306 and SH1106 share 0x3C/0x3D. The status byte read after a command
   control byte tells them apart: SH1106 reads 0x08, SSD1306 0x03/0x06/0x07/
   0x43. Anything unclear stays SSD1306, which most boards carry. */
static bool looksLikeSH1106(uint8_t addr) {
	Wire.beginTransmission(addr);
	Wire.write(0x00);
	if(Wire.endTransmission() != 0) return false;
	if(Wire.requestFrom(addr, (uint8_t)1) != 1) return false;
	uint8_t st = Wire.read();
	Serial.printf("OLED status byte 0x%02x\n", st);
	return st == 0x08;
}

/* Probe one pin set; returns the OLED address or 0. */
static uint8_t probeOledAt(int sda, int scl, int rst) {
	if(rst >= 0 && !flashPin(rst)) {
		pinMode(rst, OUTPUT);
		digitalWrite(rst, LOW);  delay(10);
		digitalWrite(rst, HIGH); delay(50);
	}
	if(i2cPresent(sda, scl, 0x3C)) return 0x3C;
	if(i2cPresent(sda, scl, 0x3D)) return 0x3D;
	return 0;
}

void Sonde::probeDisplay() {
	struct { int sda, scl, rst, board; } sets[] = {
		{ 21, 22, 16, BOARD_TTGO_V21 },
		{ 4, 15, 16, BOARD_TTGO_V1 },
	};
	const int n = sizeof(sets)/sizeof(sets[0]);
	/* Try the fingerprint's guess first, then the others. */
	int order[n], k = 0;
	for(int i = 0; i < n; i++) if(sets[i].sda == config.oled_sda && sets[i].scl == config.oled_scl) order[k++] = i;
	for(int i = 0; i < n; i++) if(!(sets[i].sda == config.oled_sda && sets[i].scl == config.oled_scl)) order[k++] = i;

	/* A T-Beam has no OLED on 4/15 (4 is the TFT's data line there), so it
	   only probes 21/22. A PICO is never a T-Beam: GPIO17 is a flash pin
	   there and can fake the T-Beam fingerprint. */
	bool tbeam = config.button2_axp == 1 || (config.gps_rxd >= 0 && !isPicoChip());
	Serial.printf("Display probe: chip %s, guess disptype %d SDA %d SCL %d\n",
		ESP.getChipModel(), config.disptype, config.oled_sda, config.oled_scl);
	for(int j = 0; j < n; j++) {
		int i = order[j];
		if(tbeam && sets[i].sda != 21) continue;
		if(sets[i].sda == 4 && sets[i].scl == 15) {
			/* Heltec v2: Vext on (GPIO21 low) powers the OLED */
			pinMode(21, OUTPUT); digitalWrite(21, LOW); delay(50);
		}
		uint8_t addr = probeOledAt(sets[i].sda, sets[i].scl, sets[i].rst);
		if(addr == 0) continue;
		bool sh = looksLikeSH1106(addr);
		Serial.printf("Display probe: %s OLED at 0x%02x on SDA %d SCL %d\n",
			sh ? "SH1106" : "SSD1306", addr, sets[i].sda, sets[i].scl);
		bool samePins = config.oled_sda == sets[i].sda && config.oled_scl == sets[i].scl
			&& (config.disptype == 0 || config.disptype == 2);
		if(!tbeam && (!samePins || config.gps_rxd >= 0)) {
			/* The fingerprint picked the wrong board family: take the
			   whole pin set of the board whose OLED answered. */
			Serial.printf("Display probe: fingerprint guess was wrong, using %s\n", boardName(sets[i].board));
			applyBoard(sets[i].board);
			config.gps_rxd = -1;
			config.gps_txd = -1;
			config.button2_axp = 0;
		}
		if(!samePins) {
			config.oled_sda = sets[i].sda;
			config.oled_scl = sets[i].scl;
			config.oled_rst = sets[i].rst;
			config.tft_rs = -1;
			config.tft_cs = -1;
			config.spectrum = 10;
			config.screenfile = 1;
		}
		config.disptype = sh ? 2 : 0;
		oledAddr = addr;
		if(flashPin(config.oled_rst)) config.oled_rst = -1;
		/* Leave Wire on 21/22 for the PMU, free otherwise for U8x8 */
		if(sets[i].sda != 21) Wire.end();
		return;
	}
	Serial.println("Display probe: no I2C OLED answered, keeping the fingerprint guess");
	if(config.disptype == 0 && flashPin(config.oled_rst)) config.oled_rst = -1;
	Wire.end();
	if(tbeam) Wire.begin(21, 22);   // PMU bus, as before the probe
}

void Sonde::defaultConfig() {
	fingerprint = initlevels[4];
	fingerprint = (fingerprint<<1) | initlevels[12];
	fingerprint = (fingerprint<<1) | initlevels[16];
	fingerprint = (fingerprint<<1) | initlevels[17];
	fingerprint = (fingerprint<<1) | initlevels[21];
	fingerprint = (fingerprint<<1) | initlevels[22];
	fingerprint = (fingerprint<<1) | initlevels[23];
	Serial.printf("Board fingerprint is %d\n", fingerprint);

	sondeList = (SondeInfo *)malloc((MAXSONDE+1)*sizeof(SondeInfo));
	// addSonde should initialize everything anyway, so this should not strictly be necessary, but does no harm either
	memset(sondeList, 0, (MAXSONDE+1)*sizeof(SondeInfo));
	for(int i=0; i<(MAXSONDE+1); i++) {
		//sondeList[i].freq=400;
		sondeList[i].freq=0;		
		//sondeList[i].type=STYPE_RS41;
		sondeList[i].type=STYPE_API;		
		clearAllData(&sondeList[i]);
	}
	config.touch_thresh = 70;
	config.led_pout = -1;
	config.power_pout = -1;
	config.spectrum=10;
	// Try autodetecting board type
	config.type = TYPE_TTGO;
	config.board = 0;		// 0 = autodetect (see checkConfig)
  	// Seems like on startup, GPIO4 is 1 on v1 boards, 0 on v2.1 boards?
	config.gps_rxd = -1;
	config.gps_txd = -1;
	config.batt_adc = -1;
	/* The SX1278 pins of the TTGO LoRa32 / Heltec / T-Beam family, written
	   out rather than taken from the SS/MISO/MOSI/SCK macros of whatever
	   board happens to be selected in the IDE. Those macros are 18/19/27/5
	   on a ttgo-lora32 or heltec variant but 5/19/23/18 on an M5Stack or a
	   plain "ESP32 Dev Module" - so a firmware built to flash the M5 came
	   out with the wrong radio pins baked in, and the same binary flashed to
	   a TTGO found nothing on SPI: "REG_OP_MODE reads 0x00". One firmware has
	   to run on every supported board, so the pins come from the board that
	   is detected at runtime, never from the one that was compiled for.
	   The M5 blocks below override these with their own. */
	config.sx1278_ss = 18;
	config.sx1278_miso = 19;
	config.sx1278_mosi = 27;
	config.sx1278_sck = 5;
	config.oled_rst = 16;
	config.disptype = 0;
	config.tft_orient = 1;
	config.button2_axp = 0;
	config.norx_timeout = 20;
	/* Long enough to reach the WebUI and turn BLE off again if it was a
	   mistake. Zero would hand the radio over before the browser loads. */
	config.mysondy.bledelay = 120;
	strcpy(config.mysondy.ver, MYSONDY_VER);
	config.mysondy.bleidle = 60;
	config.screenfile = 1;
	config.owxscreens = 1;
	config.tft_spifreq = SPI_DEFAULT_FREQ;
	// TFT RS and CS are unused on OLED boards; the autodetect below sets them
	// when a TFT is found. Without this they defaulted to GPIO 0.
	config.tft_rs = -1;
	config.tft_cs = -1;
	if(initlevels[16]==0) {
#if FEATURE_M5
		/* A plain M5 Core Gray without the LoRa/GPS module attached (71), or
		   right after a flash-tool reboot (79), lands here too. */
		if(fingerprint == 79 || fingerprint == 71) {
			Serial.println("Autoconfig: looks like an M5Stack Core Basic/Gray board");
			applyM5CoreGrayConfig();
		} else
#endif
		{
		config.oled_sda = 4;
		config.oled_scl = 15;
		config.button_pin = 0;
		config.button2_pin = 13 + 128;     // GPIO13, touch T4
		config.power_pout = 21;		   // for Heltec v2
		config.led_pout = 2;	
		Serial.println("Autoconfig: looks like TTGO v1 / Heltec v1/V2 board");
		}
	} else {
		config.oled_sda = 21;
		config.oled_scl = 22;
		if(initlevels[17]==0) { // T-Beam or M5Stack Core2?
			int tbeam=7;
			if(initlevels[12]==0) {
				tbeam = 10;
				Serial.println("Autoconfig: looks like T-Beam 1.0 or M5Stack Core2 board");
			} else if ( initlevels[4]==1 && initlevels[12]==1 ) {
				tbeam = 11;
				Serial.println("Autoconfig: looks like T-Beam 1.1 board");
			}
			/* GPIO12 is a strapping pin and its level is marginal (see
			   applyBoard): one flipped bit turned a T-Beam 1.0 into a v0.7.
			   The AXP192 PMU at 0x34 only exists on T-Beam 1.x (and the
			   Core2), so ask the bus instead of trusting the pin. */
			if(tbeam == 7 && i2cPresent(21, 22, 0x34)) {
				tbeam = 10;
				Serial.println("Autoconfig: AXP192 found, T-Beam 1.x after all (GPIO12 misread)");
			}
			if(tbeam == 10  || tbeam == 11) {  // T-Beam v1.0  or T-Beam v1.1
				Wire.begin(21, 22);
#define BM8563_ADDRESS 0x51
				Wire.beginTransmission(BM8563_ADDRESS);
				byte err = Wire.endTransmission();
				if(err) { // try again
				  delay(400);
				  Wire.beginTransmission(BM8563_ADDRESS);
				  err = Wire.endTransmission();
				}
#if FEATURE_M5
				if(err==0) {
					Serial.println("M5stack Core2 board detected\n");
					applyM5Core2Config();
				} else
#endif
				{ // some t-beam...
				    config.button_pin = 38;
				    config.button2_pin = 15 + 128;  // GPIO15 (GPIO13 on older boards)
				    // Maybe in future use as default only PWR as button2?
				    //config.button2_pin = 255;
				    config.button2_axp = 1;
				    config.gps_rxd = 34;
				    config.gps_txd = 12;
				    // Check for I2C-Display@21,22
#define SSD1306_ADDRESS 0x3c
			    	    Wire.beginTransmission(SSD1306_ADDRESS);
    				    err = Wire.endTransmission();
				    delay(100);  // otherwise its too fast?!
			    	    Wire.beginTransmission(SSD1306_ADDRESS);
    				    err = Wire.endTransmission();
				    if(err!=0 && fingerprint!=17) {  // hmm. 17 after powerup with oled commected and no i2c answer!?!?
					fingerprint |= 128;
					Serial.println("no I2C display found, assuming large TFT display\n");
					// CS=0, RST=14, RS=2, SDA=4, CLK=13
					Serial.println("... with large TFT display\n");
					config.disptype = 1;
					config.oled_sda = 4;
					config.oled_scl = 13;
					config.oled_rst = 14;
					config.tft_rs = 2;
					config.tft_cs = 0;
					config.spectrum = -1; // no spectrum for now on large display
					config.screenfile = 2;
				    } else {
					// OLED display, pins 21,22 ok...
					config.disptype = 0;
					Serial.println("... with small OLED display\n");
				    }
				}
			} else {
				Serial.println("Autoconfig: looks like T-Beam v0.7 board");
				config.button_pin = 39;
				config.button2_pin = 13 + 128;  // GPIO13, touch T4
				config.gps_rxd = 12;
				// Check if we possibly have a large display
				if(initlevels[21]==0) {
					Serial.println("Autoconfig: looks like T-Beam v0.7 board with large TFT display");
					config.disptype = 1;
					config.oled_sda = 4;
					config.oled_scl = 21;
					config.oled_rst = 22;
					config.tft_rs = 2;
					config.tft_cs = 0;
					config.spectrum = -1; // no spectrum for now on large display
					config.screenfile = 2;
				}
			}
		} else {
			// Likely a TTGO V2.1_1.6 - but an M5 Core Gray looks the same here.
			// The M5 carries a BMM150 magnetometer at 0x10, the TTGO does not.
			byte m5err = 1;
#if FEATURE_M5
			Wire.begin(21, 22);
#define BMM150_ADDRESS 0x10
			Wire.beginTransmission(BMM150_ADDRESS);
			m5err = Wire.endTransmission();
			if(m5err) { // try again
				delay(400);
				Wire.beginTransmission(BMM150_ADDRESS);
				m5err = Wire.endTransmission();
			}
#endif
			if(m5err == 0) {
#if FEATURE_M5
				Serial.println("M5stack Core Basic/Gray board detected\n");
				applyM5CoreGrayConfig();
#endif
			} else {
				// Likely a TTGO V2.1_1.6
				config.button_pin = 2 + 128;     // GPIO2 / T2
				config.button2_pin = 14 + 128;   // GPIO14 / T6
				config.led_pout = 25;
				config.batt_adc = 35;
			}
		}
	}
	/* Check the display guess against the hardware: an OLED that answers
	   wins over the GPIO fingerprint. */
	if(config.type == TYPE_TTGO) probeDisplay();
	//
	config.noisefloor = -125;
	strcpy(config.mdnsname, "rdzsonde");
	config.maxsonde=15;
	config.debug=0;
	config.wifi=1;
	config.display[0]=0;
	config.display[1]=1;
	config.display[2]=-1;
	config.startfreq=400;
	config.channelbw=10;
	config.marker=0;
	config.freqofs=0;
	config.rxgain=0;	
	config.rs41.agcbw=12500;
	config.rs41.rxbw=6300;
	config.rs92.rxbw=12500;
	config.rs92.alt2d=480;
	config.dfm.agcbw=20800;
	config.dfm.rxbw=10400;
	config.m10m20.agcbw=20800;
	config.m10m20.rxbw=12500;
	config.mp3h.agcbw=12500;
	config.mp3h.rxbw=12500;
	config.imet4.agcbw=25000;
	config.imet4.rxbw=15600;
	strcpy(config.ephftp,DEFEPH);	

	config.mqtt.active = 0;
	strcpy(config.mqtt.id, "NOCALL");
	config.mqtt.port = 1883;
	strcpy(config.mqtt.username, "user");
	strcpy(config.mqtt.password, "pass");
	strcpy(config.mqtt.prefix, "owx_ttgo:");

	config.iot.active = 0;
	strcpy(config.iot.host, "127.0.0.1");	
	config.iot.port = 1883;	
	strcpy(config.iot.username, "user");
	strcpy(config.iot.password, "pass");
	strcpy(config.iot.prefix, "awtrix/");
	config.iot.iconid = 45467;
	config.iot.iconmode = 1;
	config.iot.hold = 1;
	config.iot.repeat = 2;	
	config.iot.lat1 = 52.0;		
	config.iot.lon1 = 10.0;
	config.iot.lat2 = 53.0;
	config.iot.lon2 = 11.0;
	config.iot.info_alt = 5000;		
	config.iot.alarm_alt = 2000;	
}

extern struct st_configitems config_list[];
extern const int N_CONFIG;

void Sonde::checkConfig() {
	if(config.maxsonde > MAXSONDE) config.maxsonde = MAXSONDE;

	/* Manual board override. Runs after config.txt has been read, so it wins
	   over both the autodetection and any stale pin values still in the file.
	   This is the recovery path when a board shows a blank screen because the
	   GPIO fingerprint matched the wrong hardware. */
	if(config.board > 0) {
		Serial.printf("Board override: %s\n", boardName(config.board));
		applyBoard(config.board);
	}
	/* Never drive the PICO's flash pins as a display reset, whatever
	   config.txt or the board override says. */
	if(flashPin(config.oled_rst)) {
		Serial.printf("oled_rst=%d is a flash pin on %s, not used\n", config.oled_rst, ESP.getChipModel());
		config.oled_rst = -1;
	}

//	======================================================================= //
//	## New sondeapi setup options											##
//	======================================================================= //
	if(config.sondeapi.fiinterval==-1) config.sondeapi.fiinterval = 1111;	// 20220311 - special operation
	if(config.sondeapi.fiinterval<5) config.sondeapi.fiinterval = 5;		// 20220311 - limit API import to minimum every 5 Min.
	if(config.sondeapi.fiinterval==1111) config.sondeapi.fiinterval = 1;	// 20220311 - special operation
	
	if(config.sondeapi.fimaxdist>199) config.sondeapi.fimaxdist = 199;		// 20220312 - limit max. distance to below 200km to improve data quality
	if(config.sondeapi.fimaxdist==-1) config.sondeapi.fimaxdist = 999;		// 20220312 - special operation allow 999km (~ all heard)
	if(config.sondeapi.fimaxdist<0) config.sondeapi.fimaxdist = 25;			// 20220312 - if distance is too small, set to 25km
	
	if(config.sondeapi.fimaxdist==1111) config.sondeapi.fimaxdist = 150;
	if(config.sondeapi.fimaxage>24) config.sondeapi.fimaxage = 24;
	if(config.sondeapi.fimaxdist==0) config.sondeapi.fimaxdist = 50;
	if(config.sondeapi.fimaxage==0) config.sondeapi.fimaxage = 2;

    
	// auto upgrade config to new version with format arguments in string
    if(!strchr(sonde.config.ephftp,'%')) strcpy(sonde.config.ephftp,DEFEPH);

//	======================================================================= //
//	## Station callsign and MQTT topic prefix                              ##
//	======================================================================= //
	/* The callsign used to be taken from mqtt.id, or from the last path
	   element of the MQTT topic prefix. It is a property of the station, not
	   of one uplink, so it has its own setting now - seeded from wherever the
	   name used to come from, so an existing config keeps reporting the same
	   name without being edited. */
	if(config.call[0]==0) {
		const char *src = config.mqtt.id;
		if(*src==0 || strcmp(src,"NOCALL")==0) src = config.mdnsname;
		strncpy(config.call, src, sizeof(config.call)-1);
		config.call[sizeof(config.call)-1] = 0;
	}

	/* The prefix is the tree the station publishes under; the callsign is
	   appended to it, so a prefix that already ends with the callsign would
	   file this station under "OPENWXTTGO/DL2MF-7/DL2MF-7/". Strip that, then
	   make sure the prefix ends with a separator: without one, prefix and
	   leaf ran together and the heartbeat went to "…/DL2MF-7status". */
	{
		char *p = config.mqtt.prefix;
		int pl = strlen(p), cl = strlen(config.call);
		while(pl>0 && p[pl-1]=='/') p[--pl] = 0;          /* trailing slashes */
		if(cl>0 && pl>cl && p[pl-cl-1]=='/' && strcmp(p+pl-cl, config.call)==0)
			p[pl-cl-1] = 0, pl -= cl+1;                   /* …/<call> */
		/* ':' is a separator too - the legacy flat prefix "owx_ttgo:" is
		   already terminated and must not grow a slash it never had. */
		if(pl>0 && p[pl-1] != ':' && pl < (int)sizeof(config.mqtt.prefix)-1) {
			p[pl] = '/';
			p[pl+1] = 0;
		}
	}
}
void Sonde::setConfig(const char *cfg) {
	while(*cfg==' '||*cfg=='\t') cfg++;
	if(*cfg=='#') return;
	char *s = strchr(cfg,'=');
	if(!s) return;
	char *val = s+1;
	*s=0; s--;
	while(s>cfg && (*s==' '||*s=='\t')) { *s=0; s--; }
	/* Credentials stay out of the serial log (users paste it into reports). */
	bool secret = strstr(cfg, "password") || strstr(cfg, "passcode") || strstr(cfg, "token") || strstr(cfg, "apikey");
	Serial.printf("configuration option '%s'=%s \n", cfg, secret && *val ? "****" : val);

	// new code: use config_list to find config entry...
	int i;
	for(i=0; i<N_CONFIG; i++) {
		if(strcmp(cfg, config_list[i].name)!=0) continue;

		if(config_list[i].type>0) {  // string with that length
			strlcpy((char *)config_list[i].data, val, config_list[i].type+1);
			break;
		} 
		switch(config_list[i].type) {
		case 0:   // integer
		case -4:  // integer (with "touch button" checkbox in web form)
		case -3:  // integer (boolean on/off swith in web form)
		case -2:  // integer (ID type)
			*(int *)config_list[i].data = atoi(val);
			break;
		case -7:  // double
		{
			double d = atof(val);
			if(*val == 0 || d==0) d = NAN;
			*(double *)config_list[i].data = d;
			break;
		}
		case -6:  // display list
		{
			int idx = 0;
			char *ptr;
			/* one slot is reserved for the -1 terminator; without this bound a long
			   "display" value overwrites the rest of the config struct */
			const int maxidx = (int)(sizeof(config.display) / sizeof(config.display[0])) - 1;
			while(val && idx < maxidx) {
				ptr = strchr(val,',');
				if(ptr) *ptr = 0;
				config.display[idx++] = atoi(val);
				val = ptr?ptr+1:NULL;
			}
			config.display[idx] = -1;
			break;
		}
		default:
			// skipping non-supported types
			break;
		}

		break;
	}
	if(i==N_CONFIG) {
		Serial.printf("Invalid config option '%s'=%s \n", cfg, val);
	}
}

void Sonde::setIP(String ip, bool AP) {
	ipaddr = ip;
	isAP = AP;
}

void Sonde::clearSonde() {
	nSonde = 0;
}
void Sonde::addSonde(float frequency, SondeType type, int active, char *launchsite)  {
	if(nSonde>=config.maxsonde) {
		Serial.println("Cannot add another sonde, MAXSONDE reached");
		return;
	}
	Serial.printf("Adding %f - %d - %d - %s\n", frequency, type, active, launchsite);
	// reset all data if type or frequency has changed
	if(type != sondeList[nSonde].type || frequency != sondeList[nSonde].freq) {
	    //TODO: Check for potential race condition with decoders
	    // do not clear extra while decoder is potentiall still accessing it!
	    if(sondeList[nSonde].extra) free(sondeList[nSonde].extra);
    	    memset(&sondeList[nSonde], 0, sizeof(SondeInfo));
	    sondeList[nSonde].type = type;
	    sondeList[nSonde].d.typestr[0] = 0;
	    sondeList[nSonde].freq = frequency;
	    memcpy(sondeList[nSonde].rxStat, "\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3\x3", 20); // unknown/undefined
	    clearAllData(sondeList+nSonde);
	}
	sondeList[nSonde].active = active;
	strncpy(sondeList[nSonde].launchsite, launchsite, sizeof(sondeList[nSonde].launchsite)-1);
	sondeList[nSonde].launchsite[sizeof(sondeList[nSonde].launchsite)-1] = 0;
	nSonde++;
}

// called by updateState (only)
void Sonde::nextConfig() {
	currentSonde++;
	if(currentSonde>=config.maxsonde) {
		currentSonde=0;
	}
	// Skip non-active entries (but don't loop forever if there are no active ones)
	for(int i=0; i<config.maxsonde - 1; i++) {
		if(!sondeList[currentSonde].active) {
			currentSonde++;
			if(currentSonde>=config.maxsonde) currentSonde=0;
		}
	}
}
void Sonde::nextRxSonde() {
	rxtask.currentSonde++;
	if(rxtask.currentSonde>=config.maxsonde) {
		rxtask.currentSonde=0;
	}
	for(int i=0; i<config.maxsonde - 1; i++) {
		if(!sondeList[rxtask.currentSonde].active) {
			rxtask.currentSonde++;
			if(rxtask.currentSonde>=config.maxsonde) rxtask.currentSonde=0;
		}
	}
	//Serial.printf("nextRxSonde: %d\n", rxtask.currentSonde);
}
void Sonde::nextRxFreq(int addkhz) {
	// last entry is for the variable frequency
	/* An empty channel list (no qrg.txt, or one being rebuilt) made this
	   index -1 and the lines below wrote in front of sondeList. */
	if(nSonde < 1) return;
        rxtask.currentSonde = nSonde - 1;
	sondeList[rxtask.currentSonde].active = 1;
	sondeList[rxtask.currentSonde].freq += addkhz*0.001;
	if(sondeList[rxtask.currentSonde].freq>406)
		sondeList[rxtask.currentSonde].freq = 406;
        Serial.printf("nextRxFreq: %d\n", rxtask.currentSonde);
}
SondeInfo *Sonde::si() {
	/* Every caller dereferences this. An out-of-range currentSonde used to
	   hand back a pointer into whatever followed the array, which shows up
	   later as a wild-pointer panic far from the real cause. */
	if(currentSonde < 0 || currentSonde >= MAXSONDE) {
		Serial.printf("si(): currentSonde %d out of range, using 0\n", currentSonde);
		currentSonde = 0;
	}
	return &sondeList[currentSonde];
}

void Sonde::setup() {
	if(rxtask.currentSonde<0 || rxtask.currentSonde>=config.maxsonde) {
		Serial.print("Invalid rxtask.currentSonde: ");
		Serial.println(rxtask.currentSonde);
		rxtask.currentSonde = 0;
		for(int i=0; i<config.maxsonde - 1; i++) {
			if(!sondeList[rxtask.currentSonde].active) {
				rxtask.currentSonde++;
				if(rxtask.currentSonde>=config.maxsonde) rxtask.currentSonde=0;
			}
		}
		sonde.currentSonde = rxtask.currentSonde;
	}

	// update receiver config
	Serial.print("Sonde::setup() start on index ");
	Serial.println(rxtask.currentSonde);
	switch(sondeList[rxtask.currentSonde].type) {
	case STYPE_RS41:
		rs41.setup(sondeList[rxtask.currentSonde].freq * 1000000);
		break;
	case STYPE_DFM:
		dfm.setup( sondeList[rxtask.currentSonde].freq * 1000000, sondeList[rxtask.currentSonde].type );
		break;
	case STYPE_RS92:
		rs92.setup( sondeList[rxtask.currentSonde].freq * 1000000);
		break;
	case STYPE_M10:
	case STYPE_M20:
	case STYPE_M10M20:
		m10m20.setup( sondeList[rxtask.currentSonde].freq * 1000000);
		break;
	case STYPE_MP3H:
		mp3h.setup( sondeList[rxtask.currentSonde].freq * 1000000);
		break;
	case STYPE_IMET4:
		imet4.setup( sondeList[rxtask.currentSonde].freq * 1000000);
		break;
	case STYPE_API:
		break;		
	}
	// debug
	int freq = (int)sx1278.getFrequency();
	int afcbw = (int)sx1278.getAFCBandwidth();
	int rxbw = (int)sx1278.getRxBandwidth();
	Serial.printf("Sonde::setup() done: Type %s Freq %f, AFC BW: %d, RX BW: %d\n", sondeTypeName(sondeList[rxtask.currentSonde].type), 0.000001*freq, afcbw, rxbw);

	// reset rxtimer / norxtimer state
	sonde.sondeList[sonde.currentSonde].lastState = -1;
}

extern void flashLed(int ms);

void Sonde::receive() {
	uint16_t res = 0;
	SondeInfo *si = &sondeList[rxtask.currentSonde];
	switch(si->type) {
	case STYPE_RS41:
		res = rs41.receive();
		break;
	case STYPE_RS92:
		res = rs92.receive();
		break;
	case STYPE_M10:
	case STYPE_M20:
	case STYPE_M10M20:
		res = m10m20.receive();
		break;
	case STYPE_DFM:
		res = dfm.receive();
		break;
	case STYPE_MP3H:
		res = mp3h.receive();
		break;
	case STYPE_IMET4:
		res = imet4.receive();
		break;
	}

	// state information for RX_TIMER / NORX_TIMER events
        if(res==RX_OK || res==RX_ERROR) {  // something was received...
		flashLed( (res==RX_OK)?700:100);
                if(si->lastState != 1) {
                        si->rxStart = millis();
                        si->lastState = 1;
                }
        } else { // RX Timeout
		//Serial.printf("Sonde::receive(): result %d (%s), laststate was %d\n", res, (res<=3)?RXstr[res]:"?", si->lastState);
                if(si->lastState != 0) {
                        si->norxStart = millis();
                        si->lastState = 0;
                }
        }
	// Serial.printf("debug: res was %d, now lastState is %d\n", res, si->lastState);


	// we should handle timer events here, because after returning from receive,
	// we'll directly enter setup
	rxtask.receiveSonde = rxtask.currentSonde; // pass info about decoded sonde to main loop

	int keyevent = getKeyPressEvent();
	int event = keyevent;
	if (!event) event = timeoutEvent(si);
	int action = (event==EVT_NONE) ? ACT_NONE : disp.layout->actions[event];
	/* A manual tune - from the map's Enter Frequency dialog or a MySondy app
	   command - has pinned us to one frequency, so a timeout must not walk on
	   to the next channel. A real keypress still gets through: the user can
	   always take the receiver back. */
	if(rxPinned && !keyevent &&
	   (action==ACT_NEXTSONDE || action==ACT_PREVSONDE || (action>64&&action<128))) {
		action = ACT_NONE;
	}
	//if(action!=ACT_NONE) { Serial.printf("event %x: action is %x\n", event, action); }
	// If action is to move to a different sonde index, we do update things here, set activate
	// to force the sx1278 task to call sonde.setup(), and pass information about sonde to
	// main loop (display update...)
	if(action == ACT_DISPLAY_SCANNER || action == ACT_NEXTSONDE || action==ACT_PREVSONDE || (action>64&&action<128) ) {
		// handled here...
		if(action==ACT_DISPLAY_SCANNER) {
			// nothing to do here, be re-call setup() for M10/M20 for repeating AFC
		}
		else {
			if(action==ACT_NEXTSONDE||action==ACT_PREVSONDE)
				nextRxSonde();
			else
				nextRxFreq( action-64 );
			action = ACT_SONDE(rxtask.currentSonde);
		}
		if(rxtask.activate==-1) {
			// race condition here. maybe better use mutex. TODO
			rxtask.activate = ACT_SONDE(rxtask.currentSonde);
		}
	}
	Serial.printf("Sonde:receive(): result %d (%s), event %02x => action %02x\n", res, (res<=3)?RXstr[res]:"?", event, action);
	res = (action<<8) | (res&0xff);
	// let waitRXcomplete resume...
	rxtask.receiveResult = res;
}

// return (action<<8) | (rxresult)
uint16_t Sonde::waitRXcomplete() {
	uint16_t res=0;
        uint32_t t0 = millis();
rxloop:
        while( (pmu_irq!=1) && rxtask.receiveResult==0xFFFF && millis()-t0 < 3000) { delay(50); }
	if( pmu_irq ) {
		handlePMUirq();
		if(pmu_irq!=2) goto rxloop;
	}
	if( rxtask.receiveResult == RX_UPDATERSSI ) {
		rxtask.receiveResult = 0xFFFF;
		Serial.printf("RSSI update: %d/2\n", sonde.si()->rssi);
		disp.updateDisplayRSSI();
		goto rxloop;
	}

	if( rxtask.receiveResult==0xFFFF) {
		Serial.println("TIMEOUT in waitRXcomplete. Should never happen!\n");
		res = RX_TIMEOUT;
	} else {
		res = rxtask.receiveResult;
	}
        rxtask.receiveResult = 0xFFFF;
	/// TODO: THis has caused an exception when swithcing back to spectrumm...
        Serial.printf("waitRXcomplete returning %04x (%s)\n", res, (res&0xff)<4?RXstr[res&0xff]:"");
	// currently used only by RS92
	switch(sondeList[rxtask.receiveSonde].type) {
	case STYPE_RS41:
		rs41.waitRXcomplete();
		break;
	case STYPE_RS92:
		rs92.waitRXcomplete();
		break;
	case STYPE_M10:
	case STYPE_M20:
	case STYPE_M10M20:
		m10m20.waitRXcomplete();
		break;
	case STYPE_DFM:
		dfm.waitRXcomplete();
		break;
	case STYPE_MP3H:
		mp3h.waitRXcomplete();
		break;
	case STYPE_IMET4:
		imet4.waitRXcomplete();
		break;
	}
	memmove(sonde.si()->rxStat+1, sonde.si()->rxStat, 17);
        sonde.si()->rxStat[0] = res;
	return res;
}

uint8_t Sonde::timeoutEvent(SondeInfo *si) {
	uint32_t now = millis();
#if 0
	Serial.printf("Timeout check: %d - %d vs %d; %d - %d vs %d; %d - %d vs %d; lastState: %d\n",
		now, si->viewStart, disp.layout->timeouts[0],
		now, si->rxStart, disp.layout->timeouts[1],
		now, si->norxStart, disp.layout->timeouts[2], si->lastState);
#endif
	if(disp.layout->timeouts[0]>=0 && now - si->viewStart >= disp.layout->timeouts[0]) {
		Serial.println("Sonde::timeoutEvent: View");
		return EVT_VIEWTO;
	}
	if(si->lastState==1 && disp.layout->timeouts[1]>=0 && now - si->rxStart >= disp.layout->timeouts[1]) {
		Serial.println("Sonde::timeoutEvent: RX");
		return EVT_RXTO;
	}
	if(si->lastState==0 && disp.layout->timeouts[2]>=0 && now - si->norxStart >= disp.layout->timeouts[2]) {
		Serial.println("Sonde::timeoutEvent: NORX");
		return EVT_NORXTO;
	}
	return 0;
}

uint8_t Sonde::updateState(uint8_t event) {
	//Serial.printf("Sonde::updateState for event %02x\n", event);
	// No change
	if(event==ACT_NONE) return 0xFF;

	// In all cases (new display mode, new sonde) we reset the mode change timers
	sonde.sondeList[sonde.currentSonde].viewStart = millis();
        sonde.sondeList[sonde.currentSonde].lastState = -1;

	// Moving to a different display mode
	if (event==ACT_DISPLAY_SPECTRUM || event==ACT_DISPLAY_WIFI) {
		// main loop will call setMode() and disable sx1278 background task
		return event;
	}
	int n = event;
	if(event==ACT_DISPLAY_DEFAULT) {
		n = config.display[1];
	} else if(event==ACT_DISPLAY_SCANNER) {
		n= config.display[0];
	} else if(event==ACT_DISPLAY_NEXT) {
		int i;
		for(i=0; config.display[i]!=-1; i++) {
			if(config.display[i] == disp.layoutIdx) break;
		}
		if(config.display[i]==-1 || config.display[i+1]==-1) {
			//unknown index, or end of list => loop to start
			n = config.display[1];
		} else {
			n = config.display[i+1];
		}
	}
	if(n>=0 && n<ACT_MAXDISPLAY) {
		if(n>=disp.nLayouts) {
			Serial.println("WARNNG: next layout out of range");
			n = config.display[1];
		}
		Serial.printf("Setting display mode %d\n", n);
		disp.setLayout(n);
		sonde.clearDisplay();
		return 0xFF;
	}

	// Moving to a different value for currentSonde
	// TODO: THis should be done in sx1278 task, not in main loop!!!!!
	if(event==ACT_NEXTSONDE) {
		sonde.nextConfig();
		Serial.printf("advancing to next sonde %d\n", sonde.currentSonde);
		return event;
	}
	if (event==ACT_PREVSONDE) {
		// TODO
		Serial.printf("previous not supported, advancing to next sonde\n");
		sonde.nextConfig();
		return ACT_NEXTSONDE;
	}
	if(event&0x80) {
		sonde.currentSonde = (event&0x7F);
		return ACT_NEXTSONDE;
	}
	return 0xFF;
}

void Sonde::clearAllData(SondeInfo *si) {
	// set everything to 0
	memset(&(si->d), 0, sizeof(SondeData));
	// set floats to NaN
	si->d.lat = si->d.lon = si->d.alt = si->d.vs = si->d.hs = si->d.dir = NAN;
	si->d.temperature = si->d.tempRHSensor = si->d.relativeHumidity = si->d.pressure = si->d.batteryVoltage = NAN;
}



	



void Sonde::updateDisplayIP() {
	disp.updateDisplayIP();
}

void Sonde::updateDisplay()
{
	disp.updateDisplay();
}

void Sonde::clearDisplay() {
	disp.rdis->clear();
}

SondeType Sonde::realType(SondeInfo *si) {
	if(TYPE_IS_METEO(si->type) && si->d.subtype>0 ) { return si->d.subtype==1 ? STYPE_M10:STYPE_M20; }
	else return si->type;
}

Sonde sonde = Sonde();
