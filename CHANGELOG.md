# Changelog

## 2026-09-02r
A serial capture from a MySondyGO 3.10 board gives the reference:
"0/RS41/405.700/127.5/100/0/-1/3.10/o". SIGN is the raw RSSI register
halved - positive, one decimal - not the negative dBm integer the API
document's wording suggests, and BAT% is 100 when no cell is fitted.
Both matched now; our idle line is byte-identical to the reference.
3.10 does stream 1 Hz while idle, as we do.
