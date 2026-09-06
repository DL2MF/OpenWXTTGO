# Changelog

## 2026-09-06
FEATURE_M5 in features.h (default 1) now covers both M5Stack Core2 and
Core Basic/Gray (TYPE_M5_CORE): its pinout, GPIO32 backlight, GPIO26
LoRa reset and BMM150/fingerprint detection. A "Board" selector on the
Hardware tab forces a pinout when autodetection guesses wrong. Cost on
a TTGO build: 840 bytes flash, 16 bytes RAM. No extra library needed.
