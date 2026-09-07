# Changelog

## 2026-09-07
Livemap: the green "Track start" marker was dropped wherever the page
first saw a sonde - on a stale one that is its last position, so it sat
on the last-known marker claiming to be the launch point. It now appears
only once the sonde moves, reads "First position seen", and is removed
with its track. A sonde going quiet no longer keeps its live polyline
beside the stored track for the same serial: two lines for one flight
made a track look like it ran past its last position and jumped back.
Dashed tracks are more opaque, longer dashes.

## 2026-09-06
M5Stack Core Basic/Gray support, Board selector; BLE starts at boot.
