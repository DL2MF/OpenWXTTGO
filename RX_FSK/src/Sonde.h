
#ifndef Sonde_h
#define Sonde_h

#include <inttypes.h>
#include <Arduino.h>

enum DbgLevel { DEBUG_OFF=0, DEBUG_INFO=1, DEBUG_SPARSER=16, DEBUG_DISPLAY=8 };  // to be extended for configuring serial debug output
extern uint8_t debug;

#define DebugPrint(l,x) if(debug&l) { Serial.print(x); }
#define DebugPrintln(l,x) if(debug&l) { Serial.println(x); }
#define DebugPrintf(l,...) if(debug&l) { Serial.printf(__VA_ARGS__); }

// RX_TIMEOUT: no header detected
// RX_ERROR: header detected, but data not decoded (crc error, etc.)
// RX_PARTIAL: header detected, some data ok, some with errors
//	For RS41: Some blocks with CRC error, some blocks ok in a single frame
//      For DFM: In +- 1s, some but not all DAT-subframes 1,2,3,4,5,6,7,8 received
//      For RS92 ??? unclear
//      For M10/M20 its always all or nothing, no PARTIAL data 
//      For MP3H its alway all or nothing, no PARTIAL data
//      For iMet-4: RX_NOPOS until a burst has both PTU and a GPS fix
// RX_OK: header and all data ok
enum RxResult { RX_OK, RX_TIMEOUT, RX_ERROR, RX_UNKNOWN, RX_NOPOS };
#define RX_UPDATERSSI 0xFFFE

// Events that change what is displayed (mode, sondenr)
// Keys:
// 1  Button (short)  or Touch (short)
// 2  Button (double) or Touch (double)
// 3  Button (mid)    or Touch (mid)
// 4  Button (long)   or Touch (long)
// 5  Touch1/2 (short)
// 6  Touch1/2 (double)
// 7  Touch1/2 (mid)
// 8  Touch1/2 (long)

/* Keypress => Sonde++ / Sonde-- / Display:=N*/
enum Events { EVT_NONE, EVT_KEY1SHORT, EVT_KEY1DOUBLE, EVT_KEY1MID, EVT_KEY1LONG,
                        EVT_KEY2SHORT, EVT_KEY2DOUBLE, EVT_KEY2MID, EVT_KEY2LONG,
                        EVT_VIEWTO, EVT_RXTO, EVT_NORXTO,
              EVT_MAX };
extern const char *evstring[];
extern const char *RXstr[];
#define EVENTNAME(s) evstring[s]

//int8_t actions[EVT_MAX];
#define ACT_NONE 255
#define ACT_DISPLAY(n) (n)
#define ACT_MAXDISPLAY 50
#define ACT_DISPLAY_SCANNER 0
#define ACT_DISPLAY_NEXT 64
#define ACT_DISPLAY_DEFAULT 63
#define ACT_DISPLAY_SPECTRUM 62
#define ACT_DISPLAY_WIFI 61
#define ACT_NEXTSONDE 65
#define ACT_PREVSONDE 66
#define ACT_ADDFREQ(n) ((n)+64)
#define ACT_SONDE(n) ((n)+128)

// 0000nnnn => goto display nnnn
// 01000000 => goto sonde -1
// 01000001 => goto sonde +1

#define NSondeTypes 9
enum SondeType { STYPE_API, STYPE_DFM, STYPE_RS41, STYPE_RS92, STYPE_M10M20, STYPE_M10, STYPE_M20, STYPE_MP3H, STYPE_IMET4 };
extern const char *sondeTypeStr[NSondeTypes];
/* Use this instead of indexing sondeTypeStr[] directly with untrusted values. */
const char *sondeTypeName(int t);
extern const char *sondeTypeLongStr[NSondeTypes];
extern const char sondeTypeChar[NSondeTypes];
extern const char *manufacturer_string[NSondeTypes];

#define ISOLED(cfg) ((cfg).disptype==0 || (cfg).disptype==2)

#define TYPE_IS_DFM(t) ( (t)==STYPE_DFM )
#define TYPE_IS_METEO(t) ( (t)==STYPE_M10M20 || (t)==STYPE_M10 || (t)==STYPE_M20 )

#define VALIDPOS(x) (((x)&0x03)==0x03)
#define VALIDALT(x) ((x)&0x04)
#define VALIDVS(x) ((x)&0x08)
#define VALIDHS(x) ((x)&0x10)
#define VALIDDIR(x) ((x)&0x20)
#define VALIDSATS(x) ((x)&0x40)

