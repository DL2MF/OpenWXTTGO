# Changelog

## 2026-09-02k
nRF Connect discovers the MySondy service and streams from it on the
same build, at 40 kB free heap and at a never-before-seen address - so
memory, the GATT cache and the table itself are all ruled out and the
server is sound. Corrected the console warning, which still blamed a
stale cache, and pointed it at an HCI snoop log instead.

## 2026-09-02j
BLE and WiFi do not fit. BLE now starts only after mysondy.bledelay
seconds, when the web server, MQTT and WiFi are shut down.
