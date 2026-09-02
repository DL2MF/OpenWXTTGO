# Architecture Overview — OpenWX TTGO Radiosonde Decoder

Repository: `!Develop_OpenWXTTGO` (branch `master`, HEAD `bbc05d7 "update version info"`)
Upstream base: `rdz_ttgo_sonde` by Hansi Reiser, DL9RDZ — this tree is the **OpenWX fork by DL2MF**.
Build identity: `version_name = "rdzTTGOWX"`, `version_id = "DL2MF-20251022"`, SPIFFS layout version 2.35
(`RX_FSK/version.h`, `FEATURE_OPENWX` branch).

This document describes the code **as it exists today**. It is the baseline for the planned rework.
Every statement below was read out of the source in this repository; nothing is inferred from upstream
documentation.

---

## 1. What the firmware does

An ESP32 board with an SX1276/SX1278 sub-GHz transceiver is used as a **narrowband FSK packet receiver**
in the 400–406 MHz meteorological band. The radio is driven in raw FSK packet mode (not LoRa). Received
frames are demodulated by the chip, read byte-wise over SPI, and decoded in software into radiosonde
telemetry (ID, position, altitude, speeds, GPS time, sensor values). Results are shown on a local display
and pushed out over WiFi through several independent uplink paths.

Supported sonde families (per `enum SondeType` in `src/Sonde.h`):

| Enum | Display string | Manufacturer string | Decoder module |
|---|---|---|---|
| `STYPE_API` | `*API` | `OpenWX` | none — placeholder slot for API-imported entries |
| `STYPE_DFM` | `DFM ` | `Graw` | `src/DFM.cpp` |
| `STYPE_RS41` | `RS41` | `Vaisala` | `src/RS41.cpp` |
| `STYPE_RS92` | `RS92` | `Vaisala` | `src/RS92.cpp` + `rs92gps.cpp` + `nav_gps_vel.cpp` |
| `STYPE_M10M20` | `Mxx ` | `Meteomodem` | `src/M10M20.cpp` |
| `STYPE_M10` | `M10 ` | `Meteomodem` | `src/M10M20.cpp` |
| `STYPE_M20` | `M20 ` | `Meteomodem` | `src/M10M20.cpp` |
| `STYPE_MP3H` | `MP3H` | `Meteo-Radiy` | `src/MP3H.cpp` |

`STYPE_API` is a fork-specific addition: `defaultConfig()` initialises every scan-list slot to
`STYPE_API` with frequency 0, so an empty list is filled by the frequency-import API rather than by
hard-coded defaults.

---

## 2. Code size and file map

Roughly **20k lines** of C/C++ in the firmware tree (`RX_FSK.ino` + `RX_FSK/src`).

> **2026-08-29:** `RX_FSK.ino` was reduced from 4247 to 1038 lines by moving cohesive
> blocks into modules under `src/`. The moves were mechanical (no behaviour change) and
> each step was verified with a clean build. Section 12 records which of the original
> findings this addressed and which remain.

```
RX_FSK/
  RX_FSK.ino          1038   Arduino sketch: setup/loop, mode state machine,
                             sx1278Task, loopDecoder/loopSpectrum, board I2C scan
  features.h            28   compile-time feature flags
  version.h             14   version + SPIFFS version (defines its symbols:
                             include it from exactly one translation unit)
  src/
    -- radio + decoders --
    SX1278FSK.cpp/.h   886   SX127x register-level driver (FSK packet mode)
    MySondy.cpp/.h           MySondy Go v4.1 protocol core + serial transport
    MySondyBLE.cpp           the same protocol over BLE (NimBLE)
    Scanner.cpp/.h     207   RSSI sweep for the spectrum display
    RS41.cpp/.h        918   Vaisala RS41 decoder
    RS92.cpp/.h        576   Vaisala RS92 frame layer
    rs92gps.cpp/.h    1204   RS92 GPS pseudorange processing
    nav_gps_vel.cpp   1715   GPS navigation / velocity solver (used by RS92)
    DFM.cpp/.h         683   Graw DFM decoder
    M10M20.cpp/.h      634   Meteomodem M10/M20 decoder
    MP3H.cpp/.h        544   Meteo-Radiy MP3-H1 decoder
    rsc.cpp, rsc_decode.cpp  Reed-Solomon (used by RS41/RS92)
    geteph.cpp/.h      240   RINEX ephemeris download for RS92
    -- state + presentation --
    Sonde.cpp/.h       772   central data model, config, board autodetect, RX dispatch
    Display.cpp/.h    1785   layout engine + OLED (U8x8) and TFT (Arduino_GFX) back ends
    TFT22_ILI9225.*   1419   legacy ILI9225 driver (kept in tree)
    DefaultFonts.c     367   fonts compiled into the binary
    fonts/                   GFX font headers + fonts.cpp for the "fonts" flash partition
    -- peripherals --
    GPSTask.cpp/.h     180   MicroNMEA GPS background task, u-blox setup
    InputKeys.cpp/.h   280   buttons, capacitive touch, LED, ISR-safe my_millis()
    -- network --
    WebUI.cpp/.h      1330   async HTTP server, config UI, live JSON/KML/GPX,
                             SPIFFS editor, config_list[], channel/WiFi/config tables
    WifiMgr.cpp/.h     443   WiFi scan/connect/AP, background state machine
    OTAUpdate.cpp/.h   268   HTTP firmware + filesystem update
    mqtt.cpp/.h        277   MQTT publisher (data, uptime, AWTRIX notify)
    FEATURE_API.*      365   OpenWX telemetry upload + frequency import
    FEATURE_SONDEHUB.* 539   SondeHub v2 upload (compiled out in this build)
    ShFreqImport.cpp/.h 274  streaming JSON parser for the frequency-import reply
    -- small shared headers --
    MainState.h              MainState enum + enterMode()
    WifiState.h              t_wifi_state enum + wifi_state
    Uplink.h                 SH_LOC_* modes and shared uplink state
    VersionInfo.h            declarations for the symbols defined in version.h
  data/                      SPIFFS image: web UI + runtime configuration
```

Dead weight already present in the tree: `Display.h.bak`, `M10M20.cpp.bak`, `mqtt.cpp.bak`,
`ShFreqImport_dbg.txt`.

---

## 3. Build system

`platformio.ini` — single environment `[env:ttgo-lora32]`:

* platform `https://github.com/platformio/platform-espressif32.git`, board `ttgo-lora32-v1`, framework `arduino`
* `src_dir = RX_FSK`, `data_dir = RX_FSK/data`
* external libraries: `olikraus/U8g2`, `AXP202X_Library`, `stevemarple/MicroNMEA`,
  `me-no-dev/ESP Async WebServer`, `moononournation/Arduino_GFX#v1.1.5`, `dx168b/async-mqtt-client`,
  `paulstoffregen/Time` (and `lib_ignore = Time`)
* `extra_scripts = post:scripts/makefontpartition.py` — links `fonts.cpp.o` into a standalone
  `fonts.bin` via `fontlink.ld` and registers the custom target `uploadfonts`
* `board_build.partitions = partition-fonts.csv` is **commented out**, and no such CSV exists in the tree —
  the separate fonts partition is currently not active; `LEGACY_FONTS_IN_CODEBIN 1` keeps fonts in the binary.

Helper scripts in `scripts/`: `esptool.py`, `makeimage.py`, `makefsupdate.py`, `makespiffs`,
`makefontpartition.py`, `uploadfonts.py`, `ttgoconfig`.

### Feature flags (`RX_FSK/features.h`) — current state of this build

| Flag | Value | Effect |
|---|---|---|
| `FEATURE_SONDEHUB` | 0 | SondeHub v2 uplink compiled out |
| `FEATURE_OPENWX` | 1 | OpenWX branding, map links, `openwx.*` config block |
| `FEATURE_MQTT` | 1 | MQTT client |
| `FEATURE_API` | 1 | OpenWX upload API + frequency import |
| `FEATURE_AWTRIX` | 1 | AWTRIX pixel-clock notifications via MQTT |
| `FEATURE_RS92` | 1 | RS92 decoder |
| `FEATURE_MYSONDY` | 1 | MySondy Go v4.1 protocol + serial transport (section 12) |
| `FEATURE_MYSONDY_BLE` | 1 | plus the BLE transport; needs NimBLE-Arduino 1.4.x |
| `LEGACY_FONTS_IN_CODEBIN` | 1 | fonts inside the code image |

Because `FEATURE_SONDEHUB` is 0, `RX_FSK.ino` declares `shclient`, `shImport` and `shImportInterval`
a second time inside the `FEATURE_OPENWX` block — the same identifiers are owned by two different
`#if` branches. `sondeapi_finish_data()` is guarded by `FEATURE_SONDEAPI`, a macro that is **never
defined anywhere in the tree**, so that call is currently dead code.

---

## 4. Runtime structure — three FreeRTOS tasks plus ISRs

