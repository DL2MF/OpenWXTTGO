# Changelog

## 2026-09-07
White screen after 10 h on a T-Beam: autodetection reads GPIO12, a
strapping pin whose boot level is marginal, and one flipped bit turned a
v1.0 with an SPI TFT into a v0.7 with an OLED. The panel was then never
driven while decoding and the WebUI carried on. The Board selector now
covers the TTGO/T-Beam boards, so a pinout can be pinned. Touch buttons:
the 4 Hz "touch read" spam is behind debug, and a pin stuck below the
threshold is reported once and dropped instead of jamming silently.

SX1278 pins no longer come from the board selected in the IDE.
