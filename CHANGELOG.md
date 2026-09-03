# Changelog

## 2026-09-03g
Track tails survive a reboot: the receiver samples one point per 30 s
per sonde (10 kept, ~5 min of flight) and writes them to
/lastsondes.txt once the sonde has been silent for 2 min, so a restart
still shows the descent direction on the landing path. api/lastsondes
exposes them as "track"; the live map draws them dimmed and dashed
like an inactive track. SPIFFS 2.45.