```
        ┌─────────────────────┐        rxtask.activate       ┌────────────────────┐
        │  Arduino loopTask   │ ──────────────────────────►  │    sx1278Task      │
        │  setup() / loop()   │                              │  (prio 1, 10k)     │
        │                     │ ◄──────────────────────────  │                    │
        └──────────┬──────────┘   rxtask.receiveResult       └─────────┬──────────┘
                   │              rxtask.receiveSonde                  │
                   │                                                   │ SPI (globalLock)
        display / web / uplinks                                        ▼
                                                              ┌────────────────────┐
        ┌─────────────────────┐   gpsPos (global struct)      │  SX1278FSK driver  │
        │      gpsTask        │ ────────────────────────────► │  SX1276/78 chip    │
        │  (prio 1, 5k)       │                               └────────────────────┘
        └─────────────────────┘
```

* **`sx1278Task`** (`RX_FSK.ino:1664`, created in `setup()` with 10 000 byte stack, priority 1) owns all
  SX1278 interaction. Its loop: if `rxtask.activate >= 128` switch to decoder mode for sonde
  `activate & 0x7F` and call `sonde.setup()`; otherwise adopt the requested main state. When in
  `ST_DECODER` it calls `sonde.receive()` repeatedly with a 20 ms delay.
* **`gpsTask`** (`RX_FSK.ino:1544`, created by `initGPS()`, 5 000 byte stack, priority 1) reads NMEA from
  `Serial2` through `MicroNMEA` and fills the global `struct GpsPos gpsPos`. It is only created when
  `config.gps_rxd >= 0`. If `config.gps_txd >= 0` and a `/GPSRESET` file exists in SPIFFS, the task
  performs a u-blox baud-rate probe (115200/38400/19200 → 9600) and a factory reset first.
* **Arduino `loopTask`** runs `loop()`, which is a switch over `mainState`
  (`ST_DECODER`, `ST_SPECTRUM`, `ST_WIFISCAN`, `ST_UPDATE`, `ST_TOUCHCALIB`) plus
  `loopWifiBackground()` and the periodic MQTT uptime publish.
* **ISRs / timers**: `buttonISR`/`button2ISR` (GPIO CHANGE, `IRAM_ATTR`), `touchISR`/`touchISR2`,
  an AXP192 PMU interrupt on GPIO35, and two `Ticker` instances (`ticker` for touch polling,
  `ledFlasher` for the status LED). ISRs use `my_millis()`, a local `IRAM_ATTR` millisecond counter
  built on `divs10`/`divs1000` to avoid calling flash-resident code.
* **Locking**: `globalLock` is a mutex created in `SX1278FSK.cpp:885` and shared with `Display.cpp`
  (`SPI_MUTEX_LOCK/UNLOCK`) — the radio and the SPI display arbitrate the same bus through it.
  `axpSemaphore` guards AXP192 I²C access.

### The `RXTask` handshake

`struct st_RXTask` (`src/Sonde.h`) is the entire inter-task contract, a plain global with no mutex:

```c
int      activate;        // main → RX: >=128 means ACT_SONDE(n); -1 = consumed
int      mainState;       // RX → main
int      currentSonde;    // RX → main
uint16_t receiveResult;   // RX → main, 0xFFFF = "not ready"
uint16_t receiveSonde;    // RX → main, index the result belongs to
```

`Sonde::waitRXcomplete()` polls `receiveResult` in 50 ms steps with a 3 s ceiling; `enterMode()` spins
on `rxtask.activate` with `delay(10)` until the RX task clears it. `Sonde::receive()` contains an
explicit `// race condition here. maybe better use mutex. TODO`.

---

## 5. Central data model — `src/Sonde.h`

Two structures carry everything:

* **`SondeData d`** — decoded payload: `id[10]`, `ser[12]`, `typestr[5]`, `subtype`, `lat/lon/alt`,
  `vs/hs/dir`, `sats`, `validPos` bitmask, `time`, `frame`, `vframe`, RS41 kill timers
  (`launchKT/burstKT/countKT/crefKT`), `temperature`, `tempRHSensor`, `relativeHumidity`,
  `pressure`, `batteryVoltage`.
* **`SondeInfo`** — one scan-list entry: static part (`active`, `type`, `freq`, `launchsite[18]`),
  decoder state (`rssi`, `afc`, `rxStat[20]` ring of the last results, `rxStart`, `norxStart`,
  `viewStart`, `lastState`), the `SondeData d`, and a `void *extra` pointer used by RS41 for
  calibration subframe data.

Validity is expressed as bit flags on `validPos`: `VALIDPOS` (0x03), `VALIDALT` (0x04), `VALIDVS`,
`VALIDHS`, `VALIDDIR`, `VALIDSATS`; bit 0x80 means "position is old". Unset floats are `NAN`
(`clearAllData()`), which every consumer has to re-check with `isnan()`.

`MAXSONDE` is 50. `sondeList` is a single `malloc((MAXSONDE+1) * sizeof(SondeInfo))` block, moved to the
heap explicitly to keep `.bss` small. `config.maxsonde` (default 15, clamped to `MAXSONDE`) limits how
many entries the scanner walks.

**`RDZConfig`** is one flat struct holding hardware pins, display selection, receiver parameters, and
every uplink's credentials (`st_feedinfo` ×2, `st_kisstnc`, `st_mqtt`, `st_iot`, `st_openwx`,
`st_sondeapi`, `st_sondehub`, `st_cm`). It is exposed to the web UI through `config_list[]`, a
name→(type, pointer) table defined **in `RX_FSK.ino`** (line 650, `N_CONFIG` entries) — so adding a
config field means touching `Sonde.h`, `Sonde.cpp` defaults, `RX_FSK.ino`'s table, and `data/cfg.js`.

### Board autodetection

`Sonde::defaultConfig()` samples the GPIO levels captured at boot into `initlevels[]` and builds a
7-bit **fingerprint** from pins 4, 12, 16, 17, 21, 22, 23. Known values are listed in
`fingerprintValue[]` / `fingerprintText[]`: TTGO LoRa v1, TTGO LORA32 v2.1_1.6, Heltec v1/v2,
T-Beam v0.7 / v1.0 / v1.1 (each in OLED and SPI-TFT variants). An I²C probe for `0x51` (BM8563 RTC)
distinguishes an M5Stack Core2 from a T-Beam; a probe for `0x3c` decides OLED vs. large TFT. The result
sets pins, `disptype`, and `screenfile` — all of which `config.txt` may then override.

---

## 6. RF layer

`SX1278FSK` is a thin register-level driver: `ON/OFF`, `setFSK`, `setBitrate`, `setRxBandwidth`,
`setAFCBandwidth`, `setFrequency`, `setLNAGain`, `setRxConf`, `setSyncConf`, `setPreambleDetect`,
`setPacketConfig`, `setPayloadLength`, `getRSSI`, `getFEI`, `getAFC`, and the blocking
`receivePacketTimeout(wait, data)`. It takes the shared SPI mutex in `setup(globalLock)`.

Each decoder's `setup(frequency)` programs the chip for its own modulation. RS41 is representative
(`RS41::setup`): FSK, 4800 bit/s, AFC BW `config.rs41.agcbw` (default 12500 Hz), RX BW
`config.rs41.rxbw` (default 6300 Hz), `setRxConf(0x1E)` (auto-AFC + auto-AGC + preamble trigger),
an 8-byte sync word `08 6D 53 88 44 69 48 1F`, `setPreambleDetect(0xA8)`, packet config `(0x08, 0x40)`
= fixed length, no Manchester, no CRC, no address filter. `RS41::receive()` then reads a fixed-length
payload with a 1000 ms timeout, bit-reverses every byte, XORs with the 64-byte `scramble` table and
hands the buffer to `decode41()`. Per-type bandwidths live in `st_rs41config`, `st_rs92config`,
`st_dfmconfig`, `st_m10m20config`, `st_mp3hconfig`.

Error correction: RS41/RS92 use Reed-Solomon (`rsc.cpp`, `rsc_decode.cpp`, `use_ecc` flag);
DFM and RS92 additionally carry extended-Hamming(8,4) tables (`H[4][8]`, `He[8]`) and deinterleaving
directly inside their classes — three near-identical copies of the same tables exist in
`DFM.h`, `RS92.h` and (inside `#if 0`) `M10M20.h`.

**Spectrum scan** (`Scanner::scan`, `ST_SPECTRUM`) bypasses the packet engine: it enables `FastHopOn`,
writes `REG_FRF_*` directly per channel, waits `TS_HOP + TS_RSSI`, reads `REG_RSSI_VALUE_FSK`, and
repeats the sweep three times taking the per-bin maximum (to catch the RS41 duty cycle). The peak is
low-pass filtered asymmetrically (0.75/0.25 depending on direction) into `peakf`. Sweep geometry
differs per display (`scanLCD`, `scanTFT`, `scan934x`).

