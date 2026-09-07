# Changelog

## 2026-09-07
SX1278 pins came from the SS/MISO/MOSI/SCK macros of the board selected
in the IDE - 18/19/27/5 on a TTGO variant, 5/19/23/18 on an M5Stack or
ESP32 Dev Module. A firmware built to flash the M5 had the wrong radio
pins baked in, so on a TTGO the chip never answered ("REG_OP_MODE reads
0x00"). Pins are literals now: one binary runs on every board. T4 went
the same way - the M5 variants do not define it. Pins are logged at
startup and named in the failure message.

Livemap: false "Track start" marker and doubled track fixed.
