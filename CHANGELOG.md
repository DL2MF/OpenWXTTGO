# Changelog

## 2026-09-06
FEATURE_M5 in features.h (default 1) now covers both M5Stack Core2 and
Core Basic/Gray (TYPE_M5_CORE): its pinout, GPIO32 backlight, GPIO26
LoRa reset and BMM150/fingerprint detection. A "Board" selector on the
Hardware tab forces a pinout when autodetection guesses wrong. Cost on
a TTGO build: 840 bytes flash, 16 bytes RAM. No extra library needed.

A failed BLE start no longer strands the receiver: the takeover checks
the released-controller-memory case before stopping WiFi, brings WiFi
back if the stack still refuses, and stops retrying. Enabling
mysondy.ble at runtime needs a reboot; the log and the WebUI say so.
BLE now starts at boot, not by a live swap: what NimBLE needs is one
large contiguous block, and after WiFi/lwIP/AsyncTCP have run the heap
is confetti (54.7k free, largest block 21.5k, falling to 10.2k). The
bledelay window still runs with WiFi up; when it expires the receiver
reboots and starts BLE in setup() with the heap whole. Power-cycle to
get the WebUI back. Default bledelay 10s -> 60s.