**RS92 extras**: `geteph.cpp` downloads a gzipped RINEX broadcast ephemeris
(default `gssc.esa.int/gnss/data/daily/%1$04d/brdc/brdc%2$03d0.%3$02dn.gz`, overridable via
`config.ephftp`) so `rs92gps.cpp` + `nav_gps_vel.cpp` can solve a position from raw pseudoranges.
This is by far the heaviest single subsystem (≈2.9k lines) and is only used by one sonde type.

---

## 7. Decoding dispatch

All five decoders expose the same informal interface — `setup(freq)`, `receive()`, `waitRXcomplete()` —
but there is **no common base class**; `Sonde::setup()`, `Sonde::receive()` and
`Sonde::waitRXcomplete()` each contain a hand-written `switch (type)` over the concrete singletons
`rs41`, `rs92`, `dfm`, `m10m20`, `mp3h`. Adding a sonde type means editing three switches plus the
type tables in `Sonde.cpp` and `RX_FSK.ino`.

`receive()` returns an `RxResult` (`RX_OK`, `RX_TIMEOUT`, `RX_ERROR`, `RX_UNKNOWN`, `RX_NOPOS`), which
is pushed into the `rxStat[]` ring buffer for the on-screen quality bar and drives the RX/no-RX timers.
The sentinel `RX_UPDATERSSI` (0xFFFE) lets a decoder ask the main loop for an RSSI-only display refresh.

`Sonde::receive()` also merges keypad and timer events into the result word: the low byte is the
`RxResult`, the high byte is the resolved **action** — so one 16-bit value crosses the task boundary
carrying two unrelated meanings.

---

## 8. Display layer

Two-level design:

1. **`RawDisplay`** — abstract interface (`begin`, `clear`, `setFont`, `getDispSize`, `drawString`,
   `drawTile`, `drawTriangle`, `drawBitmap`, `welcome`, `drawIP`, `drawQS`).
   Implementations: `U8x8Display` (SSD1306/SH1106 via U8g2) and `ILI9225Display`
   (ILI9225/ILI9341/ILI9342 via `Arduino_GFX`). `disptype` selects: 0/2 = OLED, 1 = ILI9225,
   3 = ILI9341, 4 = ILI9342. `TFT22_ILI9225.cpp` is a second, older TFT driver still in the tree.
2. **`Display`** — a data-driven layout engine. A screen is a `DispInfo` = array of `DispEntry`
   `{y, x, fmt, width, fg, bg, func, extra}` plus an `actions[]` table and three `timeouts[]`.
   `func` points at one of the static drawers: `drawLat`, `drawLon`, `drawAlt`, `drawHS`, `drawVS`,
   `drawID`, `drawRSSI`, `drawQS`, `drawType`, `drawFreq`, `drawAFC`, `drawIP`, `drawSite`,
   `drawTelemetry`, `drawKilltimer`, `drawGPS`, `drawText`, `drawBatt`.

`Display::initFromFile(index)` parses `/screens<N>.txt` from SPIFFS at runtime.
`getScreenIndex(0)` auto-selects: OLED → `screens1.txt`; ILI9225 → 2 (landscape) / 3 (portrait);
ILI9341/9342 → 4 / 5. The file format (documented in the header of `data/screens.txt`) is
`@<label>` per screen, then `line,column[,width]=<element>` entries plus the directives
`timer=`, `key1action=`, `key2action=`, `timeaction=`, `fonts=`, `scale=` and `color=`
(`MAXSCREENS` = 20; `DispInfo.usegps` exists but is currently hard-set to "all" rather than parsed). Element letters: `F` freq, `L` lat, `O` lon,
`A` alt, `H` horizontal speed, `V` vertical speed, `I` ID, `Q` quality bar, `T` type, `C` AFC,
`N` IP, `S` scan-list info, `K` RS41 kill timers, `M` telemetry, `G` GPS values / compass rose,
`R` RSSI, `B` battery. Layout memory is `malloc`'d per screen (`MAXSCREENS`) and swapped in by
`replaceLayouts()`; `forceReloadScreenConfig` triggers a re-parse from the main loop.

`config.display[30]` lists which screen indices are reachable: entry 0 is the scanner screen,
entry 1 the default receiver screen, further entries alternative views (default `display=1,2,5`).

---

## 9. Event and action state machine

Input events (`enum Events`): `EVT_KEY1SHORT/DOUBLE/MID/LONG`, `EVT_KEY2*`, plus three timer events
`EVT_VIEWTO`, `EVT_RXTO`, `EVT_NORXTO`. Buttons and capacitive touch produce the same four
press classes; `checkTouchButton`/`checkTouchStatus` run from a `Ticker`, and the AXP192 PEK
short/long press is mapped to button 2 when `button2_axp` is set.

Each screen maps every event to an **action** byte (`src/Sonde.h`):

```
0..49          ACT_DISPLAY(n)        switch to screen n
61             ACT_DISPLAY_WIFI
62             ACT_DISPLAY_SPECTRUM
63             ACT_DISPLAY_DEFAULT
64             ACT_DISPLAY_NEXT
65 / 66        ACT_NEXTSONDE / ACT_PREVSONDE   (PREV is not implemented; falls back to NEXT)
64+n           ACT_ADDFREQ(n)
128+n          ACT_SONDE(n)
255            ACT_NONE
```

`Sonde::timeoutEvent()` compares `millis()` against `viewStart`/`rxStart`/`norxStart` and the screen's
three timeouts. `Sonde::updateState()` resolves the action: display changes are applied immediately
(`disp.setLayout`), sonde changes go back to the RX task via `rxtask.activate`, and mode changes
(`ST_SPECTRUM`, `ST_WIFISCAN`) are returned to `loopDecoder()` which calls `enterMode()`.

Note that the action ranges overlap by construction: `ACT_ADDFREQ(n) = n+64` shares its numeric space
with `ACT_DISPLAY_NEXT` (64), `ACT_NEXTSONDE` (65) and `ACT_PREVSONDE` (66), and the dispatch code
disambiguates with the ad-hoc test `(action > 64 && action < 128)`.

---

## 10. Configuration and the SPIFFS image

`RX_FSK/data/` is flashed as a SPIFFS filesystem and is both the web UI and the runtime config store:

| File | Role |
|---|---|
| `config.txt` | key=value settings, parsed by `Sonde::setConfig()` against `config_list[]` |
| `qrg.txt` | scan list: `freq type active launchsite`, read by `setupChannelList()` |
| `networks.txt` | WiFi SSID/passphrase pairs (**contains live credentials in this checkout**) |
| `screens1..5.txt`, `screens.txt` | display layout definitions (`screens.txt` is the documented reference) |
| `index.html`, `style.css`, `cfg.js`, `rdz.js`, `openwx.js`, `owxapi.js` | web UI |
| `livemap.html`, `livemap.js` | local live map |
| `upd.html` | OTA update page |
| `GPSRESET` | presence triggers the u-blox factory reset in `initGPS()` |

Config precedence: compiled defaults → GPIO-fingerprint autodetect → `config.txt` → web UI POST
(`handleConfigPost`, which rewrites `config.txt`) → `checkConfig()` clamping (e.g. `sondeapi.fiinterval`
forced ≥5 min, `fimaxdist` capped at 199 km, with several magic sentinel values such as 1111 and -1).

---

## 11. Networking

`enableNetwork()` starts, depending on `config.wifi` (1 = client, 2 = AP, 3 = client with AP fallback):

* **AsyncWebServer on port 80** (`SetupAsyncServer`), routes: `/`, `/index.html`, `/qrg.html`,
  `/wifi.html`, `/map.html`, `/config.html`, `/status.html`, `/control.html`, `/update.html`,
  `/edit.html`, `/file` (GET/POST upload), `/live.json`, `/livemap.html`, `/live.kml`, `/dynamic.kml`,
  `*.gpx` via `onNotFound`, and a SPIFFS fallback for anything else. HTML for the forms is generated
  in C into one shared static buffer `char message[10240*4 - 2048]` — the code comments that overflow
  is *not* checked.
* **mDNS** under `config.mdnsname` (default `rdzsonde`).
* **LiveMap** at `/livemap.html`: Leaflet map fed by `/live.json` (1 s polling), with an
  optional MQTT-over-WebSocket feed for sondes received elsewhere. `/live.json` carries the
  tuned channel (`sonde`), the receiver position (`gps`), device status (`rx`) and every active
  channel (`sondes`).
* **NTP** against `pool.ntp.org`, UTC, no DST offset.
* **rdz JSON server** on TCP 14570 (`rdzserver`) for the companion Android app; it is bidirectional —
  incoming JSON is fed to `parseGpsJson()` so the phone can supply the receiver's GPS position.
  Both servers are announced via mDNS unconditionally but only `begin()`-ed when
  `config.kisstnc.active` is set — one flag gates two unrelated services.
* **BLE takeover**: when `mysondy.ble` is set, everything above is shut down again after
  `mysondy.bledelay` seconds by `shutdownNetworkForBle()` and BLE starts in its place —
  the two do not fit in RAM together. See section 12.
