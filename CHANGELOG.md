# Changelog

## 2026-08-30f
Critical: FEATURE_API upload had one format specifier too many (panic
on first frame); display[] and iot.lat/lon parsing wrote past their
arrays; >10 networks corrupted the heap; import parser unbounded;
sendGPX overwrote live data.
High: sondeTypeStrSH shifted by one, MQTT sent an uninitialised
buffer, live.json printed call as host.
Config assets cached a day; cfgbase.css works without the CDN.

## 2026-08-30d/e
About overlay modal; save fixed (step= blocked submit).

## 2026-08-30a-c
Boot logo; WiFi, control, config as OpenWXSDR modals.

## 29a-d
RX_FSK.ino split 4247 -> 965 lines.
