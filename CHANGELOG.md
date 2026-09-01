# Changelog

## 2026-09-01c
display= holds layout numbers, first the scanner screen, second the
receiver screen. The shipped configs had 1,2,5, which made MainTFT
the scanner (20 s per channel, so it looked stuck) and PeilungTFT
the receiver. Now 0,1,2,3,4; boot log names the resolved layouts.

## 2026-09-01b
Map sidebar: "Recently received" tiles now match the active ones
(freq, climb, speed, alt, frame, position) and each gets a marker
with a popup. Three-dot menus no longer close on the next refresh.
Horizontal speed was labelled km/h but printed m/s.