* **OTA**: `execOTA()` (state `ST_UPDATE`) pulls a `.bin` over plain HTTP from
  `ttgo.dl2mf.de` with prefix `/master/` or `/devel/` and streams it into `Update`.

### Uplink paths for decoded frames (all driven from `loopDecoder()`)

| Path | Guard | Notes |
|---|---|---|
| rdz JSON | `rdzclient.connected()` | ~1 KB `snprintf` of the full `SondeData` + GPS |
| MQTT | `FEATURE_MQTT && mqttEnabled` | topics `<prefix>data` and `<prefix>uptime`, QoS 1, retained |
| AWTRIX | `FEATURE_AWTRIX` | `<iot_prefix>notify`, throttled to 30 s, only below `iot.info_alt` |
| OpenWX API | `FEATURE_API && sondeapi.active` | `FEATURE_API.cpp`, chunked HTTP POST state machine |
| SondeHub v2 | `FEATURE_SONDEHUB` | present but compiled out |

Position reporting mode for the HTTP uplinks:
`SH_LOC_OFF / SH_LOC_FIXED / SH_LOC_CHASE / SH_LOC_AUTO`, where AUTO switches to chase once the GPS fix
is more than `MIN_LOC_AUTO_DIST` (200 m) from the configured fixed position.

**Frequency import**: `ShFreqImport` is a character-by-character streaming JSON parser
(`enum ImportState` with 15 states) that consumes the API reply without buffering it and rewrites the
scan list in place (`populate()` / `cleanup()`), respecting `fiinterval`, `fimaxdist`, `fimaxage`.
Both `FEATURE_API.cpp` and `FEATURE_SONDEHUB.cpp` implement the same
`reply_handler / send_fimport / send_data / send_header / send_next / send_last / finish_data`
sequence with a five-state connection machine
(`SH_DISCONNECTED → SH_CONNECTING → SH_CONN_IDLE → SH_CONN_APPENDING → SH_CONN_WAITACK`) — the API
version is a documented fork of the SondeHub one, and the two files are largely parallel code.

---

## 12. MySondy Go v4.1 interop

The receiver speaks the protocol of Mirko Dalmonte's **MySondy GO** firmware, so the Android
apps **MySondy GO** and **Trova la Sonda** can drive it. Two transports carry the same protocol:
the USB serial port and BLE.

### Files

| File | Contents |
|---|---|
| `src/MySondy.h` | protocol API, `struct MySondyRx`, `MYSONDY_VER`, transport prototypes |
| `src/MySondy.cpp` | protocol core (`mysondyStatusLine`, `mysondySettingsLine`, `mysondyCommand`, `mysondyFeed`) plus the serial transport |
| `src/MySondyBLE.cpp` | the BLE transport, behind `FEATURE_MYSONDY_BLE`, on NimBLE-Arduino 1.4.x |

The core is transport-independent; each transport owns a `MySondyRx` framing buffer, because the
API document says serial and BLE "can work simultaneously or singly" and the two run on
different tasks.

### The GATT table — do not reorder these

The three UUIDs were read out of the official `MySondyGO.bin` (v4.1-build45), where they sit
beside the `@BleSerial` task name. **Which of them is the service was then established on real
hardware** — a TTGO flashed with MySondyGO 3.10 and inspected with nRF Connect:

| Role | UUID | Properties |
|---|---|---|
| **Service** | `53797269-614d-6972-6b6f-44616c6d6f6e` | primary |
| RX (app → receiver) | `53797268-614d-6972-6b6f-44616c6d6f7e` | WRITE, WRITE_NR |
| TX (receiver → app) | `53797267-614d-6972-6b6f-44616c6d6f8e` | NOTIFY, READ, WRITE_NR |

They are vanity UUIDs — the hex spells `SyrgaMirkoDalmo` — so nothing but this firmware family
uses them. In the image the three strings appear in the order `69, 68, 67`, and **that is the
declaration order: service, RX, TX.** Reading it as reversed order makes `…6f8e` the service and
`…6f6e` the TX characteristic, which is wrong and costs a long afternoon: the apps connect,
find no service with the UUID they want, and close the link without issuing a single ATT
request. nRF Connect does not notice, because it enumerates whatever is present instead of
looking for one UUID — so it is useless as a control for this particular mistake.

`mysondy.nus=1` adds a Nordic UART service carrying the same bytes, for watching the stream from
a generic BLE terminal. Off by default: the real receiver has no such service.

### Device name

`MySondyGO-%04X%08X` over `ESP.getEfuseMac()` — the template is in the original image, and the
apps expect that shape. The call sign is a protocol field (`MYCALL`), not the BLE name.
`mysondy.blegen` XORs the chip id to produce a different static random address, for the case
where a phone is serving a stale cached GATT table (Android caches per address and cannot
invalidate it for an unbonded peer; Bluetooth off/on does not clear it).

### Notifications must be chunked

One notification carries `MTU − 3` bytes, and the MTU exchange is the *client's* to start —
neither app nor nRF Connect reliably does it, so the link often stays at the default MTU of 23
and a notification holds 20 bytes. A telemetry line is about 100. `sendLine()` therefore splits
each line across consecutive notifications sized to the MTU actually in force, with a short delay
between them; the `/o\r\n` terminator is what lets the app reassemble them, which is presumably
why the protocol has one. The real MySondyGO receiver behaves the same way.

The receiver does **not** start an MTU exchange of its own and does not restart advertising
inside `onConnect()` — a client running its own exchange then has two ATT transactions on one
bearer.

### The two settings replies differ

`mysondySettingsLine(buf, n, serial)`. The `3/…` answer to the `?` command carries **21 fields
over BLE and 25 over serial** (the serial one adds `LCDON/BLUON/COM/BAUD`). Handing a BLE client
the serial variant makes its settings read hang. `MySondyRx::serial` records which transport a
frame arrived on and the flag follows it through `mysondyCommand()`.

Field hygiene the spec requires and this receiver's config does not naturally provide: **no pin
field may be negative** — `0` means "not installed" and hides the icon, while this firmware
stores `-1` for an absent LED or battery divider (`pinOrNone()`) — and **`MYCALL` is at most 8
characters**, while `config.mysondy.call` holds 9.

### Configuration

| Key | Default | Meaning |
|---|---|---|
| `mysondy.active` | 0 | protocol on the USB port at 9600 8N1; **stops all serial debug output** (UART0 is ended and UART1 remapped to GPIO1/3) |
| `mysondy.ble` | 0 | serve the protocol over BLE |
| `mysondy.nus` | 0 | additionally expose a Nordic UART service (debugging) |
| `mysondy.blegen` | 0 | bump to advertise a fresh static random address |
| `mysondy.bledelay` | 120 | seconds the network keeps running before BLE takes over |
| `mysondy.call` | — | `MYCALL`, max 8 characters |

### BLE and WiFi do not fit together

Measured on this build: static DRAM is 102,536 B without BLE and 112,560 B with it, and the
Bluetooth controller DRAM that `mysondyBleReleaseUnusedMemory()` hands back when BLE is off is a
further 36,992 B — so **BLE costs about 47 kB of heap**. With WiFi, the async web server and MQTT
all up, free heap during decoding ran at 9–18 kB, and both the WebUI and the BLE stack began
failing allocations.

So BLE does not start at boot. `mysondyBleTakeover()` runs from `loop()`: the WebUI, MQTT and
WiFi stay up for `mysondy.bledelay` seconds — long enough to open the WebUI and set
`mysondy.ble=0` again if this was a mistake — then `shutdownNetworkForBle()` (`WifiMgr.cpp`)
stops the web server, `rdzserver` and MQTT, clears `config.wifi` in RAM so the reconnect state
machine stays out, powers WiFi down, and BLE starts with the heap to itself. Measured on
hardware: **heap 5,176 → 60,272 B**, with 40,156 B still free after NimBLE is up. A reboot
restores the network, because `config.wifi` is only cleared in memory.

The original firmware uses full Bluedroid (its image references `bluedroid/…`, including
`btc_spp.c` and `rfcomm/port_api.c` — it offers Bluetooth Classic as well as BLE). Porting to
Bluedroid is not an option here: it needs several times the heap this receiver has.

### Command handling

`mysondyFeed()` frames bytes between `o{` and `}o` and dispatches to `mysondyCommand()`, which
splits on `/` so `o{f=404.35/tipo=1}o` works. A frequency command does not touch the receiver
from the calling task — BLE writes arrive on the NimBLE host task — but sets `pendingPin`, which
`mysondyLoop()` applies from the main loop; `mysondyPinned` then suppresses the scan advance in
`Sonde::receive()`. BLE replies are queued for `loopTask` rather than sent from the callback, so
the chunk loop's delays never stall the NimBLE host task.

---

## 13. Observations relevant to the rework

Structural, not stylistic — these are the places where the current shape will resist change:

