# Changelog

## 2026-09-01e
MySondy Go v4.1 protocol (FEATURE_MYSONDY): 0/1/2/3 output lines and
the o{...}o commands. Serial transport takes the USB port at 9600 and
silences the debug log; a frequency command pins the receiver and
stops the scan. BLE transport for NimBLE ships off by default.
Cost measured: +6.9 kB flash, +1 kB RAM.

## 2026-09-01d
Recently-received cards were full sidebar width: #storedList had none
of the .sonde-list padding the active list uses. Both lists now share
it, and the empty stored list collapses instead of leaving a gap.
