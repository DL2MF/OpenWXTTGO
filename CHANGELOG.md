# Changelog

## 2026-09-02b
MySondy BLE used Nordic UART, which the apps do not look for. The real
UUIDs and the "MySondyGO-<chipid>" name were read out of the official
v4.1 image: service 53797267-614d-6972-6b6f-44616c6d6f8e, RX ...68/7e,
TX ...69/6e. Nordic UART stays as a second, unadvertised service for
nRF Connect. VER now reports 4.1, the protocol level, not the product
name. MTU raised from the 23-byte default to 247.

## 2026-09-01l
SX1278 SPI: NSS (GPIO18) is also the default VSPI SCK. SPI.end()
detached it and left it an INPUT, so NSS floated - reads unstable.
