# Changelog

## 2026-08-29 - split RX_FSK.ino into modules
Mechanical extraction, no behaviour change, each step build-verified.
RX_FSK.ino 4247 -> 1038 lines. New: src/GPSTask, src/InputKeys,
src/OTAUpdate, src/WebIf, src/WifiMgr; aprs gains the station beacon.
src/FEATURE_API.cpp and src/FEATURE_SONDEHUB.cpp were dead (missing
features.h include) and now hold the live code. New shared headers:
MainState.h, WifiState.h, Uplink.h, VersionInfo.h. version.h must stay
included by exactly one TU.

## 2026-08-29
Added architecture-overview.md (baseline analysis, no code changed).
