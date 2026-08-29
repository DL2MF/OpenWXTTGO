# Changelog

## 2026-08-29d
MQTT: <prefix>uptime -> <prefix>status (OpenWXSDR format); data.gw now
carries the gateway id, not the login. QRG/Data restyled in OpenWXSDR CI;
new local dashboard.html/js fed by live.json replaces the sondecheck link.

## 2026-08-29c
OpenWX tab embeds mqtt.openwx.de; OpenWX navbar in index.html; livemap
sidebar + OpenWXSDR receiver marker. FIX: escape strings in live.json.

## 2026-08-29b
WebIf -> WebUI. Removed all APRS and Chasemapper. FIX: serve the livemap
without the %PLACEHOLDER% processor.

## 2026-08-29a
Split RX_FSK.ino 4247 -> 965 lines into src/ modules.
