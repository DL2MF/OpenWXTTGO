# Changelog

## 2026-09-06
M5Stack Core2 support is now behind FEATURE_M5 in features.h (default 1).
The board was already detected and wired - it came with the upstream
fork - so this only makes it a compile option and marks where the
M5-specific code is. Measured on the TTGO build: 300 bytes of flash,
no RAM. No M5-specific library is needed; the ILI9341/9342 drivers come
from Arduino_GFX and the AXP192 from AXP202X_Library, both already
linked for TTGO TFT and T-Beam boards. M5 Core Gray is not supported.
