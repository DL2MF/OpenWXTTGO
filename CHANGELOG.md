# Changelog

## 2026-08-31b
DFM id no longer carries the dxlAPRS "D" prefix, so the same sonde is
no longer a second entry next to the OpenWXSDR feed.
MQTT packets now publish "type" (they never did) and the DFM
subtype; the map derives type from subtype when a gateway omits it.

## 2026-08-31a
Fleet Monitor API (status/health/devices/sondes); compact gateway
popup; scan list Edit and Scan buttons.

## 2026-08-30f-h
Upstream dev2 decoder fixes; GPS never started with gps_txd set;
six critical and four high fixes.

## 2026-08-30a-e
Boot logo; WiFi, control, config, About as modals.

## 29a-d
RX_FSK.ino split 4247 -> 965 lines.
