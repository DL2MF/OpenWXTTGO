# Changelog

## 2026-09-06
M5Stack support (FEATURE_M5) now covers Core Basic/Gray as well as
Core2: pinout, GPIO32 backlight, GPIO26 LoRa reset, BMM150 detection,
plus a Board selector on the Hardware tab to override autodetection.
Costs a TTGO build 840 bytes flash, 16 bytes RAM.

BLE now starts at boot instead of swapping WiFi out: NimBLE needs one
large contiguous block, and the heap is fragmented once WiFi has run.
WiFi stays up for bledelay, then the receiver reboots into BLE;
power-cycle to get the WebUI back. Default 10s -> 60s, now editable.
Manual: BLE chapter rewritten, board selector documented, screenshots.