// SondeData.timeRef: the time base the sonde itself transmits
#define TIMEREF_UNK 0
#define TIMEREF_GPS 1
#define TIMEREF_UTC 2

typedef struct st_sondedata {
        // decoded ID
        char id[12];	// M10/M20: the printed serial "407-3-00894" (11 chars)
	char ser[12];
        bool validID;
	char typestr[5];			// decoded type (use type if *typestr==0)
	int16_t subtype;  /* DFM: enum DFMSubtype, plus (CFG channel << 4) when the
	                     channel is unknown; M10/M20: 1/2; 0 = not yet known.
	                     int8_t overflowed to a negative value for channels >=8 */
        // decoded position
        float lat;			// latitude
        float lon;			// longitude
        float alt;			// altitude
        float vs;			// vertical speed in m/s
        float hs;			// horizontal speed in m/s
	float dir; 			// 0..360
	uint8_t sats;			// number of sats
        uint8_t validPos;   // bit pattern for validity of above 7 fields; 0x80: position is old
	// decoded GPS time
	uint32_t time;
	uint16_t ms;			// milliseconds of time (0..999), 0 if the sonde sends whole seconds
	uint8_t timeRef;		// time base the sonde sends: TIMEREF_UNK/GPS/UTC (SondeHub ref_datetime)
	uint32_t frame;
	uint32_t vframe;		// vframe==frame if frame is unique/continous, otherweise vframe is derived from gps time
	bool validTime;
	// shut down timers, currently only for RS41; -1=disabled
	uint16_t launchKT, burstKT, countKT;
	uint16_t crefKT; // frame number in which countKT was last sent
	// sonde specific extra data, NULL if unused or not yet initialized, currently used for RS41 subframe data (calibration)
	float temperature; // platinum resistor temperature
	float tempRHSensor; // temperature of relative humidity sensor
	float relativeHumidity; // relative humidity
	float pressure;
	float batteryVoltage = -1;
} SondeData;

typedef struct st_sondeinfo {
	// First part: static configuration, not decoded data. 
        // receiver configuration
	bool active;
        SondeType type;
        float freq;
	char launchsite[18];		

	// Second part: internal decoder state. no need to clear this on new sonde
        // RSSI from receiver
        int rssi;			// signal strength
	int32_t afc;			// afc correction value
	// statistics
	uint8_t rxStat[20];
	uint32_t rxStart;    		// millis() timestamp of continuous rx start
	uint32_t norxStart;		// millis() timestamp of continuous no rx start
	uint32_t viewStart;		// millis() timestamp of viewinf this sonde with current display
	int8_t lastState;		// -1: disabled; 0: norx; 1: rx
	uint32_t rxCount;		// good frames received on this channel since boot

	// Third part: decoded data. Clear if reception of a new sonde has started
	SondeData d;

	// Decoder-specific data, dynamically allocated (for RS41: calibration data)
        void *extra;
} SondeInfo;
// rxStat: 3=undef[empty] 1=timeout[.] 2=errro[E] 0=ok[|] 4=no valid position[°]

// Used for interacting with the RX background task
typedef struct st_RXTask {
	// Variables set by Arduino main loop to value >=0 for requesting
	// mode change to sonde reception for sonde <value) in RXTask.
	// Will be reset to -1 by RXTask
	int activate;
	// Variables set by RXTask, corresponding to mode ST_DECODER (if active) or something else,
	// and currently received sonde
	int mainState;
	int currentSonde;
	// Variable set by RXTask to communicate status to Arduino task
	// via waitRXcomplete function
	uint16_t receiveResult;
	uint16_t receiveSonde;  // sonde inde corresponding to receiveResult
	// status variabe set by decoder to indicate something is broken
	// int fifoOverflow;
} RXTask;

extern RXTask rxtask;

struct st_rs41config {
	int agcbw;
	int rxbw;
};
struct st_rs92config {
	int rxbw;
	int alt2d;
};
struct st_dfmconfig {
	int agcbw;
	int rxbw;
};
struct st_m10m20config {
	int agcbw;
	int rxbw;
};
struct st_mp3hconfig {
	int agcbw;
	int rxbw;
};
struct st_imet4config {
	int agcbw;
	int rxbw;
};


struct st_mqtt {
	int active;
	char id[64];
	char host[64];
	int port;
	char username[64];
	char password[64];
	char prefix[64];
};