1. ~~**`RX_FSK.ino` is the god module.**~~ **Addressed 2026-08-29.** The sketch is now 1038 lines
   holding only `setup()`, `loop()`, the mode state machine, `sx1278Task`, `loopDecoder`,
   `loopSpectrum` and the board I2C scan. The HTTP layer, WiFi handling, OTA, GPS, input and both
   uplinks live in their own modules. Modules still reach back into the sketch via `extern` for a
   handful of shared objects (`udp`, `tncserver`, `rdzserver`, `tcpclient`, `axp`, `pmu_irq`,
   `client`, `currentDisplay`, `forceReloadScreenConfig`) - a later pass should give those owners.
2. **No decoder abstraction.** Five singletons and three parallel `switch` statements; the shared
   Hamming/interleaving code is copy-pasted into three headers.
3. **Unsynchronised cross-task state.** `RXTask` is polled with `delay()` loops and carries an
   acknowledged race (`// race condition here` in `Sonde.cpp`). Actions and RX results share one
   `uint16_t`.
4. **Config is triplicated.** `RDZConfig` fields, `config_list[]` in the `.ino`, and `cfg.js` in SPIFFS
   must be kept in sync by hand; `checkConfig()` encodes business rules as magic numbers.
5. **Dead and duplicated code.** Partly addressed. `src/FEATURE_API.cpp` and
   `src/FEATURE_SONDEHUB.cpp` used to be stale copies that never compiled (neither included
   `features.h`, so the feature macros evaluated to 0 and both translation units were empty) while
   the live code sat in the sketch; they now hold the live implementations and are compiled.
   Still open: `FEATURE_SONDEAPI` is referenced at one call site but defined nowhere; `shclient` &co.
   are declared in two `#if` branches; `TFT22_ILI9225.cpp` (1419 lines) coexists with the
   `Arduino_GFX` back end; four `.bak`/debug files sit in `src/`; `Sonde.cpp` declares
   `int handlePMUirq()` while the definition returns `void` (links only because C++ name mangling
   ignores the return type).
6. **Unbounded string building.** All web forms are `sprintf`'d into one ~39 KB buffer (now
   `MESSAGE_BUFSZ` in `WebUI.cpp`) with an explicit "not checked" comment; several uplink builders
   use fixed 1 KB stack buffers.
7. **Single build target.** One PlatformIO environment for six board families that are separated only at
   runtime by a GPIO fingerprint; the fonts-partition path is half-wired (script present, partition CSV
   missing and commented out).
8. **Secrets in the repo.** `data/networks.txt` holds a real SSID and passphrase; OTA is plain HTTP with
   no signature check.
9. **RS92 dominance.** ~2.9k lines (`rs92gps` + `nav_gps_vel`) plus a network ephemeris download serve a
   single, increasingly rare sonde type — a natural candidate for optional/pluggable inclusion.

---

## 14. Rework log

