# Changelog

## 2026-09-05 (pre-release review)
Fixed a remote heap overflow: an RS41 frame's calibration row index was
used unchecked, so a crafted frame wrote past the subframe buffer. Also
fixed a stack smash from a screens*.txt width field, a 300-byte SondeHub
station buffer that config strings could overflow, an unbounded screen
count, a launchsite[18] written with 20, ~10 kB leaked per failed
ephemeris fetch, and ~1-3 kB leaked per screens-file save. Races fixed:
store removal and the PMU read moved off the web task, MySondy frame
state made per-transport. Dead code removed. SPIFFS 2.54.