struct st_iot {
	int active;
	char host[64];
	int port;
	char username[64];
	char password[64];
	char prefix[64];
	int iconid;				// icon library number (default=46475 balloon)
	int iconmode;			// icon scroll mode
	int repeat;				// repeat message
	int hold;				// hold message
	double lat1;			// latitude lower left
    double lon1;			// longitude lower left
	double lat2;			// latitude upper right
    double lon2;			// longitude upper right
    int info_alt;				// notify altitude
    int alarm_alt;				// ALERT altitude	
};

struct st_openwx {
	int active;
	char host[64];
	int status;	
	char password[64];	
	char antenna[64];
	char email[64];
};

/* MySondy Go v4.1 protocol (see docs). The serial transport takes over the
   USB console: UART0 is stopped and UART1 is remapped onto GPIO1/GPIO3, which
   silences the firmware's own Serial output at the driver level. */
struct st_mysondy {
	int active;		// 0=off, 1=protocol on the USB port at 9600 8N1
	int ble;		// 0=off, 1=also serve it over BLE (NimBLE)
	int nus;		// 0=off, 1=also expose a Nordic UART service (debug)
	int blegen;		// BLE address generation; bump to defeat a stale
				// GATT cache on the phone (0 = use the chip address)
	int bledelay;		// seconds the WebUI stays up before BLE takes the
				// radio and the RAM (BLE and WiFi do not fit together)
	char call[10];		// MYCALL reported to the app, max 8 characters
	char ver[8];		// VER field; the apps read it as the firmware version
				// they are talking to and may switch dialect on it
	int blelive;		// 1 = WiFi is the normal state and BLE runs only
				// while a sonde is being decoded (live swap)
	int bleidle;		// seconds without a decode before BLE hands the
				// radio back to WiFi, when blelive is set
	int blefull;		// 1 = answer "?" over BLE with the 25-field serial
				// variant instead of the 21-field one the API doc
				// specifies for BLE
};

struct st_sondeapi {
	int active;
	char host[64];	
	int fiactive;
	int fiinterval;
	int fimaxdist;
	double fimaxage;
};

struct st_sondehub {
	int active;
	int chase;
	char host[64];
	char callsign[64];
	char antenna[64];
	char email[64];
	/* What this receiver reports as software_name / software_version. Empty
	   means the firmware's own identity from version.h, which is the honest
	   answer and the default. It is configurable because SondeHub keeps an
	   allow-list of known uploaders and will tell you the exact string to use
	   once your software is registered - set it then, not before. */
	char software[24];
	char swversion[16];
};

// to be extended
enum { TYPE_TTGO, TYPE_M5_CORE2, TYPE_M5_CORE };

/* Values of config.board. 0 is autodetect; the rest force a complete pin set.
   Numbers are part of config.txt, so append, never renumber. */
enum {
	BOARD_AUTO = 0,
	BOARD_M5_CORE2 = 1,
	BOARD_M5_CORE_GRAY = 2,
	BOARD_TTGO_V1 = 3,
	BOARD_TTGO_V21 = 4,
	BOARD_TBEAM_10_OLED = 5,
	BOARD_TBEAM_10_TFT = 6,
	BOARD_TBEAM_07_OLED = 7,
	BOARD_TBEAM_07_TFT = 8,
};
const char *boardName(int board);

