# Changelog

## 2026-08-31c
/api/spectrum (freqs_mhz, power_db, noise_floor; ?scan=1 requests a
fresh sweep) and /api/frequency_repository in the gateway record
shape. Version string is now "OpenWXTTGO 2.36".
Landing positions kept in SPIFFS for 72 h, listed in the map
sidebar; three-dot menu on the tiles to remove or forget one.

## 2026-08-31a/b
Fleet Monitor API; DFM "D" prefix dropped; MQTT publishes "type".

## 2026-08-30f-h
Upstream dev2 fixes; GPS never started with gps_txd set.

## 2026-08-30a-e
Boot logo; WiFi, control, config, About as modals.

## 29a-d
RX_FSK.ino split 4247 -> 965 lines.
