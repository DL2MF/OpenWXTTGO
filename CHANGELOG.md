# Changelog

## 2026-09-04e
Full flight tracks. Sampling now follows the phase: 1 pt/60 s climbing
and descending above 2000 m, then 30/15/5 s down through 1000/500/250 m
and 1 pt/s below 250 m - about 220 points per flight. Tracks moved out
of /lastsondes.txt into /trk_<serial>.csv, appended 10 points at a time
(~22 writes per flight, ~110 a day for 5 sondes, ~38 kB/day, 115 kB at
72 h retention). New /api/track streams one; the map and GPX export
fetch it per serial. SPIFFS 2.50.
