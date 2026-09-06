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
The start gate now measures the largest contiguous block (26k) plus a
45k total instead of a 60k total, which wrongly refused an M5 with
54.8k free, and retries once before giving up.
