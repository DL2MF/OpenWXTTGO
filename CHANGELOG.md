# Changelog

## 2026-09-02j
BLE and WiFi do not fit: with WiFi, the async web server and MQTT up,
free heap ran at 9-18 kB and both the WebUI and the BLE stack failed
allocations. BLE no longer starts at boot. The network runs for
mysondy.bledelay seconds (default 120, long enough to reach the WebUI
and set mysondy.ble=0), then WiFi, the web server and MQTT are shut
down and BLE starts with the whole heap. A reboot restores the
network.
