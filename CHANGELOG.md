# Changelog

## 2026-09-01i
Build with ESP32 Dev Module + "Huge APP (3MB No OTA/1MB SPIFFS)".
The TTGO LoRa32-OLED board entry has no partition menu and pins the
app at 1.25 MB, which the BLE build overruns. OTA dropped as agreed,
so the custom partitions.csv is gone. App 44.7%, SPIFFS 27.2%.

## 2026-09-01h
MESSAGE_BUFSZ 38912 -> 16384: the old size overflowed dram0_0_seg on
its own, before BLE. Frees 22528 bytes of static DRAM; largest real
body is ~5 kB. live.json now stops adding channels while a full entry
still fits. Removed stray NimBLE library copies from src/.