| Date | Change | Verified |
|---|---|---|
| 2026-08-29 | `MESSAGE_BUFSZ` makes the web form buffer size overridable at build time | build |
| 2026-08-29 | GPS/NMEA task -> `src/GPSTask` | build |
| 2026-08-29 | button/touch input -> `src/InputKeys` | build |
| 2026-08-29 | OTA update -> `src/OTAUpdate`, `MainState` enum -> `src/MainState.h` | build |
| 2026-08-29 | OpenWX upload API -> `src/FEATURE_API` (file was previously dead), `src/Uplink.h` added | build |
| 2026-08-29 | SondeHub v2 uplink -> `src/FEATURE_SONDEHUB` (file was previously dead), `src/WifiState.h` added | build, both FEATURE_SONDEHUB settings |
| 2026-08-29 | web interface -> `src/WebIf` (later renamed `WebUI`), `src/VersionInfo.h` added | build, both FEATURE_SONDEHUB settings |
| 2026-08-29 | WiFi station/AP handling -> `src/WifiMgr` | build, both FEATURE_SONDEHUB settings |
| 2026-08-29 | APRS station beacon -> `src/aprs` | build |
| 2026-08-29 | `src/WebIf` renamed to `src/WebUI` | build |
| 2026-08-29 | Chasemapper support removed | build |
| 2026-08-29 | all APRS support removed (aprs.*, AXUDP, KISS, APRS-IS, beacon, config keys) | build, both FEATURE_SONDEHUB settings |
| 2026-08-29 | livemap rebuilt in the OpenWX status-page style; `live.json` extended with `rx` and `sondes` | build, node --check, id cross-check |
| 2026-08-30 | `welcome()` on both displays shows the OpenWXTTGO logo and the version id only; `COL_OPENWX` (0x4D3F) added in `Display.cpp` | build |
| 2026-08-30 | boot logo split into Open/WX/WiFi glyph/TTGO; `ILI9225Display::drawWifi()` draws the glyph from arcs, `U8x8Display::drawCentered()` and a 16x16 tile pair do the same on the OLED; `centredText()` word-wraps the credit rows and drops to Picopixel if they do not fit | build, font-metric simulation for 176x220 and 220x176 |
| 2026-08-30 | `createWIFIForm()` rebuilt in the OpenWXSDR CI (card, AP badge, header save button); `htmlattr()` escapes SSID/password into the value attributes | build |
| 2026-08-30 | `style.css`: `html:has(body.owx-page)` neutralises the legacy `display:inline-block` root box so all cards share one width; `.ctlgrid.ctlone` lets Reboot span its card; `.owx-note`, `.owx-wifi` added | build |
| 2026-08-30 | dead files removed: `Display.h.bak`, `M10M20.cpp.bak`, `mqtt.cpp.bak`, `ShFreqImport_dbg.txt`, `autodetect-infos`, `library.json`, `TFT22_ILI9225.cpp/.h` (superseded by Arduino_GFX, referenced by nothing) | build |
| 2026-08-30 | `src/ShFreqImport` -> `src/import_api`, class `ShFreqImport` -> `ImportAPI`, globals `shImport`/`shImportInterval` -> `apiImport`/`apiImportInterval`; `hostTag()` derives the launchsite prefix from `sondeapi.host` (fixes the `setLabel()` double write that made every entry `@SH_` when both features were on) | build |
| 2026-08-30 | duplicate channel-import loop removed from `FEATURE_SONDEHUB.cpp` (`sondehub_send_fimport()` and the `sondehub.fi*` keys); import runs only in `FEATURE_API.cpp`, with api.opnwx.de / api.v2.sondehub.org / api.wettersonde.net offered in the UI | build |
| 2026-08-30 | config.html rebuilt as an OpenWXSDR modal: 8 tabs (General, Station, Import API, TTGO-SDR, MQTT, Display, Sondehub, Hardware) rendered by `data/cfg.js`; firmware still emits only `cf.set()` lines. Legacy `.active{background:#ccc}` scoped to `.tablinks` — it was colouring Bootstrap's `.tab-pane.active` | build, headless render of all 8 tabs: 74/74 keys reachable, no unknown names, switch round-trip |
| 2026-08-30 | config modal: explicit `.modal-header`/`.modal-footer` padding and gap (Bootstrap keeps those in `--bs-modal-*` variables declared on `.modal`, which this page does not use); `cfClose()` navigates `window.parent` to index.html instead of the iframe, so Close no longer nests the whole interface inside the dialog — calling the parent's `selTab()` from the child is not an option, it clears the src of the very frame running the call | build, headless click test of Close and the X button inside an index.html-shaped shell |
| 2026-08-30 | About rebuilt as an overlay modal in `index.html` + `data/about.js` (EN/DE, OpenWXSDR layout), fed by `/live.json`; `rx.host` and `rx.map` added to that JSON. index.html has no `%PLACEHOLDER%` left and is served statically, so the sequential `%`-pairing hazard is gone from it; `processor()` reduced to `FULLNAMEID` (upd.html) and the dead `/test.html` route dropped | build, headless render of both languages |
| 2026-08-30 | fixed receiver position (`rxlat`/`rxlon`/`rxalt`) moved from the General tab to Station | build, headless check: all 74 keys still reachable |
| 2026-08-30 | livemap scan list rows get `scan-tuned` (#ebf8ff) / `scan-decoding` (#f0fff4), the same colours the dashboard receiver cards use | build, class-assignment unit test over idle/tuned/decoding rows |
| 2026-08-30 | **save regression fixed**: `cfg.js` emitted `step="<n>"` on number inputs, and stored values that do not sit on that grid (`freqofs=-1450` step 100, `sondeapi.fimaxdist=50` step 10) became invalid controls. They live on hidden tab panes, so the browser cannot focus them to show the bubble and cancels the submit with only a console line ("An invalid form control ... is not focusable") - Save appeared to do nothing. Now `step="any"` plus `novalidate` on the form; the firmware's `checkConfig()` remains the authority on ranges | headless: submit blocked before (0 fields), 74 fields posted after |
| 2026-08-30 | save feedback: `createConfigForm(int saved)`, POST renders with `cfsaved=1`; `cfSubmit()` disables the button and shows a spinner while the ESP32 re-renders, then a green confirmation banner above the tabs | build, headless check of both states |
| 2026-08-30 | **critical fixes**: `FEATURE_API.cpp` upload format had 27 specifiers for 26 args (`uploader_callsign` with no argument) - panic on the first uploaded frame; `Sonde.cpp` `display` parse and the `iot.lat*/lon*` config types wrote past their arrays into neighbouring config; `setupWifiList()` had no `MAX_WIFI` bound; `import_api.cpp` parsed a network reply into `id[20]`/`keyword[40]`/`value[40]` unbounded; `sendGPX()` overwrote live decoder data with debug values. New `stationCallsign()` in `Uplink.h` | build (both feature sets), format/arg count check |
| 2026-08-30 | **high fixes**: `sondeTypeStrSH[]` had 7 entries for 8 enum slots and was shifted by `STYPE_API`, so every upload reported the wrong type and MP3H read past the end; `mqtt.cpp` published an uninitialised 1 kB stack buffer for RS92/MP3H (no `batteryVoltage`); `createLiveJson()` reused `jbuf` twice in one `sprintf` so `call` and `host` printed the same string; null checks on `/edit.html` and the QRG POST | build, enum/table alignment check |
| 2026-08-30 | **config load path**: SPIFFS assets cached for a day instead of a minute and the generated page versions them with `version_id`+SPIFFS revision; new `data/cfgbase.css` (4 kB) is loaded before the Bootstrap CDN so the dialog stays usable in AP mode; `configModal()` wrapped in try/catch with a reload link; reboot deferred to `loop()` via `pendingReboot` instead of `ESP.restart()` inside the AsyncTCP callback; serial TX buffer raised to 2 kB so `Serial.print` stops blocking that task | build, headless render with and without Bootstrap: 8 tabs, 76 fields, no errors either way |
| 2026-08-30 | **DFM decoder brought up to upstream dev2**: `posmode` (dat[2] of DAT block 0) selects a second DAT field layout - on those sondes msec/lat/lon/alt/speeds were all read from the wrong offsets (43cb76e); subtype is no longer the raw CFG channel but `enum DFMSubtype`, resolved in `decodeCFG()` once channel 6 arrives, with frame polarity separating DFM17 from DFM09 at max channel 0xA (6cf330b, 93cb068); `killid()` now clears id/ser. `SondeData::subtype` widened to `int16_t` - `int8_t` went negative for unknown channels >= 8. `dfmSubtypeStrSH[16]` replaced by `dfmSubtypeLong[]` in `RX_FSK.ino`, `Uplink.h`, `FEATURE_API.cpp`, `FEATURE_SONDEHUB.cpp` | build (both feature sets), enum/table alignment and validPos coverage check (legacy 0x3F == new 0x3F) |
| 2026-08-30 | upstream single-commit ports: RS41 X-version `\202`/`\203` frames with `rs41date()` and the -18 s UTC/GPS offset, sats moved out of `posrs41()` (b1cbcdd, 0012246); M20 `batteryVoltage` from data[0x26] and the +18 s `vframe` correction (3e31a47); `DEFEPH` without `%n$` positional parameters (unsupported by the ESP32 newlib printf) and on the cddis path (15c5c83); MQTT `rssi` as `%.1f` dBm via `/-2.0`, and the livemap/dashboard JS sign corrected (24bc2b9, d814117); `loopWifiScan()` clips the SSID to the display width and no longer swaps lineskip/colskip (d3c7763) | build |
| 2026-08-30 | not applicable to this fork: a3502c8 (logger.cpp/improv `WiFiUDP`, absent here), 30915c3 (`publishPeak` spectrum message, absent here), 17fda81 (fonts partition; `LEGACY_FONTS_IN_CODEBIN=1` so `allfonts[]` is unreferenced - measured: excluding `fonts.cpp` changes the image by 0 bytes, the linker already drops it) | grep, build size comparison |
| 2026-08-30 | **GPS init fix (cf781c9)**: with `gps_txd >= 0` and no `/GPSRESET` file, `else if (testfile)` was false, so `Serial2.begin()` never ran while `gpsTask` read from it - the GPS produced nothing on any board with a TX pin configured. Now `else` | build, code path traced |
| 2026-08-30 | upstream ports: RS41 humidity clamped to 0..100 so a faulty sonde cannot emit INFINITY into the JSON (e46fc71), `sum = 0` before the second polynomial loop (6816079), `serialok` gate so a frame without a decoded serial no longer reports the previous sonde (20a5d72); `'9'` glyph of the 5x7 IP font (b4c2d54); `tft_rs`/`tft_cs` default to -1 (cf781c9); last GGA/RMC cached in `lastnmea[]` and published as `gps`/`rx.nmea` (b3e08fa); battery voltage as `rx.batt`, both shown in About (cf781c9); duplicate-pin warning in `cfSubmit()` (cf781c9) | build (both feature sets), headless check of the About rows and the duplicate-pin dialog |
| 2026-08-30 | already applied / superseded: 93cb068 and 84ea892 landed with the previous DFM port; ca68143 (`si->sats` before the sats<4 return) is superseded by b1cbcdd, which moved the satellite count out of `posrs41()` entirely. Not applicable: a4744db (AXP2101 - this tree has no `pmu.cpp`, only the AXP192 library), 9c75680 (`rs_msg_len` of the async connector - our sync uplink rebuilds `rs_msg` per call), 7183348 (650-line async connector reorg onto `ConnSondehub`; our uplink already runs from `loop()`) | grep, code inspection |
| 2026-09-01 | `sonde.config.sx1278_sck/miso/mosi` have never actually configured the SPI bus. `setup()` in RX_FSK.ino calls a bare `SPI.begin()` (default VSPI: sck 18, miso 19, mosi 23) before `sx1278.setup()`, and `SPIClass::begin()` in the ESP32 core opens with `if(_spi) { return; }` - so the driver's `SPI.begin(sck, miso, mosi, -1)` was a silent no-op and only `sx1278_ss` ever took effect. `SPI.end()` is now called first. NOTE: this makes config.txt authoritative for the first time, so a board whose sx1278_* values are wrong will change behaviour | core SPI.cpp read directly; build (both feature sets). Whether this is the cause of the current dead radio is UNCONFIRMED - the same code worked on this board at 16:00 | 
| 2026-09-01 | Boot prints `SX1278 chip id (REG_VERSION) = 0x..`; 0x12 is a healthy SX1276/78. Everything downstream of a non-answering chip (`Set frequency to: 0.00`, `RX LNA Gain is -999`, `Setting SX1278 power on FAILED`, an all-zero spectrum) is the same fact repeating, so this one line separates a wiring/power fault from a configuration one | build |
| 2026-09-01 | Radio dead after a SPIFFS upload: `data/config.txt` has never, in any commit, contained `sx1278_ss/miso/mosi/sck` (nor the oled, button, gps or batt pins). Those lived only in the copy on the device, so uploading the SPIFFS image overwrote them and the firmware fell back to the generic ESP32 VSPI pins - the log shows `miso=19, mosi=23, sck=18, ss=5` where the working boot had `mosi=27, sck=5, ss=18`. Symptoms: `Set frequency to: 0.00`, `RX LNA Gain is -999`, `Setting SX1278 power on FAILED`, an all-zero spectrum, and every channel timing out at once. The block is now in the repo's config.txt | values taken from this board's working 16:00 boot log |
| 2026-09-01 | With NimBLE linked (`FEATURE_MYSONDY_BLE=1`) but `mysondy.ble=0`, the ESP32's Bluetooth controller DRAM stays reserved and never reaches the heap: free heap after the web server came up fell from ~73 kB to 23 kB. `mysondyBleReleaseUnusedMemory()` now calls `esp_bt_controller_mem_release(ESP_BT_MODE_BTDM)` before `mysondyBleSetup()` when BLE will not start, and logs the before/after heap. One-way until reboot, which costs nothing since enabling BLE needs a reboot anyway | build (three feature configurations); the heap gain itself is UNVERIFIED - needs the boot log from hardware |
| 2026-09-01 | Flash layout settled: build as **ESP32 Dev Module** with **Huge APP (3MB No OTA/1MB SPIFFS)**. The TTGO LoRa32-OLED entry in the core's boards.txt has no PartitionScheme menu at all and hard-codes `upload.maximum_size=1310720` with `build.partitions=default`, which the BLE build (1407249 bytes) overruns by 7%. Of the twelve stock schemes none fits app >= 1.41 MB, SPIFFS >= 250 kB and OTA together; with OTA dropped, huge_app leaves the app at 44.7% and SPIFFS at 27.2%. The custom two-slot partitions.csv was removed | build (both feature sets) against huge_app.csv |
| 2026-09-01 | `MESSAGE_BUFSZ` default cut from 38912 to 16384. Measured in the sandbox: 38912 overflows `dram0_0_seg` by 448 bytes on its own, before any BLE; 24576 -> 110688 static RAM, 16384 -> 102496, 12288 -> 98400 (deltas track the buffer size exactly). The largest body this firmware produces is the config form at ~5 kB, and the user's QRG form is 1480 bytes at 20 channels | build (both feature sets) |
| 2026-09-01 | `createLiveJson()` had no bounds guard and a fully populated channel runs to ~350 bytes, so at a large `maxsonde` it would have outgrown the smaller buffer. It now stops while a complete entry plus the closing brackets still fit and logs how many channels were omitted, matching the RESERVE pattern in the other builders | build |
| 2026-09-01 | `RX_FSK/src/NimBLEDevice.cpp` and `.h` (untracked copies of the library, dated Nov 2024) deleted with the user's confirmation. The Arduino IDE compiles everything under the sketch's `src/`, so it built them alongside the installed NimBLE-Arduino and every symbol was defined twice | link error resolved at source; `MySondyBLE.cpp` includes `<NimBLEDevice.h>`, which resolves to the installed library |
| 2026-09-01 | `FEATURE_API.cpp`: the trailing partial line was terminated with `rs_msg[cnt + 1] = 0`, leaving `rs_msg[cnt]` as whatever the previous line left there, so `Serial.println()` ran past the data hunting for a terminator. Now `rs_msg[cnt] = 0` | build |
| 2026-09-01 | `sondeTypeName(int)` added and every `sondeTypeStr[...]` index that comes from a SondeInfo routed through it (6 files); `Sonde::si()` bounds-checks `currentSonde` instead of returning a pointer past the array. Both classes produce a garbage `char*` that only faults later inside printf, far from the cause | build (both feature sets). A format/argument audit of all 834 printf-family calls in the tree found no count mismatches |
| 2026-09-01 | UNRESOLVED: boot loop on the OLED board, `LoadProhibited` with `EXCVADDR 0xdbfbeb90` in a frame whose registers hold several rodata string pointers - the signature of a `%s` given a bad pointer. Crash follows the loop header print with no further output, so it is inside `loopDecoder()` before its first Serial output, or in an argument evaluated for that printf. `action2text()` and the qrg.txt type parser were both checked and are safe; `maxsonde` is already clamped to MAXSONDE. Needs the backtrace decoded against the crashing ELF | not reproduced in the sandbox |
| 2026-09-01 | Root cause of the intermittent `/api/spectrum` garbage, found by reading `WebResponses.cpp`: `AsyncBasicResponse::_ack()` does `String out = _content.substring(0, space); _content = _content.substring(space); write(out.c_str(), space);` - neither allocation is checked, so on a tight heap (~72 kB free here) `out` comes back empty and it still writes `space` bytes from that one-byte buffer, putting whatever follows it on the wire. That is exactly the observed body: AsyncTCP inbound request headers, fragments of earlier replies, raw float patterns - and why a reload fixed it. `AsyncAbstractResponse::_ack()` (the chunked path) mallocs its packet buffer, checks it and retries, so it degrades instead of corrupting | all 26 generated bodies moved to `sendBody()`, which copies into a `shared_ptr` owned by the filler lambda (so `message[]` may be rebuilt by the next request mid-transfer) and streams it chunked; filler verified on the host to reproduce bodies byte-for-byte at 1-byte, MSS and varying window sizes |
| 2026-09-01 | `index.html`, `livemap.html` and `dashboard.html` now send `Cache-Control: no-cache`. The versioned assets keep their day-long max-age, but a heuristically cached page shell would go on requesting the old ones | build |
| 2026-09-01 | `src/MySondy.cpp/.h`: MySondy Go v4.1 protocol core plus the serial transport, behind `FEATURE_MYSONDY`. All five line shapes (0/1/2 status, 3 settings in its BLE and serial forms) were checked field-by-field against the API document on the host; the `o{...}o` framing was tested against every example in the spec plus malformed input, split writes and a 5000-byte flood | build (all three feature sets); flash 1426465 -> 1433549 (+7084), static RAM 109664 -> 110688 (+1024). With `FEATURE_MYSONDY 0` the flash figure returns exactly to baseline |
| 2026-09-01 | The serial transport takes the USB port: `Serial.end()` detaches GPIO1/GPIO3 and sets the port handle to NULL, and `uartWrite`/`uartWriteBuf` return immediately on a NULL handle - so all 834 `Serial.print*` sites in the firmware fall silent at the driver level with no call-site changes. UART1 is then remapped onto those same pins at 9600 8N1 | verified by reading `HardwareSerial::end()` and `esp32-hal-uart.c` in the Arduino core |
| 2026-09-01 | A MySondy frequency command pins the receiver: the channel is written to a slot past `nSonde` so it never overwrites a qrg.txt entry, `Sonde::receive()` suppresses the timeout-driven channel advance while `mysondyPinned` is set, and a real keypress still gets through. The pin is recorded and applied from `mysondyLoop()` on the main loop task, because BLE writes arrive on the NimBLE host task | build |
| 2026-09-01 | `src/MySondyBLE.cpp`: Nordic UART transport behind `FEATURE_MYSONDY_BLE`, written against NimBLE-Arduino and shipped **off**. It could not be compiled here - GitHub is unreachable from this session, so the library could not be fetched. Bluedroid, the stack bundled with the core, was measured instead: +716932 bytes of flash, 109% of the app partition, does not link. `mysondyBleSetup()` refuses to start below 60 kB free heap rather than failing an allocation mid-flight | Bluedroid figure measured; NimBLE UNBUILT |
| 2026-09-01 | Each transport owns a `MySondyRx` framing buffer rather than sharing one, because the API document says serial and BLE may be connected simultaneously and their callbacks run on different tasks | build |
| 2026-09-01 | `display=` in the shipped configs was `1,2,5`, but the list holds layout numbers and entry 0 is the screen the receiver returns to. In every screens file layout 0 is the Scanner and 1 the main receiver view, so `1,2,5` made MainTFT the "scanner" and PeilungTFT (the two-circle direction screen) the receiver. `ACT_DISPLAY(0)` and `ACT_DISPLAY_SCANNER` are both 0, so the double keypress and the No-RX timeout resolve through `config.display[0]`; MainTFT's `timer=-1,-1,N` gives a 20 s dwell where ScannerTFT's `timer=-1,0,0` cycles channels immediately, which is why it looked like scanning never resumed. Changed to `0,1,2,3,4` (upstream's value) in config.txt, config_TFT.txt and config_OLED.txt | layout order read from all four screens files and cross-checked against the allocation order in the user's boot log; action letters and timer units read from the screens parser |
| 2026-09-01 | setup() now prints which layout each `config.display[]` entry resolves to, with its label and rx/norx timers, and flags an out-of-range index | build (both feature sets) |
| 2026-09-01 | Sidebar "Last known positions" renamed "Recently received" and rendered as full tiles matching the active ones: frequency, climb, horizontal speed, altitude, frame count, last position (the position spans the grid row, `.data-item.wide`). `StoredSonde` gained `vs`/`hs`, `sondeStoreUpdate()` two more arguments, `/lastsondes.txt` two more columns and `/api/lastsondes` `climb`/`speed`. The loader accepts the old 8-column layout (`sscanf` >= 7 fields) so an upgrade keeps the stored landings rather than discarding them | build (both feature sets); tile renderer run standalone against the two entries from the user's screenshot plus a pre-upgrade row, field order and units checked |
| 2026-09-01 | Each recently-received entry now gets its own grey pin on the map with a popup carrying the tile values plus range and bearing; markers are added, moved and removed by `syncStoredMarkers()` keyed on serial, and only touched when position, time or frame count changed | build |
| 2026-09-01 | Three-dot tile menu was unusable: the sidebar was rebuilt twice a second (a 1 s timer plus `poll()`'s own call) and the menu lives inside that HTML. The duplicate timer is gone, list rebuilds are deferred while a menu is open and run once on close, the stored list skips identical HTML, and `upsertSonde()` only touches the marker, popup and tooltip when the frame actually changed - `live.json` repeats the last frame on every poll while nothing is being received | build |
| 2026-09-01 | `live.json` publishes `speed` as `SondeInfo.hs`, which `RS41.cpp` sets in m/s (it prints `hs*3.6` for its own km/h line); the map sidebar and tooltip labelled that value km/h without converting. Both now multiply by 3.6 | build |
| 2026-09-01 | `livemap.html` referenced `livemap.js` with no version query while the route sends `Cache-Control: max-age=86400`, so a browser could serve the previous script for a day after a SPIFFS upload. The tag now carries `?v=` | build |
| 2026-09-01 | `Display::drawGPS()` case `'0'` (direction circle) built a `size*size` RGB565 bitmap - 24642 bytes at the default 111 px - and malloc'd it on every redraw without checking the result. When the allocation failed the zeroing loop wrote to address 0 and the board panicked (`StoreProhibited`, `EXCVADDR 0x00000000`, `A4=0x6f`=111, `LCOUNT=0x3020`=12320). Adding the NULL check stopped the crash but the circle then never drew at all: with WiFi and MQTT up, free heap sits near 77 kB but no contiguous 24 kB block exists. Rewritten to render by scanline into a `size x 8` band buffer (1776 bytes), allocated once per size and blitted band by band - same pixels, no large allocation | build (both feature sets); geometry checked by running the row renderer on the host and dumping the result: outline continuous, bullet on the rim at all 360 angles, never needing clipping |
| 2026-09-01 | `Display::circ()` (Bresenham into a full square bitmap, no bounds check of any kind) replaced by `circRow()`, which renders one row and clips every write. The outline spans the gap between this row's half width and the next row's, so it stays continuous where the arc runs nearly horizontal | build |
| 2026-08-31 | DRAM: the Arduino IDE build overflowed `dram0_0_seg` by 1000 bytes. `scanresult[3000]` and `scandisp[304]` in `src/Scanner.cpp` narrowed from `int` to `int16_t`, safe because a raw RSSI register reading is >= -255 and `scandisp` only ever holds a sum of `SMPL_PIX` of them. Frees 6608 bytes of static DRAM | build (both feature sets), static RAM 116136 -> 109528 bytes, i.e. exactly the 6000+608 predicted |
| 2026-08-31 | `message[]` was briefly moved to the heap for a further 38 kB of static headroom and moved back: `/api/spectrum` then returned a body containing AsyncTCP's own inbound request buffers, memory the form buffer never holds, so on the heap it sat next to blocks something is running past. Left in `.bss`, where the int16_t saving alone clears the overflow, until the out-of-bounds writer is found | reverted, both feature sets build |
| 2026-08-31 | `createApiSpectrum()` rewritten: it had no bounds check at all and called `strlen()` once per bin over a growing 7 kB buffer. Now tracks its own length, bounds every `snprintf` against `MESSAGE_BUFSZ - 64`, copies `resultN/Ms/StartHz/StepHz` into locals before use, and sets `apiSpectrumRequest` only after the reply is complete - it previously asked for a sweep on the first line, so the loop task could rewrite the bins while the reply was still being built. `Scanner::scan()` clears `resultN` before rewriting the bins and sets it last, so a reader sees either nothing or a complete result | build (both feature sets); needs on-hardware confirmation that the corrupt reply is gone |
| 2026-08-31 | `src/FleetApi.cpp/.h`: read-only receiver status API for the OpenWXSDR Fleet Monitor - `/api/status`, `/api/health`, `/api/devices`, `/api/sondes`, key names and nesting taken from `fleetmon/normalize.py`. `MESSAGE_BUFSZ` and `message[]` moved into `WebUI.h` so the new module shares the one buffer; `/api/sondes` carries the same RESERVE guard as the status page | build (both feature sets); the four documents were parsed and pushed through the monitor's real `norm_*()` functions and `Store`, which reports the gateway online with every field populated and the sonde active |
| 2026-08-31 | livemap: gateway popup last-heard list reformatted to the OpenWXSDR layout (12/11 px, one bold `TYPE SERIAL` line plus one detail line, 8 entries); an undecoded type is omitted instead of rendering as `-`. Scan list modal gained **Edit** (swaps the table for `qrg.html` in a same-origin iframe, so channels can be changed and saved without leaving the map) and **Scan** (POSTs `scan=1` to `control.html`, the same action as a double keypress on button 1) | headless render of the popup |
| 2026-08-31 | DFM ids dropped the dxlAPRS `D` prefix (`"D%x "` -> `"%x"`, `ser` a copy of `id`), matching what OpenWXSDR reports; the livemap keys sondes by `id`, so the same DFM arrived twice - once as `D25003475` from live.json and once as `25003475` over MQTT. `Display::drawID()`'s short-ID branch no longer skips the first character for DFM | build (both feature sets) |
| 2026-08-31 | `MQTT::publishPacket()` never emitted a `type` field, which is why sondes arriving over MQTT had no type badge; added it plus the DFM subtype next to the RS41 one. `livemap.js` also derives the family from `subtype` (DFM17 -> DFM) so gateways that still omit `type` display correctly | build; `typeFromSubtype()` unit-tested over 12 cases including the DL2MF-16 payload |
| 2026-08-31 | `/api/spectrum`: `Scanner::scan()` now snapshots the sweep, peak-of-group decimated to 512 bins (1 kB), and publishes start/step/age. The sweep needs the SX1278 for ~1 s, so it cannot run in the web callback: `?scan=1` sets `apiSpectrumRequest` and `loop()` runs one sweep between decoder cycles, then re-enters ST_DECODER. Document shape matches the OpenWXSDR gateway (freqs_mhz / power_db / noise_floor) | JSON parsed from the format strings; all three gateway keys present |
| 2026-08-31 | `/api/frequency_repository`: the scan list in the gateway's record shape (all 11 keys), status decoded/detected, with a new per-channel `SondeInfo::rxCount` for the `#` column. Unmeasured fields (`snr_db`, `alt_m`, `first_seen`) are empty strings, as the gateways also send | JSON key parity check |
| 2026-08-31 | `src/SondeStore.cpp`: last known position of up to 16 sondes in `/lastsondes.txt`, pruned at 72 h, RAM-updated per good frame and flushed at most every 5 min to spare the flash. `/api/lastsondes` serves it, POST `del=<serial>` forgets one. The map sidebar lists them under "Last known positions" and hides any that is currently live | build (both feature sets), headless render |
| 2026-08-31 | three-dot menu on the sidebar tiles (Centre on map / Remove for live, Forget for stored) - needed because a track retention of 0 keeps sondes forever; version string shortened to `version_name MAJOR.MINOR` (`rx.sw` in live.json, `software_version` in /api/status), with the build id kept in About and /api/health | headless render of both card variants |
| 2026-09-01 | `SX1278FSK::setup()` set `pinMode(NSS, OUTPUT)` and then called `SPI.end()`. On the TTGO pinout NSS is GPIO18, which is also the default VSPI SCK, so `end()` detached that pin and left it an INPUT - NSS floated for the whole run and `digitalWrite()` on it did nothing. A boot self-test made it visible: eight reads of the read-only `REG_VERSION` returned eight different values and every write to `REG_OP_MODE` read back wrong. The bus is now opened before NSS is configured, and the redundant bare `SPI.begin()` in the sketch - which claimed GPIO18 as SCK in the first place - is gone | on hardware: reads stable, decoder and WebUI both back |
| 2026-09-02 | MySondy BLE: the service and TX characteristic UUIDs were swapped. The three UUIDs in the official image appear in rodata order `69, 68, 67`, which IS the declaration order service/RX/TX; reading it as reversed made `...6f8e` the service. The apps connected, found no service with the UUID they wanted and closed the link without one ATT request. Settled by flashing a third TTGO with MySondyGO 3.10 and reading its table with nRF Connect | on hardware: both apps connect, decode and scan |
| 2026-09-02 | MySondy BLE notifications are chunked to `MTU - 3`. The MTU exchange is the client's to start and neither app nor nRF Connect reliably does it, so the link sits at MTU 23 and a notification carries 20 bytes against a ~100-byte line - nRF Connect showed exactly `1/RS41/405.100/W1140` and nothing more. The receiver no longer starts an MTU exchange of its own, and notifies only characteristics the peer subscribed to (notifying two while chunking interleaves the pieces) | on hardware: nRF Connect shows whole lines cycling |
| 2026-09-02 | The `?` settings command always answered with the serial variant of the `3/...` line, which carries four fields (`LCDON/BLUON/COM/BAUD`) the BLE variant does not - the app parsed 21 fields, met four more and never finished. `MySondyRx` now records its transport and the flag follows the frame. Same line: pin fields are clamped to 0 (`-1` is not a value the spec has) and `MYCALL` is capped at 8 characters | on hardware: the app's settings page populates |
| 2026-09-02 | BLE no longer starts at boot. With WiFi, the async web server and MQTT up, free heap ran at 9-18 kB and both the WebUI and NimBLE failed allocations; BLE costs about 47 kB. `mysondyBleTakeover()` waits `mysondy.bledelay` seconds - a window to reach the WebUI and set `mysondy.ble=0` - then `shutdownNetworkForBle()` stops the servers, MQTT and WiFi and BLE starts with the heap to itself | on hardware: heap 5176 -> 60272 B at handover, 40156 B free with NimBLE up |
| 2026-09-02 | `mysondy.nus` (Nordic UART service, default off) and `mysondy.blegen` (fresh static random address, to defeat a stale GATT cache on a phone) added. Both were diagnostic measures that turned out not to be the cause; kept because each is occasionally the right tool | build |

Every move was checked line-by-line against the pre-refactor sketch: apart from eight intentional
linkage changes (`wifi_state` losing `static`, the `networks[]` struct gaining the name
`WifiNetwork`, and six `sondehub_*`/`sondeapi_*` helpers gaining `static`), no source line was
lost or altered.

---

*Generated from the working tree on 2026-09-02. Source of every claim: the files named above.*
