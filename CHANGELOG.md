# Changelog

## 2026-09-01l
SX1278 SPI: NSS (GPIO18 on the TTGO pinout) is also the default VSPI
SCK. SPI.end() detached it and left it an INPUT, undoing the pinMode()
done before it, so NSS floated - reads unstable, writes lost. The bus
is now opened before NSS is configured, and the redundant SPI.begin()
in the sketch is gone.

## 2026-09-01k
sx1278_* pins never reached the bus: SPIClass::begin() returns early
if the bus is up, so the driver's begin() was a no-op. SPI.end()
first. Boot prints the chip id (0x12 = answering).
