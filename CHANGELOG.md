# Changelog

## 2026-09-04b
Live map header rebuilt as three buttons. Menu: Enter Frequency (new -
pins the receiver to one channel and type, like a MySondy app),
Fixed Channels, Start Scanning, Show Spectrum (new - plots
/api/spectrum on a canvas). System: Dashboard, Configuration,
Receiver, Logfile (new - the stored sondes and their track tails),
Settings. Header shows callsign and short version. New endpoints
/api/tune and /api/rxcontrol; manual tuning moved to Tune.cpp so the
map and MySondy share it. SPIFFS 2.47.
