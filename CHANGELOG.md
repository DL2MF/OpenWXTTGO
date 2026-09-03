# Changelog

## 2026-09-03f
System Health on the live map gained MQTT and SondeHub rows, shown
only when the feature is built in and switched on (live.json rx.mqtt /
rx.shub, -1/0/1). SondeHub now reports software_version as "2.43" -
the string the map popup shows - instead of the build date. A sonde
going inactive keeps its track on the map, dimmed and dashed; Remove
still clears it, and a returning sonde replaces it. SPIFFS 2.44.
