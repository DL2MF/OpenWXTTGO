# Changelog

## 2026-09-01k
The sx1278_* pins in config.txt never reached the SPI bus: setup()
calls a bare SPI.begin() first and SPIClass::begin() returns early if
the bus is already up, so the driver's begin() was a no-op and the
radio ran on the default VSPI pins. SPI.end() first. Boot now prints
the SX1278 chip id (0x12 = answering).
