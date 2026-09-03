# Changelog

## 2026-09-02u
BLE on/off toggle in the WebUI header of index.html and livemap.html,
backed by /api/ble (runtime only). New mysondy.blelive=1 keeps WiFi as
the normal state and runs BLE only while a sonde is decoded, handing
back after mysondy.bleidle seconds idle. The Bluetooth controller DRAM
is never released in that mode, so the network runs ~37 kB poorer.
SPIFFS 2.41 - re-upload the data image.
