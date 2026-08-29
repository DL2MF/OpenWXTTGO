# Changelog

## 2026-08-29 - split RX_FSK.ino into modules
Mechanical extraction, no behaviour change; every step build-verified.
RX_FSK.ino 4247 -> 1038 lines. New: src/GPSTask, src/InputKeys,
src/OTAUpdate, src/WebIf, src/WifiMgr; aprs gains the station beacon.
src/FEATURE_API.cpp and src/FEATURE_SONDEHUB.cpp were dead (no
features.h include) - they now hold the live code. New shared headers:
MainState.h, WifiState.h, Uplink.h, VersionInfo.h. MESSAGE_BUFSZ makes
the web form buffer size overridable. version.h must stay included by
exactly one translation unit.

## 2026-08-29
- Added architecture-overview.md: baseline analysis of the firmware
  (rdzTTGOWX / DL2MF-20251022) ahead of the rework. No code changed.
