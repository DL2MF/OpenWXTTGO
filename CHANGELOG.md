# Changelog

## 2026-09-01b
Map sidebar: "Recently received" tiles now match the active ones
(freq, climb, speed, alt, frame, position) and each gets a marker
with a popup. Three-dot menus no longer close on the next refresh.
Horizontal speed was labelled km/h but printed m/s.

## 2026-09-01
Direction-circle screen: the 24 kB bitmap it allocated per redraw no
longer fits the fragmented heap, and an unchecked malloc made that a
crash. Now rendered by scanline into a 1.7 kB band buffer, blitted a
few rows at a time, with all writes clipped.
