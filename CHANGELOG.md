# Changelog

## 2026-09-04f
MQTT topics fixed: the callsign is now a station setting, appended to
the prefix with separators, so the heartbeat goes to
<prefix>/<call>/status instead of the sibling "<prefix><call>status".
Existing prefixes are migrated (trailing callsign stripped, "/" added).
Station tab reordered: gateway callsign and a Use GPS position switch
first, then the fixed position, then the antenna. The MQTT tab shows
the callsign read-only next to the prefix, with a live topic preview.
SPIFFS 2.51.
