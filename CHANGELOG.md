# Changelog

## 2026-09-04g
Gateway popup's "Received (last 8h)" is seeded from the stored sondes,
so a reload no longer shows an empty list. Imported GPX popups use the
standard sonde template with points, path length, altitude range and
duration. System Health reordered and relabelled (MQTT, Active
Decoders, Active Sondes row dropped); SondeHub reads "active,
249/249 sent, no lost, no t/o". Statistics tiles gained three-dot
pickers (Active/Total Sondes, Total/Today's Frames) and the Gateways
tile became CPU / Memory, with real CPU load from the idle tasks.
SPIFFS 2.52.
