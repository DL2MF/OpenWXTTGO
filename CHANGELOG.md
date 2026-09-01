# Changelog

## 2026-09-01d
Recently-received cards were full sidebar width: #storedList had none
of the .sonde-list padding the active list uses. Both lists now share
it, and the empty stored list collapses instead of leaving a gap.

## 2026-09-01c
display= holds layout numbers, first the scanner screen, second the
receiver screen. The shipped configs had 1,2,5, which made MainTFT
the scanner (20 s per channel, so it looked stuck) and PeilungTFT
the receiver. Now 0,1,2,3,4; boot log names the resolved layouts.
