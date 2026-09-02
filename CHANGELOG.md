# Changelog

## 2026-09-02a
MySondy BLE: the ATT MTU was left at the 23-byte default, truncating
every telemetry line to 20 bytes. Ask for 247. Also serve the HM-10
FFE0/FFE1 profile beside Nordic UART, answer as soon as the app
subscribes, and log connect/subscribe/MTU/disconnect (visible with
mysondy.active=0). BLE starts before the serial takeover.

## 2026-09-01l
SX1278 SPI: NSS (GPIO18) is also the default VSPI SCK. SPI.end()
detached it and left it an INPUT, undoing the pinMode() before it, so
NSS floated - reads unstable, writes lost. The bus is opened first now.
