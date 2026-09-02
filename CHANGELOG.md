# Changelog

## 2026-09-02c
MySondy BLE: nRF Connect proved every notification was cut at 20 bytes
- one notification carries MTU-3, and a client that never runs an MTU
exchange leaves that at 23. Lines are now split across consecutive
notifications sized to the negotiated MTU, the receiver starts the MTU
exchange itself, and callbacks queue their reply for loopTask instead
of sending (and delaying) inside the NimBLE host task.

## 2026-09-02b
MySondy BLE used Nordic UART, which the apps do not look for. Real
UUIDs and the MySondyGO-<chipid> name came from the official v4.1
image. VER reports 4.1. Nordic UART kept for nRF Connect.
