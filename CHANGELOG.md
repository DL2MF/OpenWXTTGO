# Changelog

## 2026-08-30g
Upstream dev2 fixes: DFM posmode DAT layout, deferred subtype
detection (polarity decides 0xA), killid clears the serial; RS41
X-version frames and UTC/GPS offset; M20 battery voltage; ephemeris
URL (no %n$, cddis); RSSI in dBm; WiFi scan SSID clipped.

## 2026-08-30f
Six critical and four high fixes (API upload panic, config parse
overruns, unbounded import parser, wrong sonde type on upload).
Config assets cached a day; cfgbase.css works without the CDN.

## 2026-08-30a-e
Boot logo; WiFi, control, config and About reworked as modals.

## 29a-d
RX_FSK.ino split 4247 -> 965 lines.