typedef struct st_rdzconfig {
	int type;			// autodetected type, TTGO / M5_CORE2 / M5_CORE
	/* Manual board override, used when the GPIO fingerprint autodetection
	   picks the wrong board. Applied in checkConfig(), i.e. after config.txt
	   has been read, so it overrides every pin the autodetection guessed.
	   See BOARD_* below; 0 leaves the autodetection alone. */
	int board;
	// hardware configuration
	int button_pin;			// PIN port number menu button (+128 for touch mode)
	int button2_pin;		// PIN port number menu button (+128 for touch mode)
	int button2_axp;		// Use AXP192 power button as button2
	int touch_thresh;		// Threshold value (0..100) for touch input button
	int led_pout;			// POUT port number of LED (used as serial monitor)
	int power_pout;			// Power control pin (for Heltec v2)
	int disptype;			// 0=OLED; 1=ILI9225
	int oled_sda;			// OLED/TFT data pin 
	int oled_scl;			// OLED/TFT clock pin
	int oled_rst;			// OLED/TFT reset pin
	int tft_rs;			// TFT RS pin
	int tft_cs;			// TFT CS pin
	int tft_orient;			// TFT orientation (default: 1)
	int tft_spifreq;		// SPI transfer speed (default 40M is out of spec for some TFT)
	int gps_rxd;			// GPS module RXD pin. We expect 9600 baud NMEA data.
	int gps_txd;			// GPS module TXD pin
	int batt_adc;			// Pin for ADC battery measurement (GPIO35 on TTGO V2.1_1.6)
	int sx1278_ss;			// SPI slave select for sx1278
	int sx1278_miso;		// SPI MISO for sx1278
	int sx1278_mosi;		// SPI MOSI for sx1278
	int sx1278_sck;			// SPI SCK for sx1278
	// software configuration
	int debug;				// show port and config options after reboot
	char call[16];			// station / gateway callsign, reported by every uplink
	double rxlat;
	double rxlon;
	double rxalt;
	int rxgps;				// 1: report the GPS position when there is a fix, 0: always the fixed one
	int wifi;				// connect to known WLAN 0=skip
	int screenfile;
	int owxscreens;			// 1: compiled-in OpenWX screens (TFT, M5, OLED), 0: screens*.txt
	int8_t display[30];		// list of display mode (0:scanner, 1:default, 2,... additional modes)
	int startfreq;			// spectrum display start freq (400, 401, ...)
	int channelbw;			// spectrum channel bandwidth (valid: 5, 10, 20, 25, 50, 100 kHz)	
	int spectrum;			// show freq spectrum for n seconds -1=disable; 0=forever
	int marker;				// show freq marker in spectrum  0=disable
	int maxsonde;			// number of max sonde in scan (range=1-99)
	int norx_timeout;		// Time after which rx mode switches to scan mode (without rx signal)
	int noisefloor;			// for spectrum display
	char mdnsname[15];		// mDNS-Name, defaults to rdzsonde
	// receiver configuration
	int freqofs;			// frequency offset (tuner config = rx frequency + freqofs) in Hz
	int rxgain;				// enable/disbale SX1278 LNA gain
	struct st_rs41config rs41;	// configuration options specific for RS41 receiver
	struct st_rs92config rs92;
	struct st_dfmconfig dfm;
	struct st_m10m20config m10m20;
	struct st_mp3hconfig mp3h;
	struct st_imet4config imet4;
	char ephftp[80];
	// data feed configuration
	// for now, one feed for each type is enough, but might get extended to more?
	struct st_mqtt mqtt;
	struct st_iot iot;				// Internet of things / AWTRIX support
	struct st_openwx openwx;		// OpenWX settings
	struct st_sondeapi sondeapi;	// Freq import API (independent)
	struct st_mysondy mysondy;	// MySondy Go protocol (serial / BLE)
	struct st_sondehub sondehub;
} RDZConfig;


struct st_configitems {
  const char *name;
  //  const char *label; => now handled in JS
  int type;  // 0: numeric; i>0 string of length i; -1: separator; -2: type selector
  void *data;
};

// defined in RX_FSK.ino
extern struct st_configitems config_list[];
extern const int N_CONFIG;


#define MAXSONDE 50

extern int fingerprintValue[];
extern const char *fingerprintText[];

class Sonde
{
private:
public:
	RDZConfig config;
	int fingerprint = 0;
	/* I2C address of the OLED found by probeDisplay() (0x3C or 0x3D). */
	uint8_t oledAddr = 0x3C;
	int currentSonde = 0;
	int nSonde;
	String ipaddr;
	bool isAP;
	// moved to heap, saving space in .bss
	//SondeInfo sondeList[MAXSONDE+1];
	SondeInfo *sondeList;
	// helper function for type string
	static SondeType realType(SondeInfo *si);

	Sonde();
	void defaultConfig();
	/* Force one board's complete pin set (see BOARD_* below). */
	void applyBoard(int board);
	/* First-start display detection: probe the I2C OLED pin sets and fix
	   disptype/oled_* from what answers (see Sonde.cpp). */
	void probeDisplay();
	/* The two M5 sets; defined only when FEATURE_M5 is enabled. */
	void applyM5Core2Config();
	void applyM5CoreGrayConfig();
	void checkConfig();
	void setConfig(const char *str);

	void clearSonde();
	void addSonde(float frequency, SondeType type, int active, char *launchsite);
	void nextConfig();
	void nextRxSonde();
	void nextRxFreq(int addkhz);

	/* new interface */
	void setup();
	void receive();
	uint16_t waitRXcomplete();

	SondeInfo *si();
	void clearAllData(SondeInfo *si);

	uint8_t timeoutEvent(SondeInfo *si);
	uint8_t updateState(uint8_t event);

	void updateDisplayIP();
	void updateDisplay();
	void clearDisplay();

	void setIP(String ip, bool isAP);
};

extern Sonde sonde;

#endif

