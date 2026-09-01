# Changelog

## 2026-09-01j
data/config.txt never carried the sx1278/oled/button/gps pins, so a
SPIFFS upload wiped them from the device and the radio fell back to
the generic ESP32 SPI pins and never answered. Restored.
With NimBLE linked but mysondy.ble=0 the BT controller DRAM was never
released; it is now handed back at boot.
