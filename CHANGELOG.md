# Changelog

## 2026-08-29b
WebIf -> WebUI. Removed all APRS (aprs.*, AXUDP, KISS, APRS-IS,
beacon) and Chasemapper incl. config keys/UI rows; rdz socket 14570
kept, untied from kisstnc. live.json gained "rx" + "sondes" arrays.
Livemap rebuilt in OpenWX status-page style, optional MQTT/WS feed.

## 2026-08-29a
Split RX_FSK.ino 4247 -> 1038 lines into src/GPSTask, InputKeys,
OTAUpdate, WebUI, WifiMgr + shared headers. FEATURE_API.cpp and
FEATURE_SONDEHUB.cpp were dead (no features.h include), now live.
version.h must stay in exactly one TU. Added architecture-overview.md.
