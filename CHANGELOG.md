# Changelog

## 2026-12-22 repository cleanup
Sample config.txt with placeholder station NOCALL-12 (52.00/10.00,
broker gate.openwx.de). Personal configs, editor paths, Travis CI,
Python cache and the library archive are no longer tracked; dev
notes stay local.

## 2026-12-21 v3.1.005
T-Beam 1.2 (AXP2101 PMU): battery icon, battery screen and BLE/WebUI
voltage work (were 0). PMU chip ID read at boot; AXP2101 gets ADC
on, TS off (charging), power key as button 2. No current readings (--).

## 2026-12-13 v3.1.004
Display autodetect: I2C OLED probe (0x3C/0x3D) on 21/22, 4/15; AXP192
= T-Beam 1.x; config.txt board=0. PICO: GPIO16/17 never OLED RST.
OpenWX screens on the OLED (frame buffer), default. Touch keys skip
pinMode. WebUI files and pages through one bounded 8.6 kB send window
(no 5.7 kB malloc per ACK), 20 s ACK timeout, no WiFi sleep; busy
pages reload; connections refused (no reboot) on a short heap.
WiFi/MQTT passwords no longer in the serial log.

Older entries: see git log.
